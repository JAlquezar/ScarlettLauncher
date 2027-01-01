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

enum Which : int { kPart, kRecord, kTurns, kCount };

/// What all of them share. The code written by hand reads "on" and adds to "times".
struct State {
    std::atomic<uint8_t> on{1};
    std::atomic<uint64_t> times[kCount]{};
    std::atomic<uint64_t> longest{0}, skipped{0};
    bool there[kCount]{};

    /// For the log. Empty if nothing is new since the last time.
    std::string Told() {
        uint64_t sum = skipped.load();
        for (const auto& t : times) sum += t.load();
        if (sum == std::exchange(told_, sum)) return {};
        char t[200];
        std::snprintf(t, sizeof(t), "guards: parts=%llu records=%llu turns=%llu, longest wait %llu ms, %llu without a turn", times[kPart].load(), times[kRecord].load(), times[kTurns].load(), longest.load(), skipped.load());
        return t;
    }

private:
    uint64_t told_ = 0;
};
inline State& Now() { static State s; return s; }

#ifndef SCARLETT_FAKE_GAME

/// One instruction of the game that loads or uses a pointer, and where its function goes when there is none.
struct Place {
    uint32_t at = 0;
    uint8_t code[8]{};       // that instruction, which is the one that gives its place to the jump
    uint8_t size = 0;
    uint8_t test[3]{};       // "is it nothing?", of the register with the pointer
    bool first = false;      // whether it is asked before the instruction, or after it
    uint32_t away = 0;
    uint8_t awayCode[8]{};
};

/// The update of a part of a vehicle (0x024F4B30) looks at what it is joined to when it begins, and three times more after calling
/// others, without looking again. Seen in our executable: each of the three goes on here when it is of another kind, or is not found.
inline constexpr Place kPlaces[] = {
    {0x024F5752, {0x4C, 0x8B, 0xB0, 0x10, 0x01, 0x00, 0x00}, 7, {0x4D, 0x85, 0xF6}, false, 0x024F57A7, {0x48, 0x8B, 0x4C, 0x24, 0x40, 0x48, 0x8B, 0x81}},
    {0x024F5431, {0x48, 0x8B, 0x88, 0x10, 0x01, 0x00, 0x00}, 7, {0x48, 0x85, 0xC9}, false, 0x024F552F, {0x4C, 0x8D, 0xB4, 0x24, 0x70, 0x01, 0x00, 0x00}},
    {0x024F4FD5, {0x8B, 0x8B, 0x9C, 0x00, 0x00, 0x00}, 6, {0x48, 0x85, 0xDB}, true, 0x024F58EE, {0xC5, 0xF8, 0x28, 0xB4, 0x24, 0xE0, 0x02, 0x00}},
};
/// Asks for a slot of the record of a person, whose owner it reads without looking. With an owner that it does not find it gives zero.
inline constexpr uint32_t kRecord_ = 0x04EFD380;
inline constexpr uint8_t kRecordStart[] = {0x56, 0x57, 0x48, 0x83, 0xEC, 0x28};
/// The two jobs that write and take away in the map of what touches an entity. They are the only ones that use it (0x01B39240,
/// 0x03D5BE90, 0x03D5C2E0, 0x03D5C540 and 0x03D5C580 have no other callers).
inline constexpr uint32_t kTouches = 0x04718CC0, kTouchesNoMore = 0x047176F0;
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
        s.times[kTurns].fetch_add(1, std::memory_order_relaxed);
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

