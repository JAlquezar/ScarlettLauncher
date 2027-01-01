// SPDX-License-Identifier: Apache-2.0
// How much room the game has left. Some of its tables have a fixed size and it stops (int3) when it asks one for a place and there is
// none; it also refuses the car 101 of those that scripts make. With many players near, their traffic would fill them: what matters
// least waits before that, first the traffic of the others, then what the resources make, and last the players.
// Nothing is changed in the game: the numbers are read. "/limits off" in the chat leaves only the numbers.
#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace scarlett::room {

enum class For : int { Traffic = 0, Script = 1, Player = 2 };
/// Who takes a place in a table: the cars, the people, or everything that a script makes, whatever it is.
enum class Of : uint8_t { Car, Person, All };

struct Count { int used = -1, most = 0; bool Known() const { return most > 0 && used >= 0; } };

/// A table of the game: where its address is, and the code that puts it there, which is compared before reading anything.
struct Table {
    const char* name;
    Of of;
    uint32_t at, putsIt;
    uint8_t code[7];
    uint32_t place;        // bytes of each place, as its header says
    int keep[3];           // percent that stays free when asked for traffic, for a resource and for a player
};

// The places of a car model are one for each model that is loaded and not one for each car; the parts of a car, one for each.
// Somebody on foot takes a movement for each thing that they do at once, and a pedestrian always has several.
// The last two are of everything that a script makes and keeps, also an object: a map of a resource is the first that could fill them.
inline constexpr Table kTables[] = {
    {"car models", Of::Car, 0x08FE0848, 0x059059B9, {0x48, 0x89, 0x3D, 0x88, 0xAE, 0x6D, 0x03}, 0x700, {15, 8, 3}},
    {"car parts A", Of::Car, 0x099AADE0, 0x05B081DC, {0x48, 0x89, 0x3D, 0xFD, 0x2B, 0xEA, 0x03}, 0xA00, {15, 8, 3}},
    {"car parts B", Of::Car, 0x099AB7A8, 0x05B1159C, {0x48, 0x89, 0x3D, 0x05, 0xA2, 0xE9, 0x03}, 0x1E0, {15, 8, 3}},
    {"car parts C", Of::Car, 0x099AADA8, 0x05B0847C, {0x48, 0x89, 0x3D, 0x25, 0x29, 0xEA, 0x03}, 0x560, {15, 8, 3}},
    {"movements", Of::Person, 0x0A9E8AD0, 0x05AD8729, {0x48, 0x89, 0x35, 0xA0, 0x03, 0xF1, 0x04}, 0x600, {35, 15, 5}},
    {"script things", Of::All, 0x07BC4FD8, 0x05B49FDC, {0x48, 0x89, 0x3D, 0xF5, 0xAF, 0x07, 0x02}, 0x78, {10, 6, 2}},
    {"owners", Of::All, 0x098F84A0, 0x05C8FE89, {0x48, 0x89, 0x35, 0x10, 0x86, 0xC6, 0x03}, 0x20, {10, 6, 2}},
};
inline constexpr size_t kTableCount = std::size(kTables), kScriptCars = kTableCount, kCounts = kTableCount + 1;

// The cars that scripts make: those that there are, and those on their way in the object that makes them. The game wants the sum below 0x65.
inline constexpr uint32_t kRvaScriptCars = 0x0A4ACA50, kRvaMaker = 0x0A922F10, kMakerWaiting = 0x64, kRvaScriptCarsAsked = 0x01642A80, kRvaMakerAsked = 0x04AB87B8;
inline constexpr uint8_t kScriptCarsAsked[] = {0x8B, 0x05, 0xCA, 0x9F, 0xE6, 0x08, 0x01, 0xC8, 0x83, 0xF8, 0x65}, kMakerAsked[] = {0x48, 0x8B, 0x05, 0x51, 0xA7, 0xE6, 0x05, 0x8B, 0x48, 0x64};
inline constexpr int kMostScriptCars = 100, kKeepScriptCars[3] = {15, 6, 0};
inline constexpr int kAgain = 4;  // percent more that has to be free before somebody who waits goes on

inline const char* NameOf(size_t i) { return i < kTableCount ? kTables[i].name : "script cars"; }
inline bool Takes(size_t i, Of what) { const Of of = i < kTableCount ? kTables[i].of : Of::Car; return of == what || of == Of::All; }
inline int Keep(size_t i, int who) { return i < kTableCount ? kTables[i].keep[who] : kKeepScriptCars[who]; }

