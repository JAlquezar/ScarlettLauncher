// SPDX-License-Identifier: Apache-2.0
// Places where the game uses something that may have gone away in the meantime, and closes. With more people near they come up more
// often. Each guard looks first and, if it is not there, takes the way out that the game itself has in that same function for when
// there is nothing. Or, where two of its threads change one list at once, makes them take turns. Nothing else changes.
#pragma once

#ifndef SCARLETT_FAKE_GAME
#include "InlineHook.h"
#include "Trial.h"
#endif

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <iterator>
#include <string>
#include <utility>

namespace scarlett::guards {

enum Which : int { kPart, kRecord, kTurns, kPerson, kList, kTarget, kCount };

/// What all of them share. The code written by hand reads "on" and adds to "at".
struct State {
    static constexpr size_t kMost = 32;
    struct One { uint32_t at = 0; Which which = kPart; uint64_t told = 0; };
    std::atomic<uint8_t> on{1};
    std::atomic<uint64_t> at[kMost]{};    // how many times each place took its way out
    std::atomic<uint64_t> records{0}, turns{0}, longest{0}, skipped{0};
    One places[kMost]{};
    int put[kCount]{}, of[kCount]{};

    uint64_t Times(Which w) const {
        uint64_t sum = w == kRecord ? records.load() : w == kTurns ? turns.load() : 0;
        for (size_t i = 0; i < kMost; ++i) if (places[i].at != 0 && places[i].which == w) sum += at[i].load();
        return sum;
    }
    /// For the log: how many times since it was said last, and where. Empty if nothing is new.
    std::string Told() {
        std::string said;
        char t[160];
        for (size_t i = 0; i < kMost; ++i) {
            const uint64_t now = at[i].load(), more = now - std::exchange(places[i].told, now);
            if (more == 0) continue;
            std::snprintf(t, sizeof(t), " %08X x%llu", places[i].at, more);
            said += t;
        }
        const uint64_t owners = records.load(), met = turns.load(), late = skipped.load();
        if (const uint64_t more = owners - std::exchange(owners_, owners); more != 0) { std::snprintf(t, sizeof(t), " records x%llu", more); said += t; }
        if (const uint64_t more = met - std::exchange(met_, met); more != 0 || late != late_) {
            late_ = late;
            std::snprintf(t, sizeof(t), " turns x%llu (longest wait %llu ms, %llu without one)", more, longest.load(), late);
            said += t;
        }
        return said.empty() ? said : "guards: the game would have used something that was gone:" + said;
    }

private:
    uint64_t owners_ = 0, met_ = 0, late_ = 0;
};
inline State& Now() { static State s; return s; }

#ifndef SCARLETT_FAKE_GAME

/// A few bytes of code. If they hold an address of the game, "base" says where: it is written counted from the beginning of the game.
struct Code {
    uint8_t bytes[32]{}, size = 0, base = 0;
    constexpr Code() = default;
    constexpr Code(std::initializer_list<uint8_t> all, uint8_t baseAt = 0) : base(baseAt) { for (const uint8_t b : all) bytes[size++] = b; }
};
enum Gone : uint8_t { kIfZero = 0x74, kIfNotBelow = 0x73 };

/// One instruction of the game, which gives its place to a jump, and where its function goes when what it uses is not there.
struct Place {
    Which which = kPart;
    uint32_t at = 0;
    Code code;              // that instruction, or the first ones of a function
    Code look;              // what is run in its place: it ends asking
    Code then;              // and this after it, if it is there
    uint32_t away = 0;
    Code awayCode;
    Code before;            // what the way out needs done first
    Gone gone = kIfZero;
    uint32_t on = 0;        // where it goes on if it is there; zero is the next instruction
};

/// Each one was read in our executable: what was lost, and that the way out needs nothing else. The comments say what closes the game.
inline constexpr Place kPlaces[] = {
    // The update of a part of a vehicle (0x024F4B30) looks at what it is joined to when it begins, and three times more after calling
    // others, without looking again. Each of the three goes on here when it is of another kind, or is not found.
    {kPart, 0x024F5752, {0x4C, 0x8B, 0xB0, 0x10, 0x01, 0, 0}, {0x4C, 0x8B, 0xB0, 0x10, 0x01, 0, 0, 0x4D, 0x85, 0xF6}, {}, 0x024F57A7, {0x48, 0x8B, 0x4C, 0x24, 0x40, 0x48, 0x8B, 0x81}},
    {kPart, 0x024F5431, {0x48, 0x8B, 0x88, 0x10, 0x01, 0, 0}, {0x48, 0x8B, 0x88, 0x10, 0x01, 0, 0, 0x48, 0x85, 0xC9}, {}, 0x024F552F, {0x4C, 0x8D, 0xB4, 0x24, 0x70, 0x01, 0, 0}},
    {kPart, 0x024F4FD5, {0x8B, 0x8B, 0x9C, 0, 0, 0}, {0x48, 0x85, 0xDB}, {0x8B, 0x8B, 0x9C, 0, 0, 0}, 0x024F58EE, {0xC5, 0xF8, 0x28, 0xB4, 0x24, 0xE0, 0x02, 0}},
    // Two functions of a part that read its body (+0x1180) without looking. The second one leaves a movement that its three callers read:
    // here it is none.
    {kPart, 0x0506E0A0, {0x56, 0x57, 0x48, 0x83, 0xEC, 0x78}, {0x48, 0x83, 0xB9, 0x80, 0x11, 0, 0, 0}, {0x56, 0x57, 0x48, 0x83, 0xEC, 0x78}, 0x0506E243, {0xC3}},
    {kPart, 0x05CAE950, {0x41, 0x57, 0x41, 0x56, 0x56}, {0x48, 0x83, 0xB9, 0x80, 0x11, 0, 0, 0}, {0x41, 0x57, 0x41, 0x56, 0x56}, 0x05CAEBF5, {0xC3}, {0xC5, 0xF8, 0x57, 0xC0, 0xC5, 0xF8, 0x29, 0x02}},
    // The record of a vehicle that is going away: as one with nothing written.
    {kPart, 0x04FE1A18, {0x41, 0x83, 0xBE, 0x58, 0x02, 0, 0, 0}, {0x4D, 0x85, 0xF6}, {0x41, 0x83, 0xBE, 0x58, 0x02, 0, 0, 0}, 0x04FE1AB0, {0xC5, 0xF8, 0x57, 0xC0, 0xC5, 0xF8, 0x28, 0xB4}},
    // A part of a model that has no list of parts yet: as one that the game leaves out.
    {kPart, 0x05219680, {0x49, 0x69, 0xC7, 0xB0, 0x01, 0, 0}, {0xC5, 0xF8, 0x57, 0xC0, 0x48, 0x83, 0x79, 0x18, 0}, {0x49, 0x69, 0xC7, 0xB0, 0x01, 0, 0}, 0x052196AA, {0xC6, 0x44, 0x24, 0x38, 0, 0x49, 0x8D, 0xB6}},

    // Gives a number of a person, and is asked with nobody, or with somebody half taken down. Nothing is zero.
    {kPerson, 0x04E3FA80, {0x48, 0x8B, 0x41, 0x68, 0xC5, 0xFA, 0x10, 0x40, 0x40}, {0x31, 0xC0, 0x48, 0x85, 0xC9, 0x74, 0x04, 0x48, 0x8B, 0x41, 0x68, 0x48, 0x85, 0xC0}, {0xC5, 0xFA, 0x10, 0x40, 0x40}, 0x04E3FA89, {0xC3}, {0xC5, 0xF8, 0x57, 0xC0}},
    // What guides the steps of a person asks an object what it is. It may have been given back, and its memory be of something else: what it
    // begins with is then not one of the tables of the game, which are all in its read only data.
    {kPerson, 0x009F24FB, {0xBA, 0x99, 0xB4, 0x2F, 0x34}, Code({0x49, 0xB8, 0, 0x10, 0xF4, 0x05, 0, 0, 0, 0, 0x49, 0x89, 0xC1, 0x4D, 0x29, 0xC1, 0x49, 0x81, 0xF9, 0x0C, 0x0C, 0x8A, 0}, 2), {0xBA, 0x99, 0xB4, 0x2F, 0x34}, 0x009F2595, {0x31, 0xC0, 0x89, 0x06, 0x89, 0x07}, {}, kIfNotBelow},
    {kPerson, 0x00A7B72A, {0xBA, 0x99, 0xB4, 0x2F, 0x34}, Code({0x49, 0xB8, 0, 0x10, 0xF4, 0x05, 0, 0, 0, 0, 0x49, 0x89, 0xC1, 0x4D, 0x29, 0xC1, 0x49, 0x81, 0xF9, 0x0C, 0x0C, 0x8A, 0}, 2), {0xBA, 0x99, 0xB4, 0x2F, 0x34}, 0x00A7B7D3, {0x31, 0xC0, 0x89, 0x07, 0x89, 0x06}, {}, kIfNotBelow},
    // The copy of a task of walking (kind 4) whose movement has gone: there is no copy, as with the kinds that have none.
    {kPerson, 0x019E3406, {0x8B, 0x81, 0x28, 0x01, 0, 0}, {0x83, 0xB9, 0x28, 0x01, 0, 0, 4, 0x75, 0x08, 0x48, 0x83, 0xB9, 0x48, 0x01, 0, 0, 0}, {0x8B, 0x81, 0x28, 0x01, 0, 0}, 0x019E34C3, {0x48, 0x89, 0xF8, 0x48, 0x83, 0xC4, 0x28, 0x5F}, {0x31, 0xFF}},
    // A person is taken down and its task has no owner left, when it begins and when it ends. And one that waits is asked about no owner.
    {kPerson, 0x0020EAF0, {0x41, 0x57, 0x41, 0x56, 0x56}, {0x48, 0x83, 0x7A, 0x20, 0}, {0x41, 0x57, 0x41, 0x56, 0x56}, 0x050E0BDB, {0xC3}},
    {kPerson, 0x050E0BD0, {0x48, 0xC7, 0x81, 0x88, 0, 0, 0, 0, 0, 0, 0}, {0x48, 0x85, 0xC9}, {0x48, 0xC7, 0x81, 0x88, 0, 0, 0, 0, 0, 0, 0}, 0x050E0BDB, {0xC3}},
    {kPerson, 0x05302125, {0xE8, 0xB6, 0xD9, 0xE9, 0xFF}, {0x48, 0x85, 0xD2}, Code({0x48, 0xB8, 0xE0, 0xFA, 0x19, 0x05, 0, 0, 0, 0, 0xFF, 0xD0}, 2), 0x0530212E, {0x31, 0xF6, 0x89, 0xF0, 0x48, 0x83, 0xC4, 0x20}},
    // There is no room for one more of something that a task hangs from its entity, and the game stops on purpose. Whoever asks already
    // knows how to go on without it.
    {kPerson, 0x00F97642, {0x3D, 0xFE, 0xFF, 0x01, 0}, {0x3D, 0xFE, 0xFF, 0x01, 0}, {0x3D, 0xFE, 0xFF, 0x01, 0}, 0x00F9771F, {0x31, 0xDB, 0xEB, 0xD6}},
    // What is under the feet of somebody who has just been moved: the list has gone and its number has not.
    {kPerson, 0x033AE92A, {0x0F, 0x84, 0xA3, 0, 0, 0}, Code({0x66, 0x85, 0xDB, 0x75, 0x0E, 0xFF, 0x25, 0, 0, 0, 0, 0xD3, 0xE9, 0x3A, 0x03, 0, 0, 0, 0, 0x48, 0x83, 0x3E, 0}, 11), {}, 0x033AE9D3, {0x66, 0x85, 0xDB, 0x0F, 0x95, 0xC0}, {0x31, 0xDB}},

    // Each frame it goes over a list, and one of it has lost its object: as one that has finished.
    {kList, 0x01EC8C33, {0x49, 0xBC, 0, 0, 0, 0, 0xFF, 0xFF, 0xFF, 0xFF}, {0x49, 0xBC, 0, 0, 0, 0, 0xFF, 0xFF, 0xFF, 0xFF, 0x48, 0x85, 0xC0}, {}, 0x01EC8C47, {0x48, 0x8B, 0x4F, 0x28, 0x48, 0x85, 0xC9, 0x74}},
    // It goes over the objects of a list and only stops exactly at its end, but the list may get shorter meanwhile. It goes on only inside.
    {kList, 0x0531DB47, {0x0F, 0x85, 0x25, 0xFF, 0xFF, 0xFF}, Code({0x75, 0x0E, 0xFF, 0x25, 0, 0, 0, 0, 0x4D, 0xDB, 0x31, 0x05, 0, 0, 0, 0, 0x48, 0x89, 0xD9, 0x48, 0x2B, 0x4E, 0x20, 0x48, 0x2B, 0x46, 0x20, 0x48, 0x39, 0xC1}, 8), {}, 0x0531DB4D, {0x48, 0x83, 0xC4, 0x28, 0x5B, 0x5D, 0x5F, 0x5E}, {}, kIfNotBelow, 0x0531DA72},
    // An object looks itself up once more to leave a mark on itself, and is no longer in the table.
    {kList, 0x0082143B, {0x25, 0xFF, 0xFF, 0x01, 0}, {0x48, 0x85, 0xD2}, {0x25, 0xFF, 0xFF, 0x01, 0}, 0x00821471, {0x48, 0x83, 0xC4, 0x48, 0x5B, 0x5F, 0x5E, 0x41}},
    {kList, 0x0082146A, {0x83, 0x8A, 0xEC, 0, 0, 0, 0x02}, {0x48, 0x85, 0xD2}, {0x83, 0x8A, 0xEC, 0, 0, 0, 0x02}, 0x00821471, {0x48, 0x83, 0xC4, 0x48, 0x5B, 0x5F, 0x5E, 0x41}},
    // It puts in order the parts that it sees, in a list as long as it counted before; if there are more, they write over its own variables.
    {kList, 0x0388B703, {0x41, 0x0F, 0xB6, 0x54, 0x0E, 0x30}, {0x48, 0x8D, 0x55, 0xC0, 0x48, 0x29, 0xFA, 0x48, 0xC1, 0xEA, 0x04, 0x41, 0x39, 0xD5}, {0x41, 0x0F, 0xB6, 0x54, 0x0E, 0x30}, 0x0388B749, {0x48, 0xFF, 0xC1, 0x48, 0x39, 0xC8, 0x75, 0x8B}, {}, kIfNotBelow},
    // A list that is not there: as an empty one.
    {kList, 0x0519FF33, {0x48, 0x8B, 0x44, 0x24, 0x30}, {0x48, 0x8B, 0x44, 0x24, 0x30, 0x8B, 0x74, 0x24, 0x2C, 0x48, 0x85, 0xC0}, {}, 0x051A0168, {0x48, 0x83, 0xC4, 0x48, 0x5B, 0x5D, 0x5F, 0x5E}},
    // Each frame it deletes what the last one left. If it had already been deleted, the first of its functions is the one that stops the game.
    {kList, 0x009B2B00, {0xBA, 0x01, 0, 0, 0}, Code({0x49, 0xB8, 0x40, 0x9C, 0x1B, 0x02, 0, 0, 0, 0, 0x4C, 0x39, 0}, 2), {0xBA, 0x01, 0, 0, 0}, 0x009B2B07, {0x48, 0xC7, 0x46, 0x18, 0, 0, 0, 0}},

    // Whether its target moves. It went between the look of whoever asks and this one: it does, which is what they are told of one that is gone.
    {kTarget, 0x00574D9A, {0x8B, 0x88, 0x9C, 0, 0, 0}, {0x48, 0x85, 0xC0}, {0x8B, 0x88, 0x9C, 0, 0, 0}, 0x00574DB2, {0xC5, 0xF8, 0x28, 0x74, 0x24, 0x40, 0x48, 0x83}, {0xB0, 0x01}},
    // A point in the body of somebody who has just gone: nothing is added.
    {kTarget, 0x0435D624, {0xE8, 0x87, 0x59, 0xCC, 0}, {0x48, 0x85, 0xC9}, Code({0x48, 0xB8, 0xB0, 0x2F, 0x02, 0x05, 0, 0, 0, 0, 0xFF, 0xD0}, 2), 0x0435D7BB, {0x48, 0xC7, 0x44, 0x24, 0x20, 0, 0, 0}},
    // What an object is joined to, after calling four others: as when it was not there from the beginning.
    {kTarget, 0x00812884, {0x48, 0x8B, 0x8E, 0x80, 0x07, 0, 0}, {0x48, 0x8B, 0x8E, 0x80, 0x07, 0, 0, 0x48, 0x85, 0xC9}, {}, 0x0081299C, {0x80, 0xA6, 0x04, 0x08, 0, 0, 0xDF, 0x48}},
};
static_assert(std::size(kPlaces) <= State::kMost);
/// Asks for a slot of the record of a person, whose owner it reads without looking. With an owner that it does not find it gives zero.
inline constexpr uint32_t kRecord_ = 0x04EFD380;
inline constexpr uint8_t kRecordStart[] = {0x56, 0x57, 0x48, 0x83, 0xEC, 0x28};
/// The two jobs that write and take away in the map of what touches an entity. They are the only ones that use it (0x01B39240,
/// 0x03D5BE90, 0x03D5C2E0, 0x03D5C540 and 0x03D5C580 have no other callers).
inline constexpr uint32_t kTouches = 0x04718CC0, kTouchesNoMore = 0x047176F0;
/// Empties the list of what touches a body and gives its memory back. Moving somebody does it, and the jobs of the game too: two at the same
/// list give it back twice. The second one finds it empty if the first one has finished.
inline constexpr uint32_t kContacts = 0x04E510E0;
inline constexpr uint8_t kContactsStart[] = {0x56, 0x48, 0x83, 0xEC, 0x20};
inline constexpr uint8_t kTouchesStart[] = {0x41, 0x57, 0x41, 0x56, 0x41, 0x54, 0x56}, kTouchesNoMoreStart[] = {0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x20};

/// One at a time. The same thread may enter again. Nobody waits for ever: whoever has it may have failed inside.
class Turns {
public:
    static constexpr DWORD kMostMs = 100;
    static constexpr uint64_t kEnough = 5;  // so many without a turn: it is not as we think, and nobody waits any more
    /// @return whether it is ours to give back
    bool Enter() {
        const DWORD me = GetCurrentThreadId();
        if (owner_.load(std::memory_order_acquire) == me) { ++depth_; return true; }
        DWORD none = 0;
        if (owner_.compare_exchange_strong(none, me, std::memory_order_acquire)) { depth_ = 1; return true; }
        State& s = Now();
        if (s.skipped.load(std::memory_order_relaxed) >= kEnough) return false;
        s.turns.fetch_add(1, std::memory_order_relaxed);
        const ULONGLONG since = GetTickCount64();
        for (uint32_t i = 0;; ++i) {
            none = 0;
            if (owner_.load(std::memory_order_relaxed) == 0 && owner_.compare_exchange_strong(none, me, std::memory_order_acquire)) break;
            if (i < 2000) { YieldProcessor(); continue; }
            SwitchToThread();
            if (GetTickCount64() - since > kMostMs) { s.skipped.fetch_add(1, std::memory_order_relaxed); return false; }
        }
        depth_ = 1;
        const uint64_t took = GetTickCount64() - since;
        if (took > s.longest.load(std::memory_order_relaxed)) s.longest.store(took, std::memory_order_relaxed);
        return true;
    }
    void Leave() { if (--depth_ == 0) owner_.store(0, std::memory_order_release); }

private:
    std::atomic<DWORD> owner_{0};
    int depth_ = 0;  // only whoever has it
};

using JobFn = uint64_t(__fastcall*)(void*, void*, void*, void*);
using RecordFn = uint64_t(__fastcall*)(uintptr_t, uint64_t);

/// Runs one of the two with the turn taken, and gives it back also if it fails inside.
inline uint64_t InTurn(Turns& turns, JobFn job, void* a, void* b, void* c, void* d) {
    if (Now().on.load(std::memory_order_relaxed) == 0) return job(a, b, c, d);
    const bool ours = turns.Enter();
    __try { return job(a, b, c, d); } __finally { if (ours) turns.Leave(); }
}

/// Puts the look in the place of one instruction. Another thread sees the instruction whole or the jump whole, never half of each.
class PlaceGuard {
public:
    bool Install(uint8_t* base, const Place& p, const std::atomic<uint8_t>* on, std::atomic<uint64_t>* times) {
        uint8_t* target = base + p.at;
        if (page_ != nullptr || p.code.size < 5 || !Same(target, p.code) || !Same(base + p.away, p.awayCode)) return false;
        if (!hook::InlineHook::OneWrite(target)) return false;
        page_ = hook::InlineHook::Near(target);
        if (page_ == nullptr) return false;
        uint8_t* at = page_;
        const auto put = [&](std::initializer_list<uint8_t> bytes) { for (const uint8_t b : bytes) *at++ = b; };
        const auto whole = [&](const void* address) { std::memcpy(at, &address, 8); at += 8; };
        const auto code = [&](const Code& c) {
            std::memcpy(at, c.bytes, c.size);
            uint64_t address = 0;
            if (c.base != 0) {
                std::memcpy(&address, at + c.base, 8);
                address += reinterpret_cast<uint64_t>(base);
                std::memcpy(at + c.base, &address, 8);
            }
            at += c.size;
        };
        uint8_t* gone = page_ + 96;
        code(p.look);
        *at++ = p.gone;
        *at = static_cast<uint8_t>(gone - (at + 1)); ++at;
        uint8_t* there = at;
        code(p.then);
        hook::InlineHook::Jump(at, p.on != 0 ? base + p.on : target + p.code.size);
        at = gone;
        put({0x50, 0x48, 0xB8}); whole(on);                                     // push rax; mov rax, on
        put({0x80, 0x38, 0x00, 0x74, 0x11, 0x48, 0xB8}); whole(times);          // cmp byte [rax], 0; je off; mov rax, times
        put({0xF0, 0x48, 0xFF, 0x00, 0x58, 0xEB, 0x03, 0x58, 0xEB, 0x00});      // lock inc qword [rax]; pop rax; jmp away; off: pop rax; jmp there
        at[-1] = static_cast<uint8_t>(there - at);
        code(p.before);
        hook::InlineHook::Jump(at, base + p.away);
        return hook::InlineHook::Seal(page_) && hook::InlineHook::PutJump(target, page_);
    }

private:
    static bool Same(const uint8_t* at, const Code& want) noexcept {
        __try { return std::memcmp(at, want.bytes, want.size) == 0; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    }
    uint8_t* page_ = nullptr;
};

/// All of them, once. Each one only if its place is as it was seen.
class Guards {
public:
    static constexpr const wchar_t* kFile = L"scarlett_guards.trial";

