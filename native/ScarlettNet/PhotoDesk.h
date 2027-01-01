// SPDX-License-Identifier: Apache-2.0
// The photos of the game that the resources ask for, one after another. Who takes them is a Camera: FramePhoto.h in the game.
#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace scarlett::photo {

inline constexpr uint32_t kLeastWide = 64, kMostWide = 1920, kUsualWide = 1280;

struct Photo { uint64_t number = 0; uint32_t width = 0, height = 0; std::string jpeg, why; };

class Camera {
public:
    virtual ~Camera() = default;
    /// @return its number, or zero while there is another one
    virtual uint64_t Ask(uint32_t wide, float quality) = 0;
    /// The one that was asked for, once, when it is done.
    virtual bool Take(Photo& out) = 0;
    /// It is not waited for any more.
    virtual void GiveUp(const char* why) = 0;
};

/// Of the thread of the scripts.
class Desk {
public:
    static constexpr size_t kMostAtOnce = 4, kMostBytes = 3u << 20;       // among all the resources, also the ones that nobody has picked up
    static constexpr uint64_t kEachMs = 1000, kWaitMs = 6000, kKeepMs = 20000;
    enum class Is : uint8_t { Unknown, Waiting, Done };

    /// @return its number, or zero and why not
    uint64_t Want(uint32_t instance, uint32_t wide, float quality, uint64_t now, std::string& why) {
        const auto last = std::find_if(last_.begin(), last_.end(), [&](const auto& x) { return x.first == instance; });
        if (last != last_.end() && now < last->second + kEachMs) { why = "one each second for each resource"; return 0; }
        if (shots_.size() >= kMostAtOnce) { why = "there are already " + std::to_string(kMostAtOnce) + " photos being taken or not picked up"; return 0; }
        if (last != last_.end()) last->second = now; else last_.emplace_back(instance, now);
        Shot s;
        s.number = ++number_;
        s.instance = instance;
        s.wide = std::clamp(wide, kLeastWide, kMostWide);
        s.quality = std::clamp(quality, 0.1f, 1.0f);
        s.at = now;
        shots_.push_back(std::move(s));
        return number_;
    }
    /// Once it is done it is given only one time, and only to who asked for it.
    Is Pick(uint64_t number, uint32_t instance, Photo& out) {
        const auto it = std::find_if(shots_.begin(), shots_.end(), [&](const Shot& s) { return s.number == number && s.instance == instance; });
        if (it == shots_.end()) return Is::Unknown;
        if (it->state != State::Done) return Is::Waiting;
        out = std::move(it->photo);
        shots_.erase(it);
        return Is::Done;
    }
    bool Empty() const { return shots_.empty() && asked_ == 0; }
    void Step(Camera& camera, uint64_t now) {
        Photo p;
        if (asked_ != 0 && camera.Take(p)) {
            if (p.jpeg.size() > kMostBytes) { p.jpeg.clear(); p.why = "it is too big"; }
            if (Shot* const s = Of(State::Taking); s && p.number == asked_) { s->photo = std::move(p); s->state = State::Done; s->at = now; }
            asked_ = 0;
        }
        if (Shot* const s = Of(State::Taking); s && now >= s->at + kWaitMs) {  // the one of a camera that answers later is thrown away
            camera.GiveUp("the game is not showing frames");
            s->photo.why = "the game is not showing frames";
            s->state = State::Done;
            s->at = now;
        }
        if (Shot* const s = Of(State::Waiting); s && asked_ == 0)
            if ((asked_ = camera.Ask(s->wide, s->quality)) != 0) { s->state = State::Taking; s->at = now; }
        // One that waits too long for its turn says it too, and nobody keeps one for ever.
        for (Shot& s : shots_) if (s.state == State::Waiting && now >= s.at + kWaitMs * kMostAtOnce) { s.photo.why = "the game is not showing frames"; s.state = State::Done; s.at = now; }
        shots_.erase(std::remove_if(shots_.begin(), shots_.end(), [&](const Shot& s) { return s.state == State::Done && now >= s.at + kKeepMs; }), shots_.end());
    }
    void Forget(uint32_t instance) {
        shots_.erase(std::remove_if(shots_.begin(), shots_.end(), [&](const Shot& s) { return s.instance == instance; }), shots_.end());
        last_.erase(std::remove_if(last_.begin(), last_.end(), [&](const auto& x) { return x.first == instance; }), last_.end());
    }

private:
    enum class State : uint8_t { Waiting, Taking, Done };
    struct Shot { uint64_t number = 0; uint32_t instance = 0, wide = 0; float quality = 0; uint64_t at = 0; State state = State::Waiting; Photo photo; };
    Shot* Of(State which) { const auto it = std::find_if(shots_.begin(), shots_.end(), [&](const Shot& s) { return s.state == which; }); return it == shots_.end() ? nullptr : &*it; }

    std::vector<Shot> shots_;
    std::vector<std::pair<uint32_t, uint64_t>> last_;  // when each resource asked for its last one
    uint64_t number_ = 0, asked_ = 0;                  // asked_: the number of the camera
};

}  // namespace scarlett::photo
