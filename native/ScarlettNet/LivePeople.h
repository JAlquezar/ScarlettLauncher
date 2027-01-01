// SPDX-License-Identifier: Apache-2.0
// The posture of the characters of the street. Each game tells how the nearest ones that it moves have their body, and puts on the
// copies of the others what their own game told: seated, leaning on a wall, with the phone, running away. A few of them, few bones
// and not in each frame, so that a full street costs the same as a quiet one. See BodySync.h for the players.
#pragma once

#include "BodySync.h"
#include "FrameShare.h"
#include "LiveNpc.h"

namespace scarlett::live {

class PeoplePoses {
public:
    static constexpr uint8_t kStepMs = 90;
    static constexpr double kChooseMs = 250, kRestMs = 350, kForgetMs = 5000;
    static constexpr double kNearMeters = 45, kStayMeters = 5;  // from another player
    static constexpr size_t kTold = 10, kEachFrame = 2, kShown = 32;
    static constexpr int kJoints = 64;

    // ---- The ones that this game moves

    /// @param peers the other players: nobody else would see it
    void Tell(uintptr_t base, double nowMs, body::Stage& stage, const std::vector<NpcView>& npcs, const std::vector<PeerView>& peers, std::vector<Bytes>& out) {
        if (nowMs >= chooseMs_) { chooseMs_ = nowMs + kChooseMs; Choose(nowMs, npcs, peers); }
        for (size_t i = 0; i < kEachFrame; ++i) {
            Own* next = nullptr;
            uint32_t id = 0;
            for (auto& kv : own_) if (kv.second.chosen && kv.second.nextMs <= nowMs && (next == nullptr || kv.second.nextMs < next->nextMs)) { next = &kv.second; id = kv.first; }
            if (next == nullptr || !share::TheShare().May(share::Work::Posing)) return;
            const auto n = std::find_if(npcs.begin(), npcs.end(), [&](const NpcView& v) { return v.netId == id; });
            if (n == npcs.end()) { next->chosen = false; continue; }
            next->nextMs = nowMs - next->nextMs > kStepMs ? nowMs + kStepMs : next->nextMs + kStepMs;
            Bytes b;
            if (Read(base, nowMs, stage, *n, *next, b)) { ++stats_.told; stats_.bytes += static_cast<uint32_t>(b.size()); out.push_back(std::move(b)); }
        }
    }

    // ---- The copies

    void Hear(const Bytes& b, double arrivedMs) {
        body::Pose p;
        if (b.size() <= 4 || !body::wire::Decode(b.data() + 4, b.size() - 4, p)) return;
        uint32_t id = 0;
        for (int i = 0; i < 4; ++i) id |= static_cast<uint32_t>(b[static_cast<size_t>(i)]) << (8 * i);
        if (others_.size() >= 4 * kShown && others_.count(id) == 0) return;
        Other& o = others_[id];
        if (o.player.Hear(std::move(p), arrivedMs)) ++stats_.heard;
        o.heardMs = arrivedMs;
    }

    /// Who is behind each posture that is heard: without news from somebody its copy moves as always.
    void Begin(double nowMs) {
        shown_ = 0;
        for (auto it = others_.begin(); it != others_.end();) it = nowMs - it->second.heardMs > kForgetMs ? others_.erase(it) : std::next(it);
    }
    /// @returns how its character is now, or nothing when this copy has to move as before
    const body::Shown* Show(uintptr_t base, double nowMs, body::Stage& stage, const NpcView& n) {
        const auto it = others_.find(n.netId);
        if (it == others_.end() || shown_ >= kShown) return nullptr;
        Other& o = it->second;
        // It changed hands: the new one counts the time in its own way.
        if (o.owner != n.owner) { if (!o.owner.empty()) { o.player.Reset(); o.guide.Reset(); } o.owner = n.owner; }
        if (n.mine || !n.alive || !n.ped.IsValid() || abi::IsPedInAnyVehicle(base, n.ped)) return nullptr;
        body::Seen s;
        if (!body::world::Look(base, n.ped, s)) return nullptr;
        if (s.skeleton != o.skeleton || nowMs - o.lookedMs > 1000) {
            if (!body::world::PrintOf(s.skeleton, o.print, o.common)) { o.skeleton = 0; return nullptr; }
            o.skeleton = s.skeleton;
            o.lookedMs = nowMs;
        }
        if (!o.player.At(nowMs, o.shown)) { o.guide.Reset(); return nullptr; }
        if (o.shown.rig != o.print) { ++stats_.others; return nullptr; }
        body::Unlean(o.shown, s.tilt);
        if (!stage.Put(s.skeleton, o.common, o.shown)) return nullptr;
        ++shown_;
        ++stats_.shown;
        return &o.shown;
    }
    /// Where its copy goes in this frame.
    body::Guide::Move Lead(uint32_t netId, double nowMs, const abi::Vec3& at) {
        Other& o = others_[netId];
        const body::Guide::Move m = o.guide.Step((nowMs - o.guidedMs) / 1000.0, o.shown, at.x, at.y, at.z);
        o.guidedMs = nowMs;
        return m;
    }

    bool Any() const { return !own_.empty() || !others_.empty(); }
    void Clear() { own_.clear(); others_.clear(); chooseMs_ = 0; shown_ = 0; }