    /// @returns what the log says about it
    static std::string Open(const std::wstring& directory, const std::string& version, uintptr_t base, ULONGLONG nowMs) {
        if (!tried_.Begin(directory, kFile, version, nowMs)) return "the game closed twice right after they were put: with this version there are none";
        Install(base);
        const State& s = Now();
        constexpr const char* kNames[kCount] = {"parts of vehicles", "records of people", "turns", "people", "lists", "targets"};
        std::string said;
        for (int w = 0; w < kCount; ++w) said += (w == 0 ? "" : "; ") + std::string(kNames[w]) + ": " + std::to_string(s.put[w]) + " of " + std::to_string(s.of[w]);
        return said;
    }

    static void Install(uintptr_t base) {
        if (std::exchange(done_, true)) return;
        auto* image = reinterpret_cast<uint8_t*>(base);
        State& s = Now();
        const auto count = [&](Which w, bool ok) { ++s.of[w]; if (ok) ++s.put[w]; };
        for (size_t i = 0; i < std::size(kPlaces); ++i) {
            s.places[i].which = kPlaces[i].which;
            s.places[i].at = kPlaces[i].at;
            count(kPlaces[i].which, places_[i].Install(image, kPlaces[i], &s.on, &s.at[i]));
        }
        const auto whole = [&](hook::InlineHook& hook, uint32_t at, const auto& start, auto* ours, auto*& original) {
            return hook.Install(image + at, start, sizeof(start), reinterpret_cast<void*>(ours), reinterpret_cast<void**>(&original));
        };
        count(kRecord, whole(onRecord_, kRecord_, kRecordStart, &OnRecord, record_));
        // Only the two together are of any use.
        count(kTurns, whole(onTouch_, kTouches, kTouchesStart, &OnTouch, touch_) && whole(onLeave_, kTouchesNoMore, kTouchesNoMoreStart, &OnLeave, leave_));
        count(kTurns, whole(onContacts_, kContacts, kContactsStart, &OnContacts, contacts_));
    }

private:
    static uint64_t __fastcall OnRecord(uintptr_t record, uint64_t slot) {
        State& s = Now();
        if (s.on.load(std::memory_order_relaxed) != 0 && *reinterpret_cast<const uintptr_t*>(record + 0x10) == 0) { s.records.fetch_add(1, std::memory_order_relaxed); return 0; }
        return record_(record, slot);
    }
    static uint64_t __fastcall OnTouch(void* a, void* b, void* c, void* d) { return InTurn(turns_, touch_, a, b, c, d); }
    static uint64_t __fastcall OnLeave(void* a, void* b, void* c, void* d) { return InTurn(turns_, leave_, a, b, c, d); }
    /// It is called all the time, and almost always there is nothing to give back. Two different lists seldom wait for each other.
    static uint64_t __fastcall OnContacts(void* list, void* b, void* c, void* d) {
        if (*static_cast<void* const volatile*>(list) == nullptr) return contacts_(list, b, c, d);
        return InTurn(lists_[reinterpret_cast<uintptr_t>(list) >> 4 & (std::size(lists_) - 1)], contacts_, list, b, c, d);
    }

    static inline PlaceGuard places_[std::size(kPlaces)];
    static inline hook::InlineHook onRecord_, onTouch_, onLeave_, onContacts_;
    static inline RecordFn record_ = nullptr;
    static inline JobFn touch_ = nullptr, leave_ = nullptr, contacts_ = nullptr;
    static inline Turns turns_, lists_[64];
    static inline Tried tried_;
    static inline bool done_ = false;
};

#endif

}  // namespace scarlett::guards
