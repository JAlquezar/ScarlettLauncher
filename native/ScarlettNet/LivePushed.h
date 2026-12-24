// SPDX-License-Identifier: Apache-2.0
// Objects of the map that somebody pushes: bins, cones, boxes, tables. Both games have the same ones, so a model and the place
// where it was say which one it is. Whoever pushes it tells where it goes; the rest put theirs there.
#pragma once

#include "LiveBody.h"

#include <map>

namespace scarlett::live {

class PushedThings {
public:
    static constexpr uint64_t kScanMs = 200, kBusyMs = 100, kSettleMs = 500, kStopMs = 600, kTheirsMs = 1500, kForgetMs = 8000;
    static constexpr float kOnFootMeters = 18.0f, kDrivingMeters = 30.0f;
    static constexpr double kMovedMeters = 0.04, kReachOnFoot = 3.0, kReachDriving = 8.0, kSameMeters = 0.25, kApplyMeters = 70.0;
    static constexpr int kMost = 96, kNewsPerLook = 10, kSearches = 3;

    void Sample(uintptr_t base, uint64_t now, const abi::Vec3& me, bool driving, std::vector<ObjectMove>& out) {
        if (now < nextMs_) return;
        nextMs_ = now + (busy_ ? kBusyMs : kScanMs);
        busy_ = false;
        const int n = game::ObjectsAround(base, me, driving ? kDrivingMeters : kOnFootMeters, seen_, kMost);
        for (int i = 0; i < n; ++i) Track(base, now, me, driving, seen_[i], things_[seen_[i].key], out);
        // What this player sent flying may end far away, and where it ends is what counts.
        for (auto& kv : things_) {
            Thing& t = kv.second;
            const One* o = t.mine && t.seenMs != now ? Find(t.model, t.home) : nullptr;
            if (o == nullptr || !o->object.IsValid() || !abi::DoesEntityExist(base, o->object)) continue;
            const abi::Vec3 at = abi::GetEntityCoords(base, o->object, true);
            Track(base, now, me, driving, game::ObjectSeen{o->object, kv.first, at.x, at.y, at.z, false}, t, out);
        }
        for (auto it = things_.begin(); it != things_.end();) it = now - it->second.seenMs > kForgetMs ? things_.erase(it) : std::next(it);
    }

    void Tell(const ObjectMove& m, uint64_t now) {
        One* o = Find(m.model, At(m.homeX, m.homeY, m.homeZ));
        if (o == nullptr) {
            if (list_.size() >= 256) list_.erase(list_.begin());
            list_.push_back(One{});
            o = &list_.back();
        } else if (o->act.player == m.player && !Newer(m.seq, o->act.seq)) return;
        o->act = m;
        o->newsMs = now;
        o->own = o->done = false;
        o->tries = 0;
    }

    /// Every frame, so that they move without jumps.
    void Play(uintptr_t base, uint64_t now, const abi::Vec3& me) {
        int searches = kSearches;
        for (One& o : list_) {
            const abi::Vec3 to = At(o.act.x, o.act.y, o.act.z);
            if (Apart(to, me.x, me.y, me.z) > kApplyMeters) { o.object = NativeHandle{}; o.done = false; continue; }
            if (o.done && now < o.checkMs) continue;
            o.checkMs = now + 1000;
            if (!o.object.IsValid() || !abi::DoesEntityExist(base, o.object)) {
                // The game made it again, in its first place.
                o.object = NativeHandle{};
                o.done = false;
                if (now < o.searchMs || searches <= 0) continue;
                --searches;
                if (!Search(base, o)) { o.searchMs = now + (std::min)(10000ull, 300ull << (std::min)(5, o.tries++)); continue; }
            }
            if (o.done) continue;
            const abi::Vec3 at = abi::GetEntityCoords(base, o.object, true);
            const double away = Apart(at, to.x, to.y, to.z);
            const bool rest = o.act.rest || now - o.newsMs > kTheirsMs;
            if (rest || away > 2.0) {
                if (away > 0.02) abi::SetEntityCoordsNoOffset(base, o.object, to.x, to.y, to.z);
                abi::SetEntityRotation(base, o.object, Rad(o.act.pitch), Rad(o.act.roll), Rad(o.act.yaw));
                abi::SetEntityVelocity(base, o.object, 0.0f, 0.0f, 0.0f);
                if (rest) o.done = true;
                ++placed;
            } else {
                const auto speed = [](double d) { return static_cast<float>((std::max)(-15.0, (std::min)(15.0, d / 0.12))); };
                abi::SetEntityVelocity(base, o.object, speed(to.x - at.x), speed(to.y - at.y), speed(to.z - at.z));
            }
        }
    }

    void Clear() { things_.clear(); list_.clear(); busy_ = false; }
    size_t Known() const { return list_.size(); }
    uint32_t placed = 0;

private:
    struct Thing {
        abi::Vec3 home{}, last{};
        uint64_t model = 0, seenMs = 0, sinceMs = 0, movedMs = 0;
        bool looked = false, ignored = false, mine = false;
    };
    struct One {
        ObjectMove act;
        NativeHandle object{};
        uint64_t newsMs = 0, searchMs = 0, checkMs = 0;
        bool own = false, done = false;
        int tries = 0;
    };

