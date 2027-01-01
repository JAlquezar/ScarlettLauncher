// SPDX-License-Identifier: Apache-2.0
// The doors of the buildings: which ones a resource wants shut or open, and which ones another player has opened. Here it is decided
// what to ask of the game; BuildingDoors.h finds them in it and asks.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>
#include <optional>
#include <vector>

namespace scarlett::doors {

/// What the game keeps of each door, one bit for each thing.
inline constexpr uint32_t kLock = 0x1, kStuck = 0x200000, kBreaks = 0x1FC2;  // shut with a key; nobody moves it; the ways to break in

struct Door {
    uint64_t id = 0;    // the same one in every game
    float x = 0, y = 0, z = 0;
    uint32_t flags = 0;
    float ratio = 0;    // how open, from -1 to 1
    bool Locked() const { return (flags & kLock) != 0 && (flags & 0x280000u) != 0x80000u; }
    bool Open() const { return std::fabs(ratio) > 0.05f; }
};

/// What is said of the doors around a place.
struct Rule { float x = 0, y = 0, z = 0, metres = 0; bool locked = false; };
/// A door that a player has open.
struct Shared { uint64_t id = 0; uint32_t by = 0; float ratio = 0; bool forced = false; };
/// What the server has to know of a door next to this player.
struct Move { Door door; bool forced = false; };

inline float Apart(const Door& d, float x, float y, float z) {
    const float a = d.x - x, b = d.y - y, c = d.z - z;
    return std::sqrt(a * a + b * b + c * c);
}

/// A number of 16 bits, as the game keeps how open a door is.
inline float FromHalf(uint16_t h) {
    const int e = h >> 10 & 31, f = h & 0x3FF;
    const float v = e == 0 ? std::ldexp(float(f), -24) : e == 31 ? 0.0f : std::ldexp(1.0f + float(f) / 1024.0f, e - 15);
    return (h & 0x8000) != 0 ? -v : v;
}

struct Game {
    virtual ~Game() = default;
    /// The bits of `select` are as in `value`, and the ones of `release` as the game had them.
    virtual void Flags(uint64_t id, uint32_t select, uint32_t value, uint32_t release) = 0;
    virtual void Turn(uint64_t id, float ratio) = 0;
};

class Keeper {
public:
    static constexpr uint64_t kAgainMs = 1000, kQuietMs = 2500, kRepeatMs = 3000, kNewsMs = 300;
    static constexpr float kReachMeters = 4.0f, kShut = 0.02f, kApart = 0.3f;
    static constexpr int kTries = 4;

    /// @param rules the last one that speaks of a door is the one that counts
    void Want(std::vector<Rule> rules) { rules_ = std::move(rules); }
    /// @param self the number of this player
    void Share(const std::vector<Shared>& open, uint32_t self) {
        shared_.clear();
        for (const Shared& s : open) shared_[s.id] = s;
        self_ = self;
    }
    bool Idle() const { return rules_.empty() && shared_.empty() && held_.empty() && opened_.empty(); }
    size_t Held() const { return held_.size(); }

    /// @param near the doors that the game has loaded around the player, who is in x, y, z
    void Step(Game& game, const std::vector<Door>& near_, float x, float y, float z, uint64_t now, std::vector<Move>& news) {
        for (const Door& d : near_) {
            const auto said = Said(d);
            // One that somebody with the key has open is open for everybody, and then it is shut again.
            const auto s = shared_.find(d.id);
            // First what its player did, and then what this changes.
            if (Apart(d, x, y, z) <= kReachMeters) Watch(d, said.value_or(false), now, news);
            else seen_.erase(d.id);
            if (opened_.count(d.id) != 0 || (s != shared_.end() && s->second.by != self_)) Follow(game, d, now);
            else if (said) Keep(game, d, *said, now);
        }
        // What was changed stays in the game when the player goes away, so it is also given back from far.
        for (auto i = held_.begin(); i != held_.end();) {
            if (Said(i->second.door)) { ++i; continue; }
            Put(game, i->first, 0, 0, kLock | kStuck | kBreaks);
            i = held_.erase(i);
        }
        for (auto i = opened_.begin(); i != opened_.end();) {
            const bool there = std::any_of(near_.begin(), near_.end(), [&](const Door& d) { return d.id == i->first; });
            if (there || shared_.count(i->first) != 0) { ++i; continue; }
            if (i->second.unlocked) Put(game, i->first, 0, 0, kLock | kStuck);
            i = opened_.erase(i);
        }
    }

