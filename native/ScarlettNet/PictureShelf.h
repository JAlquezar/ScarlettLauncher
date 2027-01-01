// SPDX-License-Identifier: Apache-2.0
// The drawings of the resources that the game has to have: as icons of its phone and of its map. Here is who wants each one, how many there
// may be and when they are put; PictureStore.h puts them in the real game.
//
// Those of the phone stay until the game closes: it may be drawing one at any moment. Those of the map take the place of icons that the game
// has and does not use, so there are few, and the one of the game comes back when nobody wants it.
#pragma once

#include "PictureFile.h"

#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace scarlett::picture {

inline constexpr size_t kMostInPhone = 32, kMostOnMap = 10;

enum class Use : uint8_t { Phone, Map };

/// What the real game does. Each thing says why not, or nothing.
struct Store {
    virtual ~Store() = default;
    /// "wait" when it is too soon.
    virtual std::string PutInPhone(const Image& p, uint64_t& name) = 0;
    virtual std::string PutOnMap(size_t place, const Image& p, uint32_t& name) = 0;
    /// Whether ours is still there: the game reads its icons again from time to time.
    virtual bool StillOnMap(size_t place) = 0;
    virtual void BackOnMap(size_t place) = 0;
};

class Shelf {
public:
    static constexpr const char* kWait = "wait";

    /// Somebody wants it. Each time has to be let go. @return its number, or zero and why
    uint64_t Want(std::shared_ptr<const Image> p, Use use, std::string& why) {
        const uint64_t id = p->id ^ (use == Use::Map ? 0x9E3779B97F4A7C15ull : 0);
        const auto it = all_.find(id);
        if (it != all_.end()) { ++it->second.wanted; return id; }
        Kept k;
        k.use = use;
        if (use == Use::Phone) {
            if (inPhone_ >= kMostInPhone) { why = "the phone already had 32 drawings since the game was opened"; return 0; }
            ++inPhone_;
        } else {
            size_t place = 0;
            for (; place < kMostOnMap && places_[place] != 0; ++place) {}
            if (place == kMostOnMap) { why = "there are already 10 drawings on the map, and there is no room for more"; return 0; }
            places_[place] = id;
            k.place = place;
        }
        k.image = std::move(p);
        k.wanted = 1;
        all_.emplace(id, std::move(k));
        return id;
    }
    void LetGo(uint64_t id) {
        const auto it = all_.find(id);
        if (it != all_.end() && it->second.wanted > 0) --it->second.wanted;
    }
    /// What the game calls it. Zero while it does not have it, or if it could not be.
    uint64_t Name(uint64_t id) const { const auto it = all_.find(id); return it == all_.end() ? 0 : it->second.name; }
    /// Another number each time that one arrives or goes away.
    uint32_t Changes() const { return changes_; }
    /// For the log: whether it is a warning, and what.
    std::vector<std::pair<bool, std::string>> TakeLines() { return std::exchange(lines_, {}); }

    /// Once per frame, in the thread where the scripts of the game run. One drawing at a time. @param off nothing of ours now
    void Step(Store& store, uint64_t now, bool off) {
        for (auto it = all_.begin(); it != all_.end();) {
            Kept& k = it->second;
            if (k.use != Use::Map || (k.wanted > 0 && !off)) { ++it; continue; }
            if (k.name != 0) { store.BackOnMap(k.place); k.name = 0; ++changes_; }
            if (k.wanted > 0) { k.failed = false; ++it; continue; }
            places_[k.place] = 0;
            it = all_.erase(it);
        }
        if (off || now < next_) return;
        if (now >= look_) {
            look_ = now + 500;
            for (auto& one : all_) if (one.second.use == Use::Map && one.second.name != 0 && !store.StillOnMap(one.second.place)) { one.second.name = 0; ++changes_; }
        }
        for (auto& one : all_) {
            Kept& k = one.second;
            if (k.name != 0 || k.failed || k.wanted == 0) continue;
            uint32_t name = 0;
            const std::string why = k.use == Use::Phone ? store.PutInPhone(*k.image, k.name) : store.PutOnMap(k.place, *k.image, name);
            if (why == kWait) { next_ = now + 500; return; }
            if (k.use == Use::Map) k.name = why.empty() ? name : 0;
            k.failed = !why.empty();
            const std::string what = std::to_string(k.image->width) + "x" + std::to_string(k.image->height) + (k.use == Use::Phone ? " in the phone" : " on the map");
            if (lines_.size() < 64) lines_.emplace_back(!why.empty(), "a drawing of " + what + (why.empty() ? "" : " could not be put: " + why));
            ++changes_;
            return;
        }
    }

private:
    struct Kept { Use use = Use::Phone; std::shared_ptr<const Image> image; int wanted = 0; size_t place = 0; uint64_t name = 0; bool failed = false; };

    std::map<uint64_t, Kept> all_;
    uint64_t places_[kMostOnMap]{};
    size_t inPhone_ = 0;
    uint32_t changes_ = 0;
    uint64_t next_ = 0, look_ = 0;
    std::vector<std::pair<bool, std::string>> lines_;
};

}  // namespace scarlett::picture
