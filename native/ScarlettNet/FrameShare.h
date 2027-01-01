// SPDX-License-Identifier: Apache-2.0
// How much of one frame this plugin takes. What is seen moving goes in every frame. What can wait a little, like making a car,
// painting it or looking over the traffic, waits for the next frame when this one has had enough, and never for long.
#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <array>
#include <cstdint>
#include <cstdio>
#include <string>

namespace scarlett::share {

enum class Work : uint8_t { Making, Arriving, Painting, Denting, Looking, Posing, Count };

/// Only the thread of the game.
class FrameShare {
public:
    /// In our games it was 0.5 to 0.9 ms on average, and the frames that somebody noticed had 6 or more.
    static constexpr double kOursMs = 3;
    /// What each one waits at most. Then one of them goes, whatever this frame has had.
    static constexpr uint64_t kLongestMs[static_cast<size_t>(Work::Count)] = {150, 120, 1500, 1000, 300, 100};

    using Clock = double (*)();
    void SetClock(Clock clock) { clock_ = clock; }
    void On(bool on) { on_ = on; }

    /// Once per frame of the game.
    void Frame(uint64_t nowMs) { now_ = nowMs; spent_ = 0; if (depth_ > 0) since_ = clock_(); }
    /// Around everything that this plugin does when the game calls it.
    void In() { if (depth_++ == 0) since_ = clock_(); }
    void Out() { if (--depth_ == 0) spent_ += clock_() - since_; }
    double Spent() const { return spent_ + (depth_ > 0 ? clock_() - since_ : 0); }

    /// Whether this can be done now. If not, it has to be asked again in another frame.
    bool May(Work work) {
        One& w = works_[static_cast<size_t>(work)];
        if (!on_ || Spent() < kOursMs) { w.sinceMs = 0; return true; }
        if (w.sinceMs == 0) { w.sinceMs = now_; ++w.waits; return false; }
        if (now_ - w.sinceMs < kLongestMs[static_cast<size_t>(work)]) return false;
        w.sinceMs = now_;  // the next one waits its own time
        ++w.forced;
        return true;
    }

    uint32_t Waits(Work work) const { return works_[static_cast<size_t>(work)].waits; }
    uint32_t Forced(Work work) const { return works_[static_cast<size_t>(work)].forced; }
    /// For the log: how often each one waited, and how often it went because it had waited enough. Empty when nothing waited.
    std::string Told() const {
        static constexpr const char* kNames[] = {"making", "arriving", "painting", "denting", "looking", "posing"};
        std::string out;
        for (size_t i = 0; i < works_.size(); ++i) {
            if (works_[i].waits == 0) continue;
            char t[64];
            std::snprintf(t, sizeof(t), "%s%s %u/%u", out.empty() ? "" : ", ", kNames[i], works_[i].waits, works_[i].forced);
            out += t;
        }
        return out;
    }

private:
    struct One { uint64_t sinceMs = 0; uint32_t waits = 0, forced = 0; };

    static double Precise() {
        static const double perMs = [] { LARGE_INTEGER f{}; QueryPerformanceFrequency(&f); return static_cast<double>(f.QuadPart) / 1000.0; }();
        LARGE_INTEGER t{};
        QueryPerformanceCounter(&t);
        return static_cast<double>(t.QuadPart) / perMs;
    }

    Clock clock_ = &Precise;
    bool on_ = true;
    int depth_ = 0;
    uint64_t now_ = 0;
    double spent_ = 0, since_ = 0;
    std::array<One, static_cast<size_t>(Work::Count)> works_{};
};

/// The programs of the game where the type of the tasks was looked for and was not there. Looking means reading tens of thousands of
/// types, and the same ones came back again and again.
class WithoutTasks {
public:
    static constexpr uint64_t kForgetMs = 30000;
    /// @param parts how many groups of types it has: with more than before it is worth another look.
    bool Known(uintptr_t program, uint32_t parts, uint64_t nowMs) const {
        for (const One& o : all_) if (o.program == program && o.parts == parts && nowMs - o.ms < kForgetMs) return true;
        return false;
    }
    void Remember(uintptr_t program, uint32_t parts, uint64_t nowMs) {
        One* place = &all_[0];
        for (One& o : all_) { if (o.program == program) { place = &o; break; } if (o.ms < place->ms) place = &o; }
        *place = One{program, parts, nowMs};
    }

private:
    struct One { uintptr_t program = 0; uint32_t parts = 0; uint64_t ms = 0; };
    std::array<One, 16> all_{};
};

inline FrameShare& TheShare() { static FrameShare s; return s; }

}  // namespace scarlett::share