    /// In another world nothing that was seen counts. What was changed is given back in the next step.
    void Forget() { rules_.clear(); shared_.clear(); seen_.clear(); }

private:
    struct HeldDoor { Door door; uint64_t nextMs = 0; };
    struct Opened { int tries = 0; uint64_t nextMs = 0; bool unlocked = false, closing = false; };
    struct Seen { bool open = false, locked = false, mine = false; float ratio = 0; uint64_t saidMs = 0; };

    std::optional<bool> Said(const Door& d) const {
        for (auto r = rules_.rbegin(); r != rules_.rend(); ++r) if (Apart(d, r->x, r->y, r->z) <= r->metres) return r->locked;
        return std::nullopt;
    }

    /// A lock that is taken off here was not broken by the player.
    void Put(Game& game, uint64_t id, uint32_t select, uint32_t value, uint32_t release) {
        game.Flags(id, select, value, release);
        if (const auto s = seen_.find(id); s != seen_.end()) s->second.locked = false;
    }

    void Keep(Game& game, const Door& d, bool locked, uint64_t now) {
        HeldDoor& h = held_[d.id];
        h.door = d;
        if (now < h.nextMs) return;
        if (locked && std::fabs(d.ratio) > kShut) {
            // One that nobody moves does not shut either.
            if ((d.flags & kStuck) != 0) Put(game, d.id, 0, 0, kStuck);
            game.Turn(d.id, 0);
        } else if (locked && (!d.Locked() || (d.flags & kStuck) == 0 || (d.flags & kBreaks) != 0)) Put(game, d.id, kLock | kStuck | kBreaks, kLock | kStuck, 0);
        else if (!locked && (d.Locked() || (d.flags & kStuck) != 0)) Put(game, d.id, kLock | kStuck, 0, kBreaks);
        else return;
        h.nextMs = now + kAgainMs;
    }

    /// The doors that others opened, and shut again.
    void Follow(Game& game, const Door& d, uint64_t now) {
        const auto s = shared_.find(d.id);
        const bool theirs = s != shared_.end() && s->second.by != self_;
        Opened& mine = opened_[d.id];
        if (mine.closing == theirs) { mine.closing = !theirs; mine.tries = 0; mine.nextMs = 0; }
        if (!theirs && (std::fabs(d.ratio) <= kShut || mine.tries >= kTries || s != shared_.end())) {
            if (mine.unlocked) Put(game, d.id, 0, 0, kLock | kStuck);
            opened_.erase(d.id);
            return;
        }
        const float to = theirs ? s->second.ratio : 0.0f;
        if (now < mine.nextMs || mine.tries >= kTries || std::fabs(d.ratio - to) < kApart * 0.5f) return;
        if (theirs && !mine.unlocked && (d.Locked() || (d.flags & kStuck) != 0)) { Put(game, d.id, kLock | kStuck, 0, 0); mine.unlocked = true; }
        game.Turn(d.id, to);
        ++mine.tries;
        mine.nextMs = now + kAgainMs;
        quiet_[d.id] = now + kQuietMs;
    }

    void Watch(const Door& d, bool shut, uint64_t now, std::vector<Move>& news) {
        const auto had = seen_.find(d.id);
        const auto quiet = quiet_.find(d.id);
        const auto s = shared_.find(d.id);
        const bool waits = quiet != quiet_.end() && now < quiet->second, theirs = s != shared_.end() && s->second.by != self_;
        if (quiet != quiet_.end() && !waits) quiet_.erase(quiet);
        if (had == seen_.end() || waits || theirs || shut) {
            const bool mine = had != seen_.end() && had->second.mine && !theirs && !shut;
            seen_[d.id] = {d.Open(), d.Locked(), mine, d.ratio, had != seen_.end() ? had->second.saidMs : 0};
            return;
        }
        Seen& was = had->second;
        const bool forced = was.locked && !d.Locked(), moved = d.Open() != was.open || (d.Open() && std::fabs(d.ratio - was.ratio) > kApart);
        was.locked = d.Locked();
        if (!forced && !moved && !(was.mine && d.Open() && now >= was.saidMs + kRepeatMs)) return;
        if (!forced && now < was.saidMs + kNewsMs) return;
        was.open = d.Open();
        was.ratio = d.ratio;
        was.saidMs = now;
        // One that it did not open is not shut by this player.
        if (!was.open && !was.mine && !forced) return;
        was.mine = was.open;
        news.push_back({d, forced});
    }

    std::vector<Rule> rules_;
    std::map<uint64_t, Shared> shared_;
    std::map<uint64_t, HeldDoor> held_;
    std::map<uint64_t, Opened> opened_;
    std::map<uint64_t, Seen> seen_;
    std::map<uint64_t, uint64_t> quiet_;
    uint32_t self_ = 0;
};

}  // namespace scarlett::doors