    void Track(uintptr_t base, uint64_t now, const abi::Vec3& me, bool driving, const game::ObjectSeen& s, Thing& t, std::vector<ObjectMove>& out) {
        const bool fresh = t.seenMs == 0 || now - t.seenMs > kForgetMs;
        const double moved = fresh ? 0.0 : Apart(t.last, s.x, s.y, s.z);
        t.seenMs = now;
        if (fresh) { t = Thing{}; t.seenMs = t.sinceMs = now; t.home = t.last = At(s.x, s.y, s.z); return; }
        if (moved < kMovedMeters) { Stopped(base, now, s, t, out); return; }
        // Where it was counts too: what somebody hits hard is already far away at the next look.
        const double away = (std::min)(std::hypot(s.x - me.x, s.y - me.y), std::hypot(t.last.x - me.x, t.last.y - me.y));
        t.last = At(s.x, s.y, s.z);
        // The game is still putting it in its place.
        if (now - t.sinceMs < kSettleMs) { t.home = t.last; return; }
        if (t.ignored || (!t.looked && !Look(base, s, t))) return;
        busy_ = true;
        if (Theirs(t, now)) { t.mine = false; return; }
        if (away < (driving ? kReachDriving : kReachOnFoot)) t.mine = true;
        if (!t.mine) return;
        t.movedMs = now;
        if (out.size() < kNewsPerLook) Say(base, now, s, t, false, out);
    }

    static float Rad(double degrees) { return static_cast<float>(degrees * 0.017453292519943295); }
    static double Deg(float radians) { return std::remainder(radians * 57.29577951308232, 360.0); }

    One* Find(uint64_t model, const abi::Vec3& home) {
        One* found = nullptr;
        double best = kSameMeters;  // two boxes of a pile are half a metre apart
        for (One& o : list_) {
            if (o.act.model != model) continue;
            const double d = Apart(home, o.act.homeX, o.act.homeY, o.act.homeZ);
            if (d < best) { best = d; found = &o; }
        }
        return found;
    }

    bool Theirs(const Thing& t, uint64_t now) {
        const One* o = Find(t.model, t.home);
        return o != nullptr && !o->own && now - o->newsMs < kTheirsMs;
    }

    static NativeHandle Reach(uintptr_t base, const game::ObjectSeen& s) {
        game::ObjectSeen here[8];
        const int n = game::ObjectsNear(base, At(s.x, s.y, s.z), 0.5f, false, here, 8);
        for (int i = 0; i < n; ++i) if (here[i].key == s.key) return here[i].handle;
        return NativeHandle{};
    }

    /// Weapons, things in a hand and what a script made also move, and they are not objects of the map.
    bool Look(uintptr_t base, const game::ObjectSeen& s, Thing& t) {
        const NativeHandle h = Reach(base, s);
        if (!h.IsValid()) return false;
        t.looked = true;
        t.model = abi::GetEntityModel(base, h);
        t.ignored = t.model == 0 || abi::IsEntityAMissionEntity(base, h) || game::IsEntityAttached(base, h);
        if (t.ignored) return false;
        // It was already out of its place when this player came: its first place is the one that everybody knows.
        for (const One& o : list_) if (o.act.model == t.model && Apart(t.home, o.act.x, o.act.y, o.act.z) < kSameMeters) t.home = At(o.act.homeX, o.act.homeY, o.act.homeZ);
        return true;
    }

    void Stopped(uintptr_t base, uint64_t now, const game::ObjectSeen& s, Thing& t, std::vector<ObjectMove>& out) {
        if (!t.mine) return;
        busy_ = true;
        if (now - t.movedMs < kStopMs) return;
        t.mine = false;
        if (!Theirs(t, now)) Say(base, now, s, t, true, out);
    }

    void Say(uintptr_t base, uint64_t now, const game::ObjectSeen& s, Thing& t, bool rest, std::vector<ObjectMove>& out) {
        const NativeHandle h = Reach(base, s);
        if (!h.IsValid()) return;
        const abi::Vec3 turn = abi::GetEntityRotation(base, h, 2);
        One* o = Find(t.model, t.home);
        if (o == nullptr) {
            if (list_.size() >= 256) list_.erase(list_.begin());
            list_.push_back(One{});
            o = &list_.back();
        }
        seq_ = seq_ == 0 ? FirstSeq(now) : seq_ + 1;
        ObjectMove m;
        m.seq = seq_;
        m.rest = rest;
        m.model = t.model;
        m.homeX = t.home.x; m.homeY = t.home.y; m.homeZ = t.home.z;
        m.x = s.x; m.y = s.y; m.z = s.z;
        m.pitch = Deg(turn.x); m.roll = Deg(turn.y); m.yaw = Deg(turn.z);
        // It is also kept here: if this player goes away and comes back, the game will have put it in its first place.
        o->act = m;
        o->own = o->done = true;
        o->object = h;
        o->newsMs = now;
        o->checkMs = now + 1000;
        out.push_back(m);
    }

    static bool Search(uintptr_t base, One& o) {
        for (const abi::Vec3& place : {At(o.act.homeX, o.act.homeY, o.act.homeZ), At(o.act.x, o.act.y, o.act.z)}) {
            game::ObjectSeen here[12];
            const int n = game::ObjectsNear(base, place, 1.0f, false, here, 12);
            double best = 0.4;
            for (int i = 0; i < n; ++i) {
                const double d = Apart(place, here[i].x, here[i].y, here[i].z);
                if (d >= best || abi::GetEntityModel(base, here[i].handle) != o.act.model) continue;
                best = d;
                o.object = here[i].handle;
            }
            if (o.object.IsValid()) return true;
        }
        return false;
    }

    game::ObjectSeen seen_[kMost];
    std::map<uint64_t, Thing> things_;
    std::vector<One> list_;
    uint64_t nextMs_ = 0;
    uint32_t seq_ = 0;
    bool busy_ = false;
};

}  // namespace scarlett::live
