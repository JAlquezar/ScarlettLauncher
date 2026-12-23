// SPDX-License-Identifier: Apache-2.0
// Menus without a pause: the world of this player goes on while a menu is open, and nothing slows it down.
// Whoever stops or slows down alone is out of step with everybody else. It works on what the game does and not on keys,
// so keyboard, mouse and every controller behave the same. Only data of the game is written, never its code.
// Kept free of natives so selfcheck_sync.cpp can run it without GTA VI.
#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <intrin.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

namespace scarlett::live {

constexpr int kScales = 7;

/// The data of the game's clock (build 1.0.2.1).
struct Cells {
    volatile char* pauses = nullptr;       // one bit for each kind of pause; the world stands while there is any
    const volatile int32_t* asked = nullptr;  // how many ask for a pause of the first kind now: the menu
    volatile int32_t* fastest = nullptr;   // 0: the world goes at the lowest of the speeds. Otherwise, at the highest
    const volatile float* scales = nullptr;   // the speeds: script, weapon wheel, special ability...
};

constexpr uint32_t kPausesRva = 0x7446278, kAskedRva = 0x74462F0, kFastestRva = 0xAB778B0, kScalesRva = 0x6DD88F0;

/// An instruction that proves that a piece of data is where we think. Without target, only its bytes count.
struct Mark {
    uint32_t rva;
    uint8_t size;
    uint8_t code[8];
    uint32_t target;
};

constexpr Mark kMarks[] = {
    {0x2226990, 2, {0x08, 0x0D}, kPausesRva},                                 // or [pauses], cl
    {0x22269A2, 2, {0x20, 0x0D}, kPausesRva},                                 // and [pauses], cl
    {0x2226531, 3, {0x4C, 0x8D, 0x15}, kAskedRva},                            // lea r10, [asked]
    {0x2226615, 2, {0x8B, 0x05}, kFastestRva},                                // mov eax, [fastest]
    {0x222666B, 8, {0x85, 0xC0, 0x74, 0x1A, 0xC5, 0xFA, 0x5F, 0xC7}, 0},      // test eax, eax; je lowest; vmaxss
    {0x222663B, 4, {0xC5, 0xFA, 0x10, 0x3D}, kScalesRva},                     // vmovss xmm7, [scales]
    {0x2226605, 4, {0xC5, 0xFA, 0x10, 0x05}, kScalesRva + 4},                 // vmovss xmm0, [scales + 4]
};

inline bool Holds(const uint8_t* at, const Mark& m) {
    if (std::memcmp(at, m.code, m.size) != 0) return false;
    if (m.target == 0) return true;
    int32_t away = 0;
    std::memcpy(&away, at + m.size, sizeof(away));
    return static_cast<int64_t>(m.rva) + m.size + 4 + away == static_cast<int64_t>(m.target);
}

/// Finds the data, or returns false when the game is not the build that we know. Then nothing is ever written.
inline bool Locate(uintptr_t base, Cells& out) {
    if (base == 0) return false;
    __try {
        for (const Mark& m : kMarks) if (!Holds(reinterpret_cast<const uint8_t*>(base + m.rva), m)) return false;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
    out.pauses = reinterpret_cast<volatile char*>(base + kPausesRva);
    out.asked = reinterpret_cast<const volatile int32_t*>(base + kAskedRva);
    out.fastest = reinterpret_cast<volatile int32_t*>(base + kFastestRva);
    out.scales = reinterpret_cast<const volatile float*>(base + kScalesRva);
    return true;
}

/// Runs in its own thread: while the game is paused no script runs, ours included.
class WorldKeeper {
public:
    static constexpr char kMenuPause = 1;       // the other kinds are left alone: they are not menus
    static constexpr float kSlow = 0.95f;
    static constexpr uint64_t kWatchMs = 3000;  // after a pause that was held off, how long the scripts are watched

    void Use(const Cells& cells) {
        std::lock_guard<std::mutex> lock(gate_);
        cells_ = cells;
    }

    bool Ready() const {
        std::lock_guard<std::mutex> lock(gate_);
        return cells_.pauses != nullptr;
    }

    void Step(bool keep, uint64_t nowMs) {
        std::lock_guard<std::mutex> lock(gate_);
        if (cells_.pauses == nullptr) return;
        if (!keep) {
            if (keeping_) *cells_.fastest = 0;
            keeping_ = false;
            slowSinceMs_ = watchSinceMs_ = 0;
            return;
        }
        keeping_ = true;
        if (*cells_.fastest == 0) *cells_.fastest = 1;

        const char kinds = _InterlockedAnd8(cells_.pauses, static_cast<char>(~kMenuPause));
        if ((kinds & kMenuPause) != 0) {
            ++pauses_;
            if (watchSinceMs_ == 0) { watchSinceMs_ = nowMs; longestStopMs_ = 0; }
        }
        const bool other = (kinds & ~kMenuPause) != 0;
        if (other && !otherPause_) Say("another kind of pause (%d) is on: left alone", kinds & ~kMenuPause);
        otherPause_ = other;

        int which = 0;
        float lowest = cells_.scales[0];
        for (int i = 1; i < kScales; ++i) if (cells_.scales[i] < lowest) { lowest = cells_.scales[i]; which = i; }
        if (lowest < kSlow) {
            if (slowSinceMs_ == 0) { slowSinceMs_ = nowMs; slowest_ = 1.0f; ++slows_; }
            if (lowest < slowest_) { slowest_ = lowest; slowestScale_ = which; }
        } else if (slowSinceMs_ != 0) {
            Say("slow motion #%u held off: speed %.2f (scale %d) for %llu ms", slows_, slowest_, slowestScale_,
                static_cast<unsigned long long>(nowMs - slowSinceMs_));
            slowSinceMs_ = 0;
        }
        if (watchSinceMs_ != 0 && nowMs - watchSinceMs_ >= kWatchMs) {
            Say("pause #%u held off: in the next 3 s the longest stop of the scripts was %llu ms", pauses_,
                static_cast<unsigned long long>(longestStopMs_));
            watchSinceMs_ = 0;
        }
    }

    /// From the script tick. Tells whether the menu is open.
    bool ScriptsRan(uint64_t nowMs) {
        std::lock_guard<std::mutex> lock(gate_);
        if (lastRunMs_ != 0) longestStopMs_ = (std::max)(longestStopMs_, nowMs - lastRunMs_);
        lastRunMs_ = nowMs;
        return keeping_ && *cells_.asked > 0;
    }

    void AbilityEnded(int slot) {
        std::lock_guard<std::mutex> lock(gate_);
        Say("special ability ended (slot %d)", slot);
    }

    void TakeLines(std::vector<std::string>& out) {
        std::lock_guard<std::mutex> lock(gate_);
        out.insert(out.end(), lines_.begin(), lines_.end());
        lines_.clear();
    }

private:
    template <typename... Args>
    void Say(const char* format, Args... args) {
        if (said_ >= 200) return;  // a whole evening of menus must not fill the log
        ++said_;
        char text[160];
        std::snprintf(text, sizeof(text), format, args...);
        lines_.push_back(std::string("live menus: ") + text);
    }

    mutable std::mutex gate_;
    Cells cells_{};
    bool keeping_ = false, otherPause_ = false;
    uint32_t pauses_ = 0, slows_ = 0, said_ = 0;
    uint64_t slowSinceMs_ = 0, watchSinceMs_ = 0, longestStopMs_ = 0, lastRunMs_ = 0;
    float slowest_ = 1.0f;
    int slowestScale_ = 0;
    std::vector<std::string> lines_;
};

}  // namespace scarlett::live
