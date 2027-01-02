// SPDX-License-Identifier: Apache-2.0
// The real posture of each player on their copy. It looks at the body of this player, tells how it is, and puts on each copy what
// its own player told. A jump, a punch or a fall need no order then: they are seen as they were. Off, or with somebody whose
// skeleton is another one, copies go on moving with the orders of LiveBody.h.
#pragma once

#include "BodyMirror.h"
#include "BodyRig.h"
#include "GameCalls.h"
#include "LiveWire.h"
#include "MotionFit.h"
#include "Trial.h"

#include <map>
#include <memory>
#include <string>

namespace scarlett::body {

/// Milliseconds of the fine clock: the usual one of Windows goes in steps of sixteen.
inline double FineMs() {
    static const double perMs = [] { LARGE_INTEGER f{}; QueryPerformanceFrequency(&f); return static_cast<double>(f.QuadPart) / 1000.0; }();
    LARGE_INTEGER t{};
    QueryPerformanceCounter(&t);
    return static_cast<double>(t.QuadPart) / perMs;
}

/// The skeleton of somebody, and how much its body leans from standing straight towards its heading.
struct Seen { uintptr_t skeleton = 0; Turn tilt; };

namespace world {

/// @param right, ahead, up the three sides of a body, in the world
inline Turn Lean(Spot right, Spot ahead, Spot up) {
    const double heading = std::atan2(static_cast<double>(right.y), static_cast<double>(ahead.y));
    const Turn level{0, 0, static_cast<float>(std::sin(-heading / 2)), static_cast<float>(std::cos(heading / 2))};
    right = level * right; ahead = level * ahead; up = level * up;
    const float sum = right.x + ahead.y + up.z;
    Turn q;
    if (sum > 0) q = {ahead.z - up.y, up.x - right.z, right.y - ahead.x, 1 + sum};
    else if (right.x > ahead.y && right.x > up.z) q = {1 + right.x - ahead.y - up.z, ahead.x + right.y, up.x + right.z, ahead.z - up.y};
    else if (ahead.y > up.z) q = {ahead.x + right.y, 1 + ahead.y - right.x - up.z, up.y + ahead.z, up.x - right.z};
    else q = {up.x + right.z, up.y + ahead.z, 1 + up.z - right.x - ahead.y, right.y - ahead.x};
    const float n = Dot(q, q);
    if (!(n > 1e-6f)) return Turn{};
    const float k = 1.0f / std::sqrt(n);
    return {q.x * k, q.y * k, q.z * k, q.w * k};
}

#ifdef SCARLETT_FAKE_GAME
inline bool Look(uintptr_t base, abi::NativeHandle ped, Seen& s) {
    const abi::Ent* e = abi::E(base, ped);
    if (e == nullptr || e->skeleton == 0) return false;
    s = Seen{e->skeleton, Turn{}};
    return true;
}
inline bool Install(uintptr_t) { return true; }
#else
inline bool LookAt(uintptr_t base, abi::NativeHandle ped, Seen& s) noexcept {
    alignas(16) abi::NativeHandle h = ped;
    __try {
        const uintptr_t p = reinterpret_cast<uintptr_t(__fastcall*)(const abi::NativeHandle*)>(base + abi::kRvaPedResolve)(&h);
        if (p == 0) return false;
        s.skeleton = reinterpret_cast<uintptr_t(__fastcall*)(uintptr_t)>(base + rig::kSkeletonOf)(p);
        Spot side[3];
        for (int i = 0; i < 3; ++i) std::memcpy(&side[i], reinterpret_cast<const void*>(p + 0x40 + 0x10 * i), sizeof(Spot));
        bool good = true;
        for (const Spot& v : side) good = good && Finite(v) && std::fabs(Length(v) - 1.0f) < 0.05f;
        s.tilt = good ? Lean(side[0], side[1], side[2]) : Turn{};
        return s.skeleton >= 0x10000;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
inline bool Look(uintptr_t base, abi::NativeHandle ped, Seen& s) { return ped.IsValid() && LookAt(base, ped, s); }
inline bool Install(uintptr_t base) {
    static constexpr uint8_t resolve[] = {0x56, 0x48, 0x83, 0xEC, 0x20, 0xE8, 0x86, 0x8F, 0x1C, 0xFB, 0x48, 0x85, 0xC0, 0x74, 0x1E, 0x48};
    return abi::MatchesPrologue(base, abi::kRvaPedResolve, resolve, sizeof(resolve)) &&
           abi::MatchesPrologue(base, rig::kSkeletonOf, rig::kSkeletonOfStart, sizeof(rig::kSkeletonOfStart)) && BodyHooks::Install(base);
}
#endif

inline bool PrintOf(uintptr_t skeleton, uint32_t& print, int& common) noexcept {
    __try {
        rig::Shape s;
        if (!rig::Look(skeleton, s)) return false;
        print = rig::Print(s);
        common = s.common;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

}  // namespace world

/// Where somebody is, and what goes with a posture.
struct Standing { abi::NativeHandle ped{}; double x = 0, y = 0, z = 0, heading = 0, vx = 0, vy = 0, vz = 0; uint8_t flags = 0; };

/// What was read of a body, as it is said: from standing straight towards its heading.
inline void Stand(Body& b, const Turn& tilt, const Standing& me) {
    b.turn[0] = tilt * b.turn[0];
    b.at[0] = tilt * b.at[0];
    b.x = me.x; b.y = me.y; b.z = me.z; b.heading = me.heading;
    b.vx = static_cast<float>(me.vx); b.vy = static_cast<float>(me.vy); b.vz = static_cast<float>(me.vz);
    b.flags = me.flags;
}
/// And the other way: a copy may lean by itself.
inline void Unlean(Shown& s, const Turn& tilt) {
    const Turn back = Back(tilt);
    if (!s.joints.empty() && s.joints.front().bone == 0) s.joints.front().turn = back * s.joints.front().turn;
    for (Shift& t : s.shifts) if (t.bone == 0) t.at = back * t.at;
}

class BodySync {
public:
    static constexpr const wchar_t* kFile = L"scarlett_body.trial";
    static constexpr int kFalls = 2;
    static constexpr double kProvedMs = 20000, kForgetMs = 30000;

    using Me = Standing;

    /// For the tests, where two games live in one program.
    void SetStage(Stage& s) { stage_ = &s; }
    Stage& Where() const { return *stage_; }

    /// Where it notes that it is being tried, in case the game closes.
    void Open(const std::wstring& directory, const std::string& version) {
        trial_.Open((directory.empty() || directory.back() == L'\\' ? directory : directory + L"\\") + kFile, version);
        refused_ = trial_.Falls() >= kFalls;
        opened_.store(true, std::memory_order_release);
    }
    /// The game closes in order.
    void OnExit() { if (trying_) trial_.Good(); }

    /// Before anybody is looked at in this frame.
    /// @param wanted the server speaks of postures, and nobody switched them off
    void Begin(uintptr_t base, double nowMs, bool wanted) {
        wanted = wanted && opened_.load(std::memory_order_acquire);
        on_ = wanted && !refused_ && !stage_->Broken() && Ready(base, nowMs);
        if (wanted && !on_ && !told_) {
            told_ = true;
            Say(refused_ ? "the game closed twice while the postures were being tried: with this version the copies move with orders"
                         : stage_->Broken() ? "a posture could not be written, so the copies move with orders again" : "the skeleton of this build is another one: the copies move with orders");
        }
        if (!on_) { if (was_) Clear(); return; }
        was_ = true;
        if (trying_ && nowMs - sinceMs_ > kProvedMs && stage_->Who().Known()) { trial_.Good(); trying_ = false; }
        stage_->Begin();
    }
    void End(double nowMs) {
        if (!on_) return;
        stage_->End();
        for (auto it = others_.begin(); it != others_.end();) it = nowMs - it->second.heardMs > kForgetMs ? others_.erase(it) : std::next(it);
    }
    bool On() const { return on_; }

    /// What this player does with the body, if there is something new to tell.
    bool Tell(uintptr_t base, double nowMs, const Me& me, bool somebodySees, live::Bytes& out) {
        if (!on_) return false;
        Seen s;
        if (!world::Look(base, me.ped, s)) return false;
        if (s.skeleton != own_ || nowMs - lookedMs_ > 2000) {
            if (!world::PrintOf(s.skeleton, print_, common_)) return false;
            own_ = s.skeleton;
            lookedMs_ = nowMs;
        }
        stage_->Learn(s.skeleton, print_, common_);
        const Hands& who = stage_->Who();
        if (!who.Known() || !somebodySees) { nextMs_ = nowMs; return false; }
        if (nowMs < nextMs_) return false;
        nextMs_ = nowMs - nextMs_ > Teller::kStepMs ? nowMs + Teller::kStepMs : nextMs_ + Teller::kStepMs;
        const int got = rig::ReadBody(s.skeleton, body_);
        if (got != 1) { ++stats_.unread; return false; }
        for (int i = 0; i < body_.bones; ++i) animated_[i] = who.Animated(i);
        Stand(body_, s.tilt, me);
        Pose p;
        if (!teller_.Tell(body_, animated_, nowMs, p)) return false;
        out = wire::Encode(p);
        ++stats_.told;
        stats_.bytes += static_cast<uint32_t>(out.size());
        return true;
    }

    /// The server gives each player a short number.
    void Card(uint16_t slot, const std::string& id) { names_[slot] = id; }
    void Hear(const live::Bytes& b, double arrivedMs) {
        Pose p;
        if (!on_ || !wire::Decode(b.data(), b.size(), p)) return;
        const auto name = names_.find(p.slot);
        if (name == names_.end()) { ++stats_.nameless; return; }
        Other& o = others_[name->second];
        if (o.player.Hear(std::move(p), arrivedMs)) ++stats_.heard;
        o.heardMs = arrivedMs;
    }

    /// Puts on a copy the posture of its player at the instant that has to be seen now.
    /// @returns how its player is, or nothing if this copy has to move as before
    const Shown* Show(uintptr_t base, double nowMs, const std::string& id, abi::NativeHandle ped) {
        if (!on_) return nullptr;
        const auto it = others_.find(id);
        if (it == others_.end()) return nullptr;
        Other& o = it->second;
        Seen s;
        if (!world::Look(base, ped, s)) return nullptr;
        if (s.skeleton != o.skeleton || nowMs - o.lookedMs > 1000) {
            if (!world::PrintOf(s.skeleton, o.print, o.common)) { o.skeleton = 0; return nullptr; }
            o.skeleton = s.skeleton;
            o.lookedMs = nowMs;
        }
        if (!o.player.At(nowMs, o.shown)) return nullptr;
        if (o.shown.rig != o.print) {
            if (!o.toldOther) { o.toldOther = true; Say("the skeleton of the copy of " + id.substr(0, 8) + " is not the one of its player"); }
            return nullptr;
        }
        Unlean(o.shown, s.tilt);
        if (!stage_->Put(s.skeleton, o.common, o.shown)) return nullptr;
        o.mirror.Step(base, ped, s.skeleton, o.shown, nowMs);
        ++stats_.shown;
        return &o.shown;
    }

    // ---- The movements that the resources bring (MotionFile.h)

    /// On somebody of this game: their player or a character that it moves. The others see it because the posture of each one goes to them.
    void Play(abi::NativeHandle ped, std::shared_ptr<const motion::Motion> what, const motion::Places& where, const motion::How& how, double nowMs) {
        Act& a = acts_[Key(ped)];
        // From one movement to the next one it goes without passing by how the game had the body.
        Shown before = a.motion && a.weight > 0 ? std::move(a.shown) : Shown{};
        const double was = a.motion ? a.weight : 0;
        a = Act{};
        a.before = std::move(before);
        a.ped = ped;
        a.motion = std::move(what);
        a.where = where;
        a.how = how;
        a.sinceMs = nowMs;
        a.began = was;
    }
    void Stop(abi::NativeHandle ped, double nowMs, double fadeMs) {
        const auto it = acts_.find(Key(ped));
        if (it == acts_.end() || it->second.endsMs >= 0) return;
        it->second.endsMs = nowMs;
        it->second.how.fadeOut = fadeMs;
    }
    bool Now(abi::NativeHandle ped, double nowMs, motion::Moving& out) const {
        const auto it = acts_.find(Key(ped));
        if (it == acts_.end()) return false;
        const Act& a = it->second;
        out.length = a.motion->Length();
        out.at = Where(a, nowMs);
        out.ends = a.endsMs >= 0;
        return true;
    }
    /// In each frame, after Begin.
    void Move(uintptr_t base, double nowMs) {
        for (auto it = acts_.begin(); it != acts_.end();) it = on_ && StepAct(base, nowMs, it->second) ? std::next(it) : acts_.erase(it);
    }

    /// Another session, or the copies go away.
    void Clear() {
        stage_->Clear();
        acts_.clear();
        others_.clear();
        names_.clear();
        teller_.Reset();
        own_ = 0;
        on_ = was_ = false;
    }

    std::vector<std::string> TakeNotes() { return std::exchange(notes_, {}); }
    /// For the log, or nothing when there was nothing to tell.
    std::string Summary(double nowMs) {
        const Stats s = std::exchange(stats_, {});
        const uint32_t written = stage_->Written();
        if (!on_) return {};
        int animated = 0;
        for (int i = 0; i < common_ && i < kMostBones; ++i) animated += stage_->Who().Animated(i) ? 1 : 0;
        char t[256];
        std::snprintf(t, sizeof(t), "body bones=%d animated=%d told=%u of %u bytes unread=%u heard=%u nameless=%u shown=%u written=%u", common_, animated, s.told, s.told != 0 ? s.bytes / s.told : 0,
            s.unread, s.heard, s.nameless, s.shown, written - written_);
        written_ = written;
        std::string all = t;
        for (auto& o : others_) {
            const std::string arms = o.second.mirror.Told();
            if (nowMs - o.second.heardMs > 3000 || all.size() >= 600) continue;
            std::snprintf(t, sizeof(t), "; %s %.0f ms late, %.0f left, %zu bones", o.first.substr(0, 8).c_str(), o.second.player.ReserveMs(), o.second.player.LeftMs(), o.second.shown.joints.size());
            all += t;
            if (!arms.empty()) all += ", " + arms;
        }
        return all;
    }

private:
    struct Act {
        abi::NativeHandle ped{};
        std::shared_ptr<const motion::Motion> motion;
        motion::Places where{};
        motion::How how;
        double sinceMs = 0, endsMs = -1, began = 0, weight = 0;
        uintptr_t skeleton = 0;
        int common = 0;
        motion::Fit fit;
        Shown shown, before;
    };
    using PedKey = std::pair<uint64_t, uint64_t>;
    static PedKey Key(abi::NativeHandle h) { uint64_t k[2]{}; static_assert(sizeof(h) == sizeof(k)); std::memcpy(k, &h, sizeof(k)); return {k[0], k[1]}; }

    /// The second of the movement that is seen now.
    static double Where(const Act& a, double nowMs) {
        const double length = a.motion->Length(), t = a.how.from + (nowMs - a.sinceMs) / 1000 * a.how.speed;
        return a.how.again && length > 0 ? std::fmod(t, length) : (std::min)(t, length);
    }
    /// @returns whether it goes on
    bool StepAct(uintptr_t base, double nowMs, Act& a) {
        Seen s;
        if (!world::Look(base, a.ped, s)) return false;
        if (s.skeleton != a.skeleton) {
            // Other clothes or another character: the movement goes on with the skeleton that there is now.
            int16_t parents[kMostBones];
            Turn turn[kMostBones];
            Spot at[kMostBones];
            if (!rig::ReadRest(s.skeleton, a.common, parents, turn, at)) return false;
            motion::Frame f;
            f.parent.assign(parents, parents + a.common);
            f.turn.assign(turn, turn + a.common);
            f.at.assign(at, at + a.common);
            if (const std::string why = a.fit.Set(a.motion, f, a.where, a.how.only); !why.empty()) { Say("a movement cannot be put on a body: " + why); return false; }
            a.skeleton = s.skeleton;
        }
        const double length = a.motion->Length(), gone = nowMs - a.sinceMs;
        if (a.endsMs < 0) {
            const double left = (length - a.how.from) * 1000 / a.how.speed;
            // So that it is going away when its last frame comes.
            if (!a.how.again && !a.how.stays && gone > left - a.how.fadeOut) a.endsMs = nowMs;
            if (a.how.ms > 0 && gone > a.how.ms) a.endsMs = nowMs;
        }
        double w = a.how.fadeIn > 0 ? (std::min)(1.0, a.began + gone / a.how.fadeIn) : 1.0;
        if (a.endsMs >= 0) {
            const double out = a.how.fadeOut > 0 ? 1 - (nowMs - a.endsMs) / a.how.fadeOut : 0;
            if (out <= 0) return false;
            w *= out;
        }
        a.weight = w;
        a.fit.At(Where(a, nowMs), a.how, a.shown);
        if (!a.before.joints.empty()) {
            const double t = a.how.fadeIn > 0 ? gone / a.how.fadeIn : 1;
            if (t >= 1 || a.before.joints.size() != a.shown.joints.size()) a.before = Shown{};
            else {
                for (size_t i = 0; i < a.shown.joints.size(); ++i) a.shown.joints[i].turn = Between(a.before.joints[i].turn, a.shown.joints[i].turn, static_cast<float>(t));
                for (size_t i = 0; i < (std::min)(a.shown.shifts.size(), a.before.shifts.size()); ++i) a.shown.shifts[i].at = Between(a.before.shifts[i].at, a.shown.shifts[i].at, static_cast<float>(t));
            }
        }
        a.shown.weight = static_cast<float>(w);
        moved_ = a.shown;
        Unlean(moved_, s.tilt);
        return stage_->Put(s.skeleton, a.common, moved_);
    }

    struct Stats { uint32_t told = 0, bytes = 0, unread = 0, heard = 0, nameless = 0, shown = 0; };
    struct Other {
        PosePlayer player;
        Shown shown;
        Mirror mirror;
        double heardMs = 0, lookedMs = 0;
        uintptr_t skeleton = 0;
        uint32_t print = 0;
        int common = 0;
        bool toldOther = false;
    };

    bool Ready(uintptr_t base, double nowMs) {
        if (state_ == 0) {
            trial_.Begin();
            trying_ = true;
            sinceMs_ = nowMs;
            state_ = world::Install(base) ? 1 : -1;
            if (state_ < 0) { trial_.Good(); trying_ = false; }
            else Say("postures ready");
        }
        return state_ > 0;
    }
    void Say(const std::string& text) { if (notes_.size() < 20) notes_.push_back(text); }

    Stage* stage_ = &TheStage();
    Trial trial_;
#ifdef SCARLETT_FAKE_GAME
    std::atomic<bool> opened_{true};
#else
    std::atomic<bool> opened_{false};
#endif
    bool refused_ = false, trying_ = false, told_ = false, on_ = false, was_ = false;
    int state_ = 0;
    double sinceMs_ = 0;

    Teller teller_;
    Body body_;
    bool animated_[kMostBones]{};
    uintptr_t own_ = 0;
    uint32_t print_ = 0, written_ = 0;
    int common_ = 0;
    double lookedMs_ = 0, nextMs_ = 0;

    std::map<uint16_t, std::string> names_;
    std::map<std::string, Other> others_;
    std::map<PedKey, Act> acts_;
    Shown moved_;
    std::vector<std::string> notes_;
    Stats stats_;
};

}  // namespace scarlett::body
