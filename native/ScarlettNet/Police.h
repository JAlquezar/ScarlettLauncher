// SPDX-License-Identifier: Apache-2.0
// The police of the game, for the resources: how many stars there may be where this player is, and what happens when it arrests them.
// Only the rules, without the game, so that selfcheck_guards.cpp can run them.
#pragma once

#include <algorithm>
#include <atomic>
#include <cstdint>

namespace scarlett::police {

constexpr int32_t kMostStars = 6;  // the ones that the game has
constexpr uint64_t kCalmMs = 8000;  // after an arrest: time to walk away. A resource may take them somewhere, and give more

class Police {
public:
    /// What has to be done to the game now.
    struct Do {
        bool release = false;  // it forgets that it was arresting them
        bool clear = false;
        bool calm = false;     // for a while nobody is after them, or they would be arrested where they stand, again and again
        int32_t raise = 0;     // zero: nothing
        int32_t most = -1;     // the most stars that there may be. Below zero, as they were
    };

    /// @param arrested the game is arresting this player. @param most what the resources leave.
    Do Step(int32_t stars, bool arrested, int32_t most, uint64_t now) {
        Do out;
        most = std::clamp(most, 0, kMostStars);
        if (stars > 0) { last_ = stars; lastMs_ = now; }
        if (arrested && (!arrested_ || now >= freeMs_)) {
            out.release = out.clear = out.calm = true;
            freeMs_ = now + kAgainMs;
            want_ = 0;
            // Without stars it was nothing of the police, and the same one is not told twice.
            if (!arrested_ && last_ > 0 && now - lastMs_ < kKeepMs && (toldMs_ == 0 || now - toldMs_ >= kAgainMs)) {
                arrest_.store(last_, std::memory_order_release);
                toldMs_ = now;
                last_ = 0;
            }
        }
        arrested_ = arrested;
        if (most != most_ || now >= mostMs_) {
            out.most = most_ = most;
            mostMs_ = now + kAgainMs;
        }
        if (const int32_t asked = ask_.exchange(-1, std::memory_order_acq_rel); asked >= 0) { want_ = asked; lower_ = stars > asked; }
        else if (stars > most) { want_ = most; lower_ = true; }
        // The game only knows how to raise them, and takes them away at the end of the frame: the ones that stay are given in another one.
        if (lower_) { lower_ = false; out.clear = true; raiseMs_ = now + kLaterMs; }
        else if (want_ > 0 && !out.clear && now >= raiseMs_) { out.raise = (std::min)(want_, most); want_ = 0; }
        return out;
    }

    /// From any thread: the stars that they have to have, also fewer than now.
    void Ask(int32_t stars) { ask_.store(std::clamp(stars, 0, kMostStars), std::memory_order_release); }
    /// From any thread: the stars that they had when they were arrested, once. Zero if they were not.
    int32_t TakeArrest() { return arrest_.exchange(0, std::memory_order_acq_rel); }
    /// From any thread: what the resources leave.
    void SetMost(int32_t most) { said_.store(std::clamp(most, 0, kMostStars), std::memory_order_release); }
    int32_t Most() const { return said_.load(std::memory_order_acquire); }

private:
    static constexpr uint64_t kKeepMs = 10000, kAgainMs = 2000, kLaterMs = 200;
    std::atomic<int32_t> ask_{-1}, arrest_{0}, said_{kMostStars};
    int32_t last_ = 0, most_ = -1, want_ = 0;
    uint64_t lastMs_ = 0, freeMs_ = 0, toldMs_ = 0, mostMs_ = 0, raiseMs_ = 0;
    bool arrested_ = false, lower_ = false;
};

inline Police& ThePolice() { static Police p; return p; }

}  // namespace scarlett::police
