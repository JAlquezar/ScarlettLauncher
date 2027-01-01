// SPDX-License-Identifier: Apache-2.0
// From one weather to the next, little by little, at the pace of the server. Whoever comes in halfway begins where the rest are. The game
// mixes two at most: when another one is asked for before the end, this one ends quickly and then the new one catches up.
#pragma once

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <optional>
#include <utility>

namespace scarlett::weather {

class Blend {
public:
    /// With 1 it is the whole of it, and for good.
    struct Put { const char* from; const char* to; float at; };

    /// What the server says, with names of GameWeather.h. Without the time that it takes, it is there already.
    void Take(const char* from, const char* to, uint64_t since, uint64_t overMs) {
        want_ = {from, to, since, from && !Same(from, to) ? overMs : 0};
        said_ = true;
    }

    std::optional<Put> Step(uint64_t now) {
        if (!want_.to || (!said_ && now < nextMs_)) return std::nullopt;
        const float passed = lastMs_ == 0 ? 0.0f : float((std::min<uint64_t>)(now - lastMs_, 1000));
        lastMs_ = now;
        nextMs_ = now + kStepMs;
        const bool said = std::exchange(said_, false);
        const float want = want_.overMs == 0 ? 1.0f : std::clamp(float(now - (std::min)(now, want_.since)) / float(want_.overMs), 0.0f, 1.0f);
        const bool was = at_ >= 1.0f;
        if (!to_ || want_.overMs == 0) {
            const bool first = !to_ || !Same(to_, want_.to);
            from_ = want_.from ? want_.from : want_.to;
            to_ = want_.to;
            at_ = want;
            if (at_ >= 1.0f) return first || said || !was ? std::optional<Put>({from_, to_, 1.0f}) : std::nullopt;
            return Put{from_, to_, at_};
        }
        if (!Same(to_, want_.to)) {
            if (at_ < 1.0f && Same(from_, want_.to)) {
                std::swap(from_, to_);  // back to the one that it came from
                at_ = 1.0f - at_;
            } else if (at_ < 1.0f) {
                at_ = (std::min)(at_ + passed / kHurryMs, 1.0f);
                return Put{from_, to_, (std::min)(at_, kAlmost)};
            } else {
                from_ = std::exchange(to_, want_.to);
                at_ = 0.0f;
            }
        } else if (was) return said ? std::optional<Put>({from_, to_, 1.0f}) : std::nullopt;
        at_ = (std::max)(at_, (std::min)(want, at_ + passed / kHurryMs));
        return Put{from_, to_, at_};
    }

    bool Changing() const { return to_ && at_ < 1.0f; }
    /// Somebody else put the weather: what there is now is not known.
    void Forget() { *this = Blend{}; }

private:
    static constexpr uint64_t kStepMs = 200;
    static constexpr float kHurryMs = 4000.0f;
    /// With 1 the game would leave for the weather that it likes.
    static constexpr float kAlmost = 0.999f;
    static bool Same(const char* a, const char* b) { return a && b && std::strcmp(a, b) == 0; }

    struct Want { const char* from = nullptr; const char* to = nullptr; uint64_t since = 0, overMs = 0; } want_;
    const char* from_ = nullptr;
    const char* to_ = nullptr;
    float at_ = 1.0f;
    bool said_ = false;
    uint64_t lastMs_ = 0, nextMs_ = 0;
};

}  // namespace scarlett::weather
