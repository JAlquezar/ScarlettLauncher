// SPDX-License-Identifier: Apache-2.0
// Stutters, for the log: how long the game stood still between two frames, and how much of that time was ours and in what. Without
// it nobody can tell a stutter of the game, that loads the city, from one that this plugin causes.
#pragma once

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

namespace scarlett::trace {

class FrameWatch {
public:
    /// A pause that is seen, and what this plugin may take of a frame without being the reason. Longer than the last one the game was loading.
    static constexpr double kPauseMs = 80, kOursMs = 6, kLoadingMs = 4000, kEveryMs = 30000, kBetweenLinesMs = 1000;

    /// Time spent in one part. Parts do not go inside others.
    void Spent(const char* part, double ms) {
        ours_ += ms;
        told_ += ms;
        for (auto& p : parts_) if (p.first == part) { p.second += ms; return; }
        parts_.emplace_back(part, ms);
    }

    /// All that was told until now, whatever the frame.
    double Told() const { return told_; }

    /// Once per frame of the game.
    /// @param call the function of the game that took the longest, when one took long.
    void Frame(double nowMs, const std::string& call = {}, double callMs = 0) {
        const double gap = lastMs_ == 0 ? 0 : nowMs - lastMs_;
        lastMs_ = nowMs;
        if (saidMs_ == 0) saidMs_ = nowMs;
        if (gap > 0 && gap < kLoadingMs) {
            ++frames_;
            worst_ = (std::max)(worst_, gap);
            total_ += ours_;
            if (gap >= kPauseMs) ++pauses_;
            if (ours_ > worstOurs_) { worstOurs_ = ours_; worstPart_ = Slowest(); }
            const bool say = gap >= kPauseMs || ours_ >= kOursMs;
            if (say && (lineMs_ == 0 || nowMs - lineMs_ >= kBetweenLinesMs)) {
                lineMs_ = nowMs;
                char t[200], c[120] = "";
                std::snprintf(t, sizeof(t), "[frame] %.0f ms between two frames, ours %.1f ms%s%s", gap, ours_, ours_ > 0 ? ": " : "", ours_ > 0 ? Parts().c_str() : "");
                if (!call.empty()) std::snprintf(c, sizeof(c), "; slowest call %s %.1f ms", call.c_str(), callMs);
                lines_.push_back(std::string(t) + c);
            }
        }
        ours_ = 0;
        for (auto& p : parts_) p.second = 0;
        if (nowMs - saidMs_ < kEveryMs) return;
        char t[240];
        std::snprintf(t, sizeof(t), "[frame] %.0f frames/s, longest %.0f ms, %u of %.0f ms or more; ours %.2f ms on average, longest %.1f ms (%s)",
            frames_ * 1000.0 / (nowMs - saidMs_), worst_, pauses_, kPauseMs, frames_ == 0 ? 0.0 : total_ / frames_, worstOurs_, worstPart_);
        lines_.push_back(t);
        saidMs_ = nowMs;
        frames_ = pauses_ = 0;
        worst_ = worstOurs_ = total_ = 0;
        worstPart_ = "-";
    }

    std::vector<std::string> TakeLines() { return std::exchange(lines_, {}); }

private:
    const char* Slowest() const {
        const char* name = "-";
        double most = 0;
        for (const auto& p : parts_) if (p.second > most) { most = p.second; name = p.first; }
        return name;
    }
    std::string Parts() const {
        std::vector<std::pair<const char*, double>> all = parts_;
        std::sort(all.begin(), all.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
        std::string out;
        for (size_t i = 0; i < all.size() && i < 3 && all[i].second >= 0.05; ++i) {
            char t[60];
            std::snprintf(t, sizeof(t), "%s%s %.1f", i == 0 ? "" : ", ", all[i].first, all[i].second);
            out += t;
        }
        return out;
    }

    double lastMs_ = 0, saidMs_ = 0, lineMs_ = 0, ours_ = 0, told_ = 0, worst_ = 0, worstOurs_ = 0, total_ = 0;
    uint32_t frames_ = 0, pauses_ = 0;
    const char* worstPart_ = "-";
    std::vector<std::pair<const char*, double>> parts_;
    std::vector<std::string> lines_;
};

}  // namespace scarlett::trace
