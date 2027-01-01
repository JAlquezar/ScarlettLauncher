// SPDX-License-Identifier: Apache-2.0
// The mouth of whoever talks: while a voice is heard, the face of its copy plays the clips that the game has for talking. Each game knows who
// it hears, so nothing travels for this. A clip goes over the mood of the face and ends by itself.
#pragma once

#include "GameReads.h"

#include <map>
#include <string>
#include <utility>
#include <vector>

namespace scarlett::live {

class TalkFace {
public:
    /// Who talks now, with the body of each one. A body that is not there yet waits.
    void Step(uintptr_t base, uint64_t now, const std::vector<std::pair<std::string, abi::NativeHandle>>& talking) {
        for (auto it = faces_.begin(); it != faces_.end();) {
            bool still = false;
            for (const auto& t : talking) still = still || t.first == it->first;
            it = still ? std::next(it) : faces_.erase(it);
        }
        if (talking.empty() || !Ready(base, now)) return;
        for (const auto& [id, body] : talking) {
            if (!body.IsValid()) continue;
            Face& f = faces_[id];
            // A new body has none of what the other one was doing.
            if (f.body == body && now + kEarlyMs < f.untilMs) continue;
            // Never the same twice, and two that talk at once do not begin with the same one.
            f.clip = f.untilMs == 0 ? static_cast<int>(id.empty() ? 0 : static_cast<uint8_t>(id.back()) % kClips) : (f.clip + 1 + static_cast<int>(now % (kClips - 1))) % kClips;
            f.body = body;
            f.untilMs = now + kClip[f.clip].ms;
            game::PlayFacialAnim(base, body, abi::JoaatLower(kClip[f.clip].name), abi::JoaatLower(kSet));
        }
    }

    void Clear() { faces_.clear(); askedMs_ = 0; ready_ = false; }

private:
    struct Clip { const char* name; uint32_t ms; };
    struct Face { abi::NativeHandle body{}; uint64_t untilMs = 0; int clip = 0; };
    static constexpr const char* kSet = "face@face_human@gen_male@moods@layering";  // it is good for any human face
    static constexpr int kClips = 3;
    static constexpr Clip kClip[kClips] = {{"gm_talking_01_m", 3750}, {"gm_talking_02_m", 3000}, {"gm_talking_03_m", 1330}};
    static constexpr uint64_t kEarlyMs = 100, kLookMs = 250, kGiveUpMs = 10000, kRestMs = 60000;

    /// The clips stay in memory only while somebody asks for them, so it is looked at again now and then.
    bool Ready(uintptr_t base, uint64_t now) {
        if (now < restMs_) return false;
        if (ready_ && now - lookedMs_ < 5000) return true;
        if (!ready_ && askedMs_ != 0 && now - lookedMs_ < kLookMs) return false;
        lookedMs_ = now;
        const uint32_t set = abi::JoaatLower(kSet);
        ready_ = game::HasAnimDictLoaded(base, set);
        if (ready_) { askedMs_ = 0; return true; }
        if (askedMs_ == 0) askedMs_ = now;
        if (now - askedMs_ > kGiveUpMs) { restMs_ = now + kRestMs; askedMs_ = 0; return false; }  // this game does not have it now
        game::RequestAnimDict(base, set);
        return false;
    }

    std::map<std::string, Face> faces_;
    uint64_t askedMs_ = 0, lookedMs_ = 0, restMs_ = 0;
    bool ready_ = false;
};

}  // namespace scarlett::live