/// Puts the look in front of one instruction. Another thread sees the instruction whole or the jump whole, never half of each.
class PlaceGuard {
public:
    bool Install(uint8_t* base, const Place& p, const std::atomic<uint8_t>* on, std::atomic<uint64_t>* times) {
        uint8_t* target = base + p.at;
        if (page_ != nullptr || p.size < 5 || p.size > 8 || !Same(target, p.code, p.size) || !Same(base + p.away, p.awayCode, sizeof(p.awayCode))) return false;
        if (!hook::InlineHook::OneWrite(target)) return false;
        page_ = hook::InlineHook::Near(target);
        if (page_ == nullptr) return false;
        uint8_t* at = page_;
        const auto put = [&](std::initializer_list<uint8_t> bytes) { for (const uint8_t b : bytes) *at++ = b; };
        const auto whole = [&](const void* address) { std::memcpy(at, &address, 8); at += 8; };
        const auto code = [&] { std::memcpy(at, p.code, p.size); at += p.size; };
        const auto test = [&] { std::memcpy(at, p.test, 3); at += 3; };
        uint8_t* gone = page_ + 64;
        if (!p.first) code();
        test();
        *at++ = 0x74;                                                   // jz gone
        *at = static_cast<uint8_t>(gone - (at + 1)); ++at;
        uint8_t* back = at;
        if (p.first) code();
        hook::InlineHook::Jump(at, target + p.size);
        at = gone;
        put({0x50, 0x48, 0xB8}); whole(on);                             // push rax; mov rax, on
        put({0x80, 0x38, 0x00, 0x74, 0x11, 0x48, 0xB8}); whole(times);  // cmp byte [rax], 0; je off; mov rax, times
        put({0xF0, 0x48, 0xFF, 0x00, 0x58, 0xEB, 0x03});                // lock inc qword [rax]; pop rax; jmp away
        put({0x58, 0xEB, 0x00});                     // off: pop rax; jmp back
        at[-1] = static_cast<uint8_t>(back - at);
        hook::InlineHook::Jump(at, base + p.away);
        return hook::InlineHook::Seal(page_) && hook::InlineHook::PutJump(target, page_);
    }

private:
    static bool Same(const uint8_t* at, const uint8_t* want, size_t n) noexcept {
        __try { return std::memcmp(at, want, n) == 0; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    }
    uint8_t* page_ = nullptr;
};

/// All of them, once. Each one only if its place is as it was seen.
class Guards {
public:
    static constexpr const wchar_t* kFile = L"scarlett_guards.trial";
    static constexpr int kFalls = 2;
    static constexpr ULONGLONG kProvedMs = 60000;

    /// @returns what the log says about it
    static std::string Open(const std::wstring& directory, const std::string& version, uintptr_t base, ULONGLONG nowMs) {
        trial_.Open((directory.empty() || directory.back() == L'\\' ? directory : directory + L"\\") + kFile, version);
        if (trial_.Falls() >= kFalls) return "the game closed twice right after they were put: with this version there are none";
        trial_.Begin();
        sinceMs_ = nowMs;
        trying_ = true;
        Install(base);
        const State& s = Now();
        const auto said = [&](Which w) { return s.there[w] ? "yes" : "no, this build is another one"; };
        return std::string("parts of vehicles: ") + said(kPart) + "; records of people: " + said(kRecord) + "; turns in the list of what touches: " + said(kTurns);
    }
    static void Step(ULONGLONG nowMs) { if (trying_ && nowMs - sinceMs_ > kProvedMs) OnExit(); }
    /// It went well, or the game closes in order.
    static void OnExit() { if (trying_.exchange(false)) trial_.Good(); }

    static void Install(uintptr_t base) {
        if (std::exchange(done_, true)) return;
        auto* image = reinterpret_cast<uint8_t*>(base);
        State& s = Now();
        bool all = true;
        for (size_t i = 0; i < std::size(kPlaces); ++i) all = places_[i].Install(image, kPlaces[i], &s.on, &s.times[kPart]) && all;
        s.there[kPart] = all;
        s.there[kRecord] = onRecord_.Install(image + kRecord_, kRecordStart, sizeof(kRecordStart), reinterpret_cast<void*>(&OnRecord), reinterpret_cast<void**>(&record_));
        // Only the two together are of any use.
        s.there[kTurns] = onTouch_.Install(image + kTouches, kTouchesStart, sizeof(kTouchesStart), reinterpret_cast<void*>(&OnTouch), reinterpret_cast<void**>(&touch_)) &&
            onLeave_.Install(image + kTouchesNoMore, kTouchesNoMoreStart, sizeof(kTouchesNoMoreStart), reinterpret_cast<void*>(&OnLeave), reinterpret_cast<void**>(&leave_));
    }

private:
    static uint64_t __fastcall OnRecord(uintptr_t record, uint64_t slot) {
        State& s = Now();
        if (s.on.load(std::memory_order_relaxed) != 0 && *reinterpret_cast<const uintptr_t*>(record + 0x10) == 0) { s.times[kRecord].fetch_add(1, std::memory_order_relaxed); return 0; }
        return record_(record, slot);
    }
    static uint64_t __fastcall OnTouch(void* a, void* b, void* c, void* d) { return InTurn(turns_, touch_, a, b, c, d); }
    static uint64_t __fastcall OnLeave(void* a, void* b, void* c, void* d) { return InTurn(turns_, leave_, a, b, c, d); }

    static inline PlaceGuard places_[std::size(kPlaces)];
    static inline hook::InlineHook onRecord_, onTouch_, onLeave_;
    static inline RecordFn record_ = nullptr;
    static inline JobFn touch_ = nullptr, leave_ = nullptr;
    static inline Turns turns_;
    static inline Trial trial_;
    static inline std::atomic<bool> trying_{false};
    static inline ULONGLONG sinceMs_ = 0;
    static inline bool done_ = false;
};

#endif

}  // namespace scarlett::guards