    /// For the log, or nothing when there was nothing to tell.
    std::string Summary() {
        const Stats s = std::exchange(stats_, {});
        if (s.told + s.heard + s.learning + s.still + s.unread == 0) return {};
        char t[200];
        std::snprintf(t, sizeof(t), "street bodies told=%u of %u bytes learning=%u still=%u unread=%u heard=%u shown=%u another skeleton=%u", s.told, s.told != 0 ? s.bytes / s.told : 0, s.learning, s.still, s.unread,
            s.heard, s.shown, s.others);
        return t;
    }

private:
    struct Stats { uint32_t told = 0, bytes = 0, learning = 0, still = 0, unread = 0, heard = 0, shown = 0, others = 0; };
    struct Own {
        bool chosen = false;
        double nextMs = 0, seenMs = 0;
        uint64_t look = 0;
        body::Teller teller{kStepMs, kJoints};
    };
    struct Other {
        body::PosePlayer player;
        body::Shown shown;
        body::Guide guide;
        std::string owner;
        double heardMs = 0, lookedMs = 0, guidedMs = 0;
        uintptr_t skeleton = 0;
        uint32_t print = 0;
        int common = 0;
    };

    /// The nearest ones to somebody else. Whoever was chosen stays a little further, so that two at the same distance do not take turns.
    void Choose(double nowMs, const std::vector<NpcView>& npcs, const std::vector<PeerView>& peers) {
        std::vector<std::pair<double, uint32_t>> all;
        for (const NpcView& n : npcs) {
            if (!n.mine || !n.alive || !n.ped.IsValid()) continue;
            double nearest = 1e9;
            for (const PeerView& p : peers) nearest = (std::min)(nearest, std::sqrt((p.x - n.x) * (p.x - n.x) + (p.y - n.y) * (p.y - n.y) + (p.z - n.z) * (p.z - n.z)));
            const auto it = own_.find(n.netId);
            if (it != own_.end() && it->second.chosen) nearest -= kStayMeters;
            if (nearest < kNearMeters - kStayMeters) all.emplace_back(nearest, n.netId);
        }
        std::sort(all.begin(), all.end());
        if (all.size() > kTold) all.resize(kTold);
        for (auto& kv : own_) kv.second.chosen = false;
        double at = nowMs;
        for (const auto& a : all) {
            Own& o = own_[a.second];
            if (o.seenMs == 0) o.nextMs = at += 1;  // in the order of who is nearest
            o.chosen = true;
            o.seenMs = nowMs;
        }
        for (auto it = own_.begin(); it != own_.end();) it = nowMs - it->second.seenMs > kForgetMs ? own_.erase(it) : std::next(it);
    }

    bool Read(uintptr_t base, double nowMs, body::Stage& stage, const NpcView& n, Own& o, Bytes& out) {
        if (abi::IsPedInAnyVehicle(base, n.ped) || abi::IsPedDeadOrDying(base, n.ped)) { o.nextMs = nowMs + kRestMs; return false; }
        body::Seen s;
        if (!body::world::Look(base, n.ped, s) || body::rig::ReadBody(s.skeleton, body_) != 1) { ++stats_.unread; o.nextMs = nowMs + kRestMs; return false; }
        // The game does not animate whoever nobody looks at here: a body like that is never the same twice, and a statue would be told.
        const uint64_t look = Glance(body_), before = std::exchange(o.look, look);
        if (look == before) { ++stats_.still; o.nextMs = nowMs + kRestMs; return false; }
        const body::Hands* who = stage.Watch(s.skeleton, body_.rig, body_.bones);
        if (who == nullptr || !who->Known()) { ++stats_.learning; return false; }
        for (int i = 0; i < body_.bones; ++i) animated_[i] = who->Animated(i);

        body::Standing me;
        const abi::Vec3 at = abi::GetEntityCoords(base, n.ped, true), v = abi::GetEntityVelocity(base, n.ped);
        me.x = at.x; me.y = at.y; me.z = at.z;
        me.vx = v.x; me.vy = v.y; me.vz = v.z;
        me.heading = abi::GetEntityHeading(base, n.ped);
        me.flags = static_cast<uint8_t>((game::IsPedFalling(base, n.ped) || game::IsPedJumping(base, n.ped) ? body::kPoseAir : 0) | (abi::IsPedRagdoll(base, n.ped) ? body::kPoseLimp : 0) |
                                        (game::IsPedClimbing(base, n.ped) ? body::kPoseClimbs : 0) | (game::IsPedSwimming(base, n.ped) ? body::kPoseWater : 0));
        body::Stand(body_, s.tilt, me);
        body::Pose p;
        if (!o.teller.Tell(body_, animated_, nowMs, p)) return false;
        const Bytes bones = body::wire::Encode(p);
        out.reserve(4 + bones.size());
        for (int i = 0; i < 4; ++i) out.push_back(static_cast<uint8_t>(n.netId >> (8 * i)));
        out.insert(out.end(), bones.begin(), bones.end());
        return true;
    }

    static uint64_t Glance(const body::Body& b) {
        uint64_t h = 1469598103934665603ull;
        for (int i = 0; i < b.bones; ++i) {
            uint64_t w[2];
            std::memcpy(w, &b.turn[static_cast<size_t>(i)], sizeof(w));
            h = (h ^ w[0]) * 1099511628211ull;
            h = (h ^ w[1]) * 1099511628211ull;
        }
        return h;
    }

    std::map<uint32_t, Own> own_;
    std::map<uint32_t, Other> others_;
    body::Body body_;
    bool animated_[body::kMostBones]{};
    double chooseMs_ = 0;
    size_t shown_ = 0;
    Stats stats_;
};

}  // namespace scarlett::live