namespace detail {
inline bool Is(uintptr_t at, const uint8_t* code, size_t n) noexcept {
    __try { return std::memcmp(reinterpret_cast<const void*>(at), code, n) == 0; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
/// The game takes and gives places meanwhile: numbers that cannot be are left for the next time.
inline Count ReadTable(uintptr_t base, const Table& t) noexcept {
    __try {
        const uintptr_t h = *reinterpret_cast<const volatile uintptr_t*>(base + t.at);
        if (h == 0 || *reinterpret_cast<const volatile uint32_t*>(h + 8) != t.place) return {};
        const uint32_t most = *reinterpret_cast<const volatile uint32_t*>(h + 0xC), used = *reinterpret_cast<const volatile uint32_t*>(h + 0x10);
        if (most == 0 || most > 0xFFFF || used > most) return {};
        return {static_cast<int>(used), static_cast<int>(most)};
    } __except (EXCEPTION_EXECUTE_HANDLER) { return {}; }
}
inline Count ReadScriptCars(uintptr_t base) noexcept {
    __try {
        const uintptr_t maker = *reinterpret_cast<const volatile uintptr_t*>(base + kRvaMaker);
        if (maker == 0) return {};
        const int64_t used = int64_t(*reinterpret_cast<const volatile int32_t*>(base + kRvaScriptCars)) + *reinterpret_cast<const volatile int32_t*>(maker + kMakerWaiting);
        if (used < 0 || used > 4096) return {};
        return {static_cast<int>(used), kMostScriptCars};
    } __except (EXCEPTION_EXECUTE_HANDLER) { return {}; }
}
}  // namespace detail

class Room {
public:
    void Turn(bool on) { on_.store(on, std::memory_order_relaxed); }
    bool On() const { return on_.load(std::memory_order_relaxed); }

    /// From the thread of the game, as often as wanted.
    void Look(uintptr_t base, uint64_t now) {
        if (base == 0 || now < lookedMs_ + 100) return;
        lookedMs_ = now;
        if (checked_ != base) {
            checked_ = base;
            std::string other;
            for (size_t i = 0; i < kCounts; ++i) {
                known_[i] = i < kTableCount ? detail::Is(base + kTables[i].putsIt, kTables[i].code, sizeof(kTables[i].code))
                                            : detail::Is(base + kRvaScriptCarsAsked, kScriptCarsAsked, sizeof(kScriptCarsAsked)) && detail::Is(base + kRvaMakerAsked, kMakerAsked, sizeof(kMakerAsked));
                if (!known_[i]) other += std::string(other.empty() ? "" : ", ") + NameOf(i);
            }
            Say(other.empty() ? "watching how full the game is" : "not in this build, so nobody waits for it: " + other);
        }
        for (size_t i = 0; i < kCounts; ++i) if (known_[i]) Tell(i, i < kTableCount ? detail::ReadTable(base, kTables[i]) : detail::ReadScriptCars(base));
        if (now >= toldMs_ + 60000) {
            toldMs_ = now;
            Say(Numbers(true));
            for (size_t i = 0; i < kCounts; ++i) peak_[i].store(Now(i).used, std::memory_order_relaxed);
        }
    }

    /// What one of them says. Without an answer, the last one stays.
    void Tell(size_t i, const Count& c) {
        if (!c.Known()) return;
        now_[i].store(static_cast<uint64_t>(c.most) << 32 | static_cast<uint32_t>(c.used), std::memory_order_relaxed);
        if (c.used > peak_[i].load(std::memory_order_relaxed)) peak_[i].store(c.used, std::memory_order_relaxed);
        const int was = waits_[i].load(std::memory_order_relaxed);
        int waits = 0;
        for (int who = 0; who < 3; ++who) {
            const int keep = Keep(i, who) + (was > who ? kAgain : 0);
            if (keep > 0 && (c.most - c.used) * 100 < keep * c.most) waits = who + 1;
        }
        if (waits == was) return;
        waits_[i].store(waits, std::memory_order_relaxed);
        static constexpr const char* kWho[] = {"everybody has room again", "the traffic of the others waits", "what the resources make waits too", "also the players wait"};
        Say(std::string(NameOf(i)) + " " + std::to_string(c.used) + "/" + std::to_string(c.most) + ": " + kWho[waits]);
    }

    Count Now(size_t i) const { const uint64_t v = now_[i].load(std::memory_order_relaxed); return {v == 0 ? -1 : static_cast<int>(v & 0xFFFFFFFF), static_cast<int>(v >> 32)}; }

    bool ForCar(For who) const { return Fits(Of::Car, who); }
    bool ForPerson(For who) const { return Fits(Of::Person, who); }
    bool ForThing(For who) const { return Fits(Of::All, who); }
    /// The traffic that the game itself makes takes from the same tables: less of it while it is not enough for what the resources make.
    float ShareOfCars() const { return Fits(Of::Car, For::Script, kTableCount) ? 1.0f : 0.4f; }
    float ShareOfPeople() const { return Fits(Of::Person, For::Script, kTableCount) ? 1.0f : 0.4f; }

    std::string Numbers(bool peaks) const {
        std::string s;
        for (size_t i = 0; i < kCounts; ++i) {
            const Count c = Now(i);
            if (!c.Known()) continue;
            s += (s.empty() ? "" : ", ") + std::string(NameOf(i)) + " " + std::to_string(c.used) + "/" + std::to_string(c.most);
            if (peaks) s += " (most " + std::to_string(peak_[i].load(std::memory_order_relaxed)) + ")";
        }
        return s.empty() ? "no numbers yet" : s;
    }
    std::vector<std::string> TakeLines() { std::lock_guard<std::mutex> lock(mu_); return std::exchange(lines_, {}); }

private:
    bool Fits(Of what, For who, size_t count = kCounts) const {
        if (!On()) return true;
        for (size_t i = 0; i < count; ++i) if (Takes(i, what) && waits_[i].load(std::memory_order_relaxed) > static_cast<int>(who)) return false;
        return true;
    }
    void Say(const std::string& text) { std::lock_guard<std::mutex> lock(mu_); if (lines_.size() < 50) lines_.push_back("[room] " + text); }

    std::atomic<bool> on_{true};
    std::atomic<uint64_t> now_[kCounts]{};
    std::atomic<int> waits_[kCounts]{}, peak_[kCounts]{};  // waits: 0 nobody, 1 traffic, 2 and resources, 3 and players
    bool known_[kCounts]{};
    uintptr_t checked_ = 0;
    uint64_t lookedMs_ = 0, toldMs_ = 0;
    std::mutex mu_;
    std::vector<std::string> lines_;
};
inline Room& TheRoom() { static Room r; return r; }

}  // namespace scarlett::room
