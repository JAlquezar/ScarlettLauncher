// SPDX-License-Identifier: Apache-2.0
// The way in to a server, seen by the player: how much is left, and the title of the game, that waits for a button behind the loading
// screen. Only rules and a small file, so that they can be checked without a game.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>

namespace scarlett::nui {

/// How far the join is, told by the game and by the scripts.
struct LoadState {
    bool runs = false;     // the game already runs its scripts
    bool world = false;    // the player can see the world
    bool scripts = false;  // the resources of this server are being started
    int started = 0, total = 0;
    bool Same(const LoadState& o) const { return runs == o.runs && world == o.world && scripts == o.scripts && started == o.started && total == o.total; }
    bool Runs() const { return runs || world || scripts; }
    bool AllStarted() const { return scripts && started >= total; }
};

/// How long each part took in this PC, in milliseconds. The first time, what it took in the one where it was measured.
struct LoadTimes {
    static constexpr double kLeast = 1000, kMost = 300000;
    double open = 45000, city = 9000, resources = 3000;

    static LoadTimes Read(const std::string& text) {
        LoadTimes t;
        double a = 0, b = 0, c = 0;
        if (sscanf_s(text.c_str(), "1 %lf %lf %lf", &a, &b, &c) != 3 || !(a > 0) || !(b > 0) || !(c > 0)) return t;
        t.open = Fit(a);
        t.city = Fit(b);
        t.resources = Fit(c);
        return t;
    }
    std::string Text() const {
        char text[96];
        std::snprintf(text, sizeof(text), "1 %.0f %.0f %.0f\n", open, city, resources);
        return text;
    }
    /// Half of what was known, and half of the last time: one bad day does not spoil it.
    static double Learn(double known, uint64_t took) { return Fit((known + double(took)) / 2); }
    static double Fit(double ms) { return (std::min)(kMost, (std::max)(kLeast, ms)); }
};

/// The bar. The game says very little while it opens, so between two things that are known it goes on at the pace of the last time, slower and
/// slower if it takes longer, and never says that a part ended before it did. It does not go back.
class LoadPace {
public:
    static constexpr uint64_t kTellMs = 100;
    static constexpr double kPerSecond = 0.35;  // the most that it moves: what ends early is not a jump

    void Begin(uint64_t now, const LoadState& s, const LoadTimes& times) {
        times_ = times;
        begun_ = last_ = now;
        runsAt_ = s.Runs() ? now : 0;
        worldAt_ = s.world ? now : 0;
        const double open = s.Runs() ? 0 : times.open, city = s.world ? 0 : times.city, all = open + city + times.resources;
        open_ = open / all;
        city_ = city / all;
        shown_ = 0;
        learned_ = s.Runs();  // the game was already open: this time says nothing of how long it takes
        readyAt_ = 0;
    }
    /// From 0 to 1. When all is ready, and for long enough to believe it, it goes to the end before the page goes away.
    double Step(uint64_t now, const LoadState& s) {
        readyAt_ = !s.world || !s.AllStarted() ? 0 : readyAt_ != 0 ? readyAt_ : now;
        const bool ready = Ready(now);
        if (runsAt_ == 0 && s.Runs()) runsAt_ = now;
        if (worldAt_ == 0 && s.world) worldAt_ = now;
        const double opened = runsAt_ != 0 ? 1 : Along(double(now - begun_) / times_.open);
        const double city = worldAt_ != 0 ? 1 : runsAt_ == 0 ? 0 : Along(double(now - runsAt_) / times_.city);
        const double resources = !s.scripts ? 0 : s.total <= 0 ? 1 : (std::min)(1.0, double(s.started) / s.total);
        const double goal = ready ? 1 : (std::min)(0.99, open_ * opened + city_ * city + (1 - open_ - city_) * resources);
        const double seconds = double(now - last_) / 1000;
        last_ = now;
        shown_ = (std::max)(shown_, (std::min)(goal, shown_ + seconds * (ready ? 2.0 : kPerSecond)));
        return shown_;
    }
    static constexpr uint64_t kSureMs = 300;  // the list of resources arrives in pieces: the first one may be empty
    bool Ready(uint64_t now) const { return readyAt_ != 0 && now - readyAt_ >= kSureMs; }

    /// What this time taught, once: when the player is in.
    bool Learn(uint64_t now, LoadTimes& times) {
        if (learned_ || !Ready(now)) return false;
        learned_ = true;
        times.open = LoadTimes::Learn(times.open, runsAt_ - begun_);
        times.city = LoadTimes::Learn(times.city, worldAt_ - runsAt_);
        times.resources = LoadTimes::Learn(times.resources, now - (std::max)(worldAt_, runsAt_));
        return true;
    }
    /// What the page can say: "open", "resources", "city" or "in".
    static const char* Stage(const LoadState& s, bool ready) {
        return ready ? "in" : !s.Runs() ? "open" : s.scripts && !s.AllStarted() ? "resources" : "city";
    }
    /// Straight until four fifths of the time that it should take, and from there it slows down without arriving.
    static double Along(double x) { return x <= 0 ? 0 : x < 0.8 ? x : 0.8 + 0.2 * (1 - std::exp(-(x - 0.8) / 0.2)); }

private:
    LoadTimes times_;
    uint64_t begun_ = 0, last_ = 0, runsAt_ = 0, worldAt_ = 0, readyAt_ = 0;
    double open_ = 0, city_ = 0, shown_ = 0;
    bool learned_ = false;
};

/// The title of the game waits for any button before it goes on, and the loading screen covers it: whoever waits does not know. So the button is
/// pressed for them, now and then, until the game runs its scripts. Only while the game is in front: the runner does not listen otherwise.
class Knock {
public:
    static constexpr uint64_t kEveryMs = 1500, kHeldMs = 150;
    static constexpr int kMost = 160;     // four minutes. After that it was not the title what it waited for
    static constexpr int kOnlyButton = 6;  // from here on, one with the button A and one with the mouse, that is what a person would do

    enum class Press { None, Button, Mouse };

    void Begin() { pressed_ = 0; next_ = 0; until_ = 0; done_ = false; }
    /// @param waiting  there is a session, and the game has not run a script yet
    Press Step(uint64_t now, bool waiting, bool front) {
        if (!waiting) { done_ = done_ || pressed_ != 0; until_ = 0; return Press::None; }
        if (!front) { until_ = 0; next_ = now + kEveryMs; return Press::None; }
        if (until_ != 0 && now < until_) return what_;
        until_ = 0;
        if (next_ == 0) next_ = now + kEveryMs;  // the window has just come: it is not looking at the keys yet
        if (now < next_ || pressed_ >= kMost || done_) return Press::None;
        next_ = now + kEveryMs;
        until_ = now + kHeldMs;
        what_ = pressed_ >= kOnlyButton && pressed_ % 2 == 1 ? Press::Mouse : Press::Button;
        ++pressed_;
        return what_;
    }
    int Pressed() const { return pressed_; }

private:
    int pressed_ = 0;
    uint64_t next_ = 0, until_ = 0;
    bool done_ = false;
    Press what_ = Press::None;
};

}  // namespace scarlett::nui
