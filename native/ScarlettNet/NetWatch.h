// SPDX-License-Identifier: Apache-2.0
// How the connection goes, for the log: ping, jitter, and every time that nothing arrived for a while. The longest pause of our own
// loop goes with it, because a computer that stops looks the same as a network that does.
#pragma once

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <string>

namespace scarlett::net {

class NetWatch {
public:
    static constexpr uint64_t kCutMs = 1500, kEveryMs = 30000;
    static constexpr uint32_t kSteady = 8;  // messages in one second

    void Reset() { *this = NetWatch{}; }

    /// Something came from the server.
    void Heard(uint64_t now) {
        ++packets_;
        // Alone in the server there is almost nothing to tell. Only a silence after a steady flow is a cut.
        const bool steady = (std::max)(before_, inSecond_) >= kSteady;
        if (now - secondMs_ >= 1000) { before_ = inSecond_; inSecond_ = 0; secondMs_ = now; }
        ++inSecond_;
        if (heardMs_ != 0) silence_ = (std::max)(silence_, now - heardMs_);
        if (steady && heardMs_ != 0 && now - heardMs_ >= kCutMs) {
            ++cuts_;
            cutMs_ = now - heardMs_;
            cutLoop_ = (std::max)(loopSince_, turnMs_ != 0 ? now - turnMs_ : 0);  // this turn has not been counted yet
        }
        heardMs_ = now;
        loopSince_ = 0;
    }

    /// Once per turn of the loop. Returns a line when there is something to write, or an empty text.
    std::string Turn(uint64_t now, double pingMs, double jitterMs) {
        if (turnMs_ != 0) { loop_ = (std::max)(loop_, now - turnMs_); loopSince_ = (std::max)(loopSince_, now - turnMs_); }
        turnMs_ = now;
        if (saidMs_ == 0) saidMs_ = now;
        char t[200]{};
        if (cutMs_ != 0) {
            std::snprintf(t, sizeof(t), "[net] nothing arrived for %llu ms (longest pause of this program meanwhile: %llu ms)",
                static_cast<unsigned long long>(cutMs_), static_cast<unsigned long long>(cutLoop_));
            cutMs_ = 0;
            return t;
        }
        if (now - saidMs_ < kEveryMs) return {};
        std::snprintf(t, sizeof(t), "[net] ping=%.0f ms jitter=%.0f ms packets/s=%.0f longest silence=%llu ms longest pause here=%llu ms cuts=%u", pingMs, jitterMs,
            packets_ * 1000.0 / static_cast<double>(now - saidMs_), static_cast<unsigned long long>(silence_), static_cast<unsigned long long>(loop_), cuts_);
        saidMs_ = now;
        packets_ = 0;
        silence_ = loop_ = 0;
        return t;
    }

private:
    uint64_t secondMs_ = 0, heardMs_ = 0, turnMs_ = 0, saidMs_ = 0, silence_ = 0, loop_ = 0, loopSince_ = 0, cutMs_ = 0, cutLoop_ = 0;
    uint32_t packets_ = 0, cuts_ = 0, inSecond_ = 0, before_ = 0;
};

}  // namespace scarlett::net
