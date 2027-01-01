// SPDX-License-Identifier: Apache-2.0
// Makes the copy of a player do what its player does: jump, climb, fall, swim, take cover, hit, reload, shoot from a car.
// While one of those movements lasts, nothing else may move the copy: Step says so.
#pragma once

#include "GameReads.h"
#include "LiveRules.h"

#include <algorithm>
#include <cstdio>

namespace scarlett::live {

using abi::NativeHandle;

/// What this game knows of another player.
struct PeerView {
    std::string id;
    NativeHandle ped{}, vehicle{};
    bool alive = false, aiming = false, shooting = false;
    int seat = -1;                      // 0 is the driver
    uint32_t weapon = 0;
    double x = 0, y = 0, z = 0, heading = 0, vx = 0, vy = 0, vz = 0;
    double Speed() const { return std::sqrt(vx * vx + vy * vy); }
};

/// Nothing, everything, the tasks only (the weapon may change), its place only (it aims and shoots, but does not walk), or what its
/// player is seen to do: no order at all, since its posture says it.
enum class Hold : uint8_t { None = 0, Body = 1, Tasks = 2, Place = 3, Posed = 4 };

/// Where a copy with the posture of its player has to be, at the instant that is being shown.
struct PosedCopy { std::string id; double x = 0, y = 0, vx = 0, vy = 0; };

constexpr uint32_t kUnarmed = 0xA2719263u, kAnyPattern = 0x5D60E4E0u;
inline bool Armed(uint32_t weapon) { return weapon != 0 && weapon != kUnarmed && weapon != 0x5595784Fu; }

inline abi::Vec3 At(double x, double y, double z) { return abi::Vec3{static_cast<float>(x), static_cast<float>(y), static_cast<float>(z), 0.0f}; }
inline double Apart(const abi::Vec3& a, double x, double y, double z) { return std::sqrt((a.x - x) * (a.x - x) + (a.y - y) * (a.y - y) + (a.z - z) * (a.z - z)); }

/// One blow. The fight task makes the copy give exactly the blow that its player gave, and ends as soon as it has begun.
/// The direct way puts the copy in the blow at once, also with nobody in front.
class Blow {
public:
    static constexpr uint64_t kGiveUpMs = 900, kLongestMs = 2500, kAskAgainMs = 150;
    static constexpr int kMostAsks = 5, kAsksWithTarget = 2;

    /// How one went: whether it began, and when it was seen. If it did not, what the copy was doing instead.
    struct Outcome { uint32_t action = 0, told = 0, set = 0; bool begun = false, seen = false; uint32_t afterMs = 0; int asks = 0; uint32_t doing = 0; };

    void Start(uint32_t action, uint64_t now, bool direct = false) {
        End();
        action_ = action; since_ = now; orderMs_ = 0; begun_ = seen_ = false; direct_ = direct; target_ = NativeHandle{};
        asks_ = 0; doing_ = 0; begunMs_ = 0;
        set_ = lent_ = 0;
    }
    /// The animations of the real one, for a game that does not find them by itself.
    void Lend(uint32_t set) { if (set != 0) set_ = set; }
    uint32_t Which() const { return action_; }
    bool TakeOutcome(Outcome& out) { if (last_.action == 0) return false; out = last_; last_ = Outcome{}; return true; }
    void Stop() { End(); }
    /// Without this a copy that was told to fight would go on by itself.
    void Cancel(uintptr_t base, NativeHandle copy) {
        if (action_ != 0 && orderMs_ != 0 && !begun_) abi::ClearPedTasks(base, copy, false);
        End();
    }
    bool On() const { return action_ != 0; }
    bool Begun() const { return begun_; }
    uint64_t BegunFor(uint64_t now) const { return begun_ ? now - begunMs_ : 0; }

    void Step(uintptr_t base, NativeHandle copy, NativeHandle target, uint64_t now) {
        if (action_ == 0) return;
        // The news of the end of the blow has no target any more.
        if (target.IsValid()) target_ = target;
        bool giving = game::IsPedPerformingMelee(base, copy, 0, action_);
        if (!seen_) {
            const game::Melee m = game::LendMelee(base, copy, action_, set_, lent_);
            giving = giving || m.action == action_;
            if (m.action != 0) doing_ = m.action;
            if (m.set != 0 && m.set == set_) lent_ = set_;
            if (m.action == action_ && m.plays) { seen_ = true; seenMs_ = now - since_; }
        }
        if (begun_ ? !giving || now - since_ > kLongestMs : now - since_ > kGiveUpMs) {
            if (!begun_) abi::ClearPedTasks(base, copy, false);
            End();
            return;
        }
        if (begun_) return;
        if (direct_) {
            if (giving) { begun_ = true; begunMs_ = now; }
            else if (asks_ < kMostAsks && (orderMs_ == 0 || now - orderMs_ >= kAskAgainMs)) {
                // Something that it was doing did not let it begin. And there are people that the game does not let anybody hit.
                if (asks_ > 0) abi::ClearPedTasksImmediately(base, copy);
                orderMs_ = now;
                Put(base, copy, asks_ < kAsksWithTarget ? target_ : NativeHandle{}, action_);
                ++asks_;
            }
            return;
        }
        if (giving) {
            begun_ = true;
            begunMs_ = now;
            abi::ClearPedTasks(base, copy, false);  // the blow goes on by itself, and no second one follows
            return;
        }
        if (!target_.IsValid() || !abi::DoesEntityExist(base, target_)) { Cancel(base, copy); return; }
        game::SetPedMeleeAction(base, copy, action_);
        if (orderMs_ == 0) { orderMs_ = now; game::TaskCombatPed(base, copy, target_, 0, 0, 0, 0); }
    }

private:
    void End() {
        if (action_ != 0 && orderMs_ != 0) last_ = Outcome{action_, set_, lent_, begun_, seen_, static_cast<uint32_t>(seenMs_), asks_, doing_};
        action_ = 0;
        seenMs_ = 0;
    }
    /// The game copies it field by field before it comes back.
    static void Put(uintptr_t base, NativeHandle copy, NativeHandle target, uint32_t action) {
        struct alignas(16) Order {
            NativeHandle ped, target;
            uint8_t a = 0, now = 1, b = 0, c = 0;  // without "now" it would first walk up to somebody
            uint32_t action = 0;
            uint8_t rest[0x38]{};
        } order;
        static_assert(offsetof(Order, now) == 0x21 && offsetof(Order, action) == 0x24 && sizeof(Order) == 0x60);
        order.ped = copy;
        if (target.IsValid() && abi::DoesEntityExist(base, target)) order.target = target;
        order.action = action;
        game::TaskPutPedIntoMelee(base, &order);
    }

    uint32_t action_ = 0, set_ = 0, lent_ = 0;
    uint32_t doing_ = 0;
    int asks_ = 0;
    uint64_t since_ = 0, orderMs_ = 0, seenMs_ = 0, begunMs_ = 0;
    bool begun_ = false, direct_ = false, seen_ = false;
    Outcome last_;
    NativeHandle target_{};
};

/// Shoots or aims from the seat towards a point.
class SeatGun {
public:
    void Step(uintptr_t base, NativeHandle ped, bool on, double x, double y, double z, uint64_t now) {
        if (!on) { Stop(base, ped); return; }
        const double moved = std::sqrt((x - x_) * (x - x_) + (y - y_) * (y - y_) + (z - z_) * (z - z_));
        if (on_ && now - ms_ < 4000 && (moved < 3.0 || now - ms_ < 150)) return;
        game::TaskDriveBy(base, ped, NativeHandle{}, NativeHandle{}, At(x, y, z), 300.0f, 0, false, 0);
        on_ = true;
        ms_ = now;
        x_ = x; y_ = y; z_ = z;
    }
    void Stop(uintptr_t base, NativeHandle ped) { if (on_) abi::ClearPedTasks(base, ped, false); on_ = false; }
    void Forget() { on_ = false; }

private:
    bool on_ = false;
    uint64_t ms_ = 0;
    double x_ = 0, y_ = 0, z_ = 0;
};

/// Ways of making a copy that stands jump on the spot. A player's own jump is one that nobody can order, and which order looks
/// like it is only seen in the game: each way is tried once, and from then on the one that is nearest to its player is used.
class JumpWays {
public:
    enum Way { Own, Still, Stride, Count };  // the order that the game gives itself; a stride told to stand; only the stride
    static constexpr int kChances = 2;

    Way Next(unsigned tried) const {
        for (int w = 0; w < Count; ++w) if ((tried & 1u << w) == 0 && all_[w].took == 0 && all_[w].failed < kChances) return static_cast<Way>(w);
        int best = -1;
        for (int w = 0; w < Count; ++w)
            if ((tried & 1u << w) == 0 && all_[w].took > 0 && (best < 0 || all_[w].off / all_[w].took < all_[best].off / all_[best].took)) best = w;
        return best < 0 ? Stride : static_cast<Way>(best);
    }
    void Failed(Way w) { ++all_[w].failed; }
    /// @param off how far the copy was from what its player did, aside and in height
    void Took(Way w, double off) { ++all_[w].took; all_[w].off += off; }
    static const char* Name(Way w) { return w == Own ? "own" : w == Still ? "still" : "stride"; }

private:
    struct Seen { int took = 0, failed = 0; double off = 0; };
    Seen all_[Count];
};

class BodyActor {
public:
    static constexpr uint64_t kSilenceMs = 5000, kStaggerMs = 1500;
    /// How long the game may take to begin a jump (with players it was 60 ms), what a body needs to be walking before one from rest,
    /// how long it is on the ground when it is over, and how long somebody who stays there is left to land.
    static constexpr uint64_t kNoJumpMs = 120, kWarmMs = 120, kLandedMs = 80, kRestMs = 700, kJumpMostMs = 4000, kJumpAskMs = 700;
    static constexpr int kJumpTries = 4;
    static constexpr double kRunsFrom = 2.5;  // m/s. A copy that went at 1.9 was told to jump and did nothing.
    static constexpr double kStays = 0.8;     // m/s. Slower than this somebody stays where they are.
    /// How much later than it is known the copy is told to jump: when its player stands, and at the most when they run and are
    /// not seen to go up. And for how long the jump is left alone to begin.
    static constexpr uint64_t kKneesMs = 180, kLastStepMs = 450, kFreeMs = 80;
    static constexpr double kRoseMeters = 0.02;
    static constexpr uint64_t kRiseAgainMs = 40, kRiseMs = 300, kRiseMostMs = 2000, kBlowMostMs = 900;

    /// What happened with the jumps and the blows of this copy, for the log.
    std::vector<std::string> TakeNotes() { return std::exchange(notes_, {}); }

    void Tell(const PlayerAct& a, uint64_t now) {
        const bool first = !known_ || now - news_.At() > 10000;
        if (!news_.Accept(a.seq, now)) return;
        if (const int fresh = countJumps_.Take(a.jumps, first); fresh > 0) {
            jumps_ += fresh;
            jumpMs_ = now;
            jumpFrom_ = a.move == Move::Jump;
            jumpLow_ = 1e9;
            roseMs_ = 0;
        }
        climbs_ += countClimbs_.Take(a.climbs, first);
        reloads_ += countReloads_.Take(a.reloads, first);
        strikes_ += countStrikes_.Take(a.strikes, first);
        act_ = a;
        known_ = true;
    }
    /// What the jumps of all the copies teach.
    void Learn(JumpWays* ways) { ways_ = ways; }
    const PlayerAct& Act() const { return act_; }
    bool Heard(uint64_t now) const { return known_ && now - news_.At() <= kSilenceMs; }
    Move Doing() const { return doing_; }

    /// @param target who receives the blow, if this game has it.
    /// @param direct a blow does not need anybody in front.
    Hold Step(uintptr_t base, uint64_t now, const PeerView& p, NativeHandle target, const abi::Vec3& me, bool direct = false) {
        if (p.ped != body_) Forget(p.ped);
        if (!p.ped.IsValid()) return Hold::None;
        Stiff(base, false);
        if (!p.alive || !known_ || now - news_.At() > kSilenceMs) {
            if (p.alive) LetGo(base, now, p);
            else { Finish(base, now, p); blow_.Cancel(base, p.ped); }
            jumps_ = climbs_ = reloads_ = strikes_ = 0;
            return Hold::None;
        }
        const abi::Vec3 at = abi::GetEntityCoords(base, p.ped, true);
        if (p.seat >= 0) return Seated(base, now, p);
        // It is taken out of the vehicle in this same frame, and that would cancel any other order.
        if (abi::IsPedInAnyVehicle(base, p.ped)) return Hold::None;
        gun_.Forget();
        StopHorn(base);
        Look(base, p, at, me);
        if (strikes_ > 0) {
            strikes_ = 0;
            if ((target.IsValid() || direct) && act_.strike != 0 && doing_ == Move::Normal) {
                blow_.Start(act_.strike, now, direct);
                abi::SetEntityHeading(base, p.ped, static_cast<float>(act_.heading));
                // Whoever has a gun in the hand does not give the blows of the fists.
                held_ = abi::GetCurrentPedWeapon(base, p.ped);
                if (!Armed(p.weapon) && Armed(held_)) { abi::SetCurrentPedWeapon(base, p.ped, kUnarmed, true); game::HidePedWeapons(base, p.ped, true); }
            }
        }
        if (blow_.On()) {
            if (act_.strike == blow_.Which()) blow_.Lend(act_.strikeSet);
            blow_.Step(base, p.ped, target, now);
            // Its player hit and went on: the end of the movement must not keep the copy there.
            if (p.Speed() > 1.5 && blow_.BegunFor(now) > kBlowMostMs) blow_.Stop();
            NoteBlow();
            return blow_.On() ? Hold::Body : Hold::None;
        }
        NoteBlow();
        if (Staggers(base, now, p, at)) return Hold::Body;
        Choose(base, now, p, at);
        // Behind cover it also reloads, and goes back to it. In the other movements a reload is not seen, nor kept for later.
        if (doing_ == Move::Cover && Reload(base, now, p)) { step_ = 0; return Hold::Tasks; }
        if (doing_ != Move::Normal) {
            reloads_ = 0;
            Run(base, now, p, at);
            if (doing_ == Move::Cover && (p.aiming || p.shooting)) { step_ = 0; return Hold::None; }
            if (doing_ != Move::Normal) return doing_ == Move::Cover ? Hold::Tasks : Hold::Body;
        }
        if (Scenario(base, p)) return Hold::Body;
        Crouch(base, p);
        return Reload(base, now, p) ? Hold::Tasks : Hold::None;
    }

    /// The same, for a copy that is seen with the real posture of its player. A jump, a punch or a fall are in it, so they are not
    /// ordered. What needs something besides the body goes on being ordered: a parachute, a magazine, what somebody has in the hands.
    /// @param loose its player is in the air, on the ground, in the water or climbing
    Hold StepPosed(uintptr_t base, uint64_t now, const PeerView& p, bool loose) {
        if (p.ped != body_) Forget(p.ped);
        Stiff(base, true);
        const bool flies = act_.move == Move::FreeFall || act_.move == Move::Parachute;
        if (doing_ != Move::Normal && !flies) Finish(base, now, p);
        if (blow_.On()) blow_.Cancel(base, p.ped);
        jumps_ = climbs_ = strikes_ = 0;
        staggerMs_ = 0;
        looks_ = false;
        if (flies) {
            const abi::Vec3 at = abi::GetEntityCoords(base, p.ped, true);
            Choose(base, now, p, at);
            if (doing_ != Move::Normal) { Run(base, now, p, at); return Hold::Body; }
        }
        if (loose) return Hold::Posed;
        if (Scenario(base, p)) return Hold::Body;
        Crouch(base, p);
        return Reload(base, now, p) ? Hold::Tasks : (act_.flags & kActStrike) != 0 ? Hold::Posed : Hold::None;
    }

    /// Nobody will say anything else: the copy goes back to its usual life.
    void LetGo(uintptr_t base, uint64_t now, const PeerView& p) {
        if (!p.ped.IsValid() || p.ped != body_) return;
        Stiff(base, false);
        const bool low = crouched_, busy = scenario_ != 0;
        blow_.Cancel(base, p.ped);
        gun_.Stop(base, p.ped);
        StopHorn(base);
        Finish(base, now, p);
        if (low) game::TaskCrouch(base, p.ped, 0, false);
        if (busy) abi::ClearPedTasks(base, p.ped, false);
        crouched_ = false;
        scenario_ = 0;
        reloadMs_ = 0;
    }

private:
    /// A body that its game knocks down obeys its physics and not its posture.
    void Stiff(uintptr_t base, bool on) {
        if (stiff_ == on) return;
        stiff_ = on;
        abi::SetPedCanRagdoll(base, body_, !on);
    }

    void NoteBlow() {
        Blow::Outcome o;
        if (!blow_.TakeOutcome(o)) return;
        char t[176];
        std::snprintf(t, sizeof(t), "blow %08X set=%08X lent=%08X begun=%d seen=%d after=%ums asks=%d doing=%08X held=%08X", o.action, o.told, o.set, o.begun ? 1 : 0, o.seen ? 1 : 0, o.afterMs,
            o.asks, o.doing, held_);
        Note(t);
    }
    void NoteJump(uint64_t now, const PeerView& p, bool took) {
        if (onSpot_ && took && ways_ != nullptr) ways_->Took(way_, asideMost_ + std::fabs((peak_ - fromZ_) - (playerPeak_ - playerFrom_)));
        char t[288];
        std::snprintf(t, sizeof(t), "jump from %s way=%s took=%d tries=%d after=%llums lasted=%llums rise=%.2fm, its player %.2fm at %.1f m/s, the copy went at %.1f, at most %.2fm aside and %.2fm at the end, air=%d task=%d", stands_ ? "rest" : "a run", stands_ ? JumpWays::Name(way_) : "run", took ? 1 : 0, tries_ + 1,
            static_cast<unsigned long long>(took ? tookMs_ : 0), static_cast<unsigned long long>(now - since_), peak_ - fromZ_, playerPeak_ - playerFrom_, p.Speed(), ownSpeed_, asideMost_, aside_, airMs_ != 0 ? 1 : 0, sawTask_ ? 1 : 0);
        Note(t);
    }
    void Note(const char* text) { if (notes_.size() < 20) notes_.push_back(text); }

    /// Somebody of this game hit the copy, and its body takes the blow. An order to walk in the middle would cut it.
    bool Staggers(uintptr_t base, uint64_t now, const PeerView& p, const abi::Vec3& at) {
        const bool hit = doing_ == Move::Normal && act_.move == Move::Normal && std::hypot(p.x - at.x, p.y - at.y) < 2.5 && game::MeleeNow(base, p.ped).taken;
        if (!hit) { staggerMs_ = 0; return false; }
        if (staggerMs_ == 0) staggerMs_ = now;
        return now - staggerMs_ < kStaggerMs;
    }

    static bool Lasts(Move m) { return m == Move::Ladder || m == Move::Fall || m == Move::Ragdoll || m == Move::Dive || m == Move::FreeFall || m == Move::Parachute || m == Move::Cover; }

    void Forget(NativeHandle body) {
        body_ = body;
        doing_ = Move::Normal;
        crouched_ = false;
        scenario_ = 0;
        reloadMs_ = 0;
        blow_.Stop();
        gun_.Forget();
        horn_ = NativeHandle{};
        looks_ = false;
        stiff_ = false;
    }

    /// A player bends the knees, or takes a last step, before leaving the ground. A copy that is told to jump goes up almost at
    /// once: told as soon as it is known, it would be down again before its player is up, and before the kerb or the gap.
    bool TooSoonToJump(uint64_t now, const PeerView& p, const abi::Vec3& at) {
        const double speed = p.Speed();
        jumpLow_ = (std::min)(jumpLow_, p.z);
        if (roseMs_ == 0 && p.z > jumpLow_ + kRoseMeters) { roseMs_ = now; jumpX_ = p.x; jumpY_ = p.y; }
        if (!jumpFrom_ || doing_ != Move::Normal) return false;
        if (speed < kStays) return now - jumpMs_ < kKneesMs;
        if (roseMs_ == 0) return now - jumpMs_ < kLastStepMs;
        // The copy comes a bit behind: it runs on to where its player left the ground.
        const double left = ((jumpX_ - at.x) * p.vx + (jumpY_ - at.y) * p.vy) / speed;
        return now - roseMs_ <= 400 && left > 0.4 && left < 4.0;
    }

    void Choose(uintptr_t base, uint64_t now, const PeerView& p, const abi::Vec3& at) {
        const Move want = act_.move;
        if (climbs_ > 0) {
            climbs_ = 0;
            if (want == Move::Climb || want == Move::Ladder) { Finish(base, now, p); Begin(want, now); return; }
        }
        if (jumps_ > 0 && !TooSoonToJump(now, p, at)) {
            jumps_ = 0;
            if (doing_ == Move::Normal || doing_ == Move::Cover) { Finish(base, now, p); Begin(Move::Jump, now); return; }
        }
        if (Lasts(want) && doing_ != want) {
            // A jump that ends in a fall is still the same movement of the body.
            if (want == Move::Fall && (doing_ == Move::Jump || doing_ == Move::Climb)) return;
            Finish(base, now, p);
            Begin(want, now);
        } else if (doing_ == Move::Ragdoll && want == Move::Normal) {
            if (step_ < 2) step_ = 2;  // it gets up, and that takes a while
        } else if (Lasts(doing_) && doing_ != want) {
            Finish(base, now, p);
        } else if (doing_ == Move::Ragdoll && step_ >= 2) {
            step_ = 0;  // down again before it was up
        }
    }

    void Begin(Move m, uint64_t now) { doing_ = m; since_ = now; step_ = 0; stepMs_ = now; left_ = false; tries_ = 0; landMs_ = tookMs_ = airMs_ = leapMs_ = 0; aside_ = asideMost_ = 0; tried_ = 0; sawTask_ = onSpot_ = false; }

    /// @returns true when it is over
    bool Leap(uintptr_t base, uint64_t now, const PeerView& p, const abi::Vec3& at) {
        playerPeak_ = (std::max)(playerPeak_, p.z);
        if (step_ == 0) {
            const abi::Vec3 v = abi::GetEntityVelocity(base, p.ped);
            ownSpeed_ = std::hypot(v.x, v.y);
            if (tries_ == 0) { fromZ_ = peak_ = at.z; playerFrom_ = (std::min)(jumpLow_, p.z); playerPeak_ = p.z; }
            // From rest the jump task does nothing: it needs a body that is already walking and a point in front. How the copy
            // goes decides, not how its player goes.
            stands_ = tries_ > 0 || ownSpeed_ < kRunsFrom;
            onSpot_ = stands_ && p.Speed() < kStays && ways_ != nullptr;
            way_ = onSpot_ ? ways_->Next(tried_) : JumpWays::Stride;
            if (stands_ && way_ == JumpWays::Own) { game::TaskJumpOwn(base, p.ped); step_ = 2; }
            else if (stands_) { game::ForcePedMotionState(base, p.ped, kWalking, 0, false); step_ = 1; }
            else { game::TaskJump(base, p.ped); step_ = 2; }
            stepMs_ = now;
            return false;
        }
        if (step_ == 1) {
            // The first time it is told at once. If that was too early for the game, the next one gives it time to walk.
            if ((tried_ & 1u << JumpWays::Stride) != 0 && now - stepMs_ < kWarmMs) return false;
            const double speed = p.Speed(), ahead = (std::max)(0.05, speed < 1.2 ? 0.0 : speed * 0.5);
            const double wx = speed < 1.2 ? -std::sin(p.heading) : p.vx / speed, wy = speed < 1.2 ? std::cos(p.heading) : p.vy / speed;
            game::TaskJumpTo(base, p.ped, At(at.x + wx * ahead, at.y + wy * ahead, at.z), NativeHandle{});
            if (way_ == JumpWays::Still) game::SetPedDesiredMoveBlendRatio(base, p.ped, 0.0f);
            step_ = 2;
            stepMs_ = now;
            return false;
        }
        // The task that jumps, and not the one around it that decides whether to jump or to climb: that one runs without any jump.
        const bool task = stands_ && game::GetIsTaskActive(base, p.ped, kJumpTask);
        sawTask_ = sawTask_ || task;
        const bool own = stands_ && way_ == JumpWays::Own;
        const bool air = game::IsEntityInAir(base, p.ped), leaps = air || task || (!own && game::IsPedJumping(base, p.ped));
        peak_ = (std::max)(peak_, static_cast<double>(at.z));
        if (step_ == 2) {
            if (leaps) { step_ = 3; tookMs_ = now - since_; leapMs_ = now; }
            else if (now - stepMs_ > kNoJumpMs) {
                tried_ |= 1u << way_;
                if (onSpot_) ways_->Failed(way_);
                if (++tries_ < kJumpTries && (act_.move == Move::Jump || now - since_ < kJumpAskMs)) { step_ = 0; return false; }
                --tries_;
                NoteJump(now, p, false);
                return true;
            } else return false;
        }
        const double ex = p.x - at.x, ey = p.y - at.y;
        aside_ = std::hypot(ex, ey);
        asideMost_ = (std::max)(asideMost_, aside_);
        if (air && airMs_ == 0) airMs_ = now;
        // Putting a body somewhere ends its jump, so while it lasts it is only pushed. The game does not always say that a body
        // that jumps is in the air: whoever waits for that leaves the copy to jump as high and as far as it likes.
        if (leaps && (!own || aside_ > 0.6)) {
            const abi::Vec3 v = abi::GetEntityVelocity(base, p.ped);
            // The jump of a copy that is told to is higher and longer than the one of its player, so the height is taken from
            // there. From where each one left the ground: the two are not at the same height while they stand.
            float up = v.z;
            const bool above = act_.move == Move::Jump || act_.move == Move::Fall;
            if (now - news_.At() < 600 && now - leapMs_ >= kFreeMs) {
                const double left = (p.z - playerFrom_) - (at.z - fromZ_);
                up = static_cast<float>((std::max)(-8.0, (std::min)(5.0, p.vz + (std::max)(-3.5, (std::min)(3.5, left * 10.0)))));
                if (!above) up = (std::min)(v.z, up);
            }
            // The body walks, to be able to jump. Without this it would go forward.
            const bool pushed = (stands_ && !own) || aside_ > 0.6;
            const double k = (std::min)(10.0, (p.Speed() < kStays ? 2.0 : 3.0) / (std::max)(0.01, aside_));
            if (pushed || up != v.z) abi::SetEntityVelocity(base, p.ped, pushed ? static_cast<float>(p.vx + ex * k) : v.x, pushed ? static_cast<float>(p.vy + ey * k) : v.y, up);
        }
        // The game goes on saying that it jumps while it gets its balance back. Whoever stays there is left to do so, and whoever
        // runs on is not.
        if (air) landMs_ = 0;
        else if (landMs_ == 0 && (airMs_ != 0 || !leaps)) landMs_ = now;
        const bool rests = leaps && p.Speed() < kStays && landMs_ != 0 && now - landMs_ < kRestMs;
        const bool over = (landMs_ != 0 && now - landMs_ >= kLandedMs && !rests) || now - since_ > kJumpMostMs;
        if (over) NoteJump(now, p, true);
        return over;
    }

    void Place(uintptr_t base, const PeerView& p, double x, double y, double z, double heading) {
        abi::SetEntityVelocity(base, p.ped, 0.0f, 0.0f, 0.0f);
        abi::SetEntityCoordsNoOffset(base, p.ped, static_cast<float>(x), static_cast<float>(y), static_cast<float>(z));
        abi::SetEntityHeading(base, p.ped, static_cast<float>(heading));
    }

    /// Goes with its player by speed. Only a big difference is corrected by placing it.
    void Follow(uintptr_t base, const PeerView& p, const abi::Vec3& at, double pull, double placeMeters, bool vertical) {
        const double ex = p.x - at.x, ey = p.y - at.y, ez = p.z - at.z;
        if (std::sqrt(ex * ex + ey * ey + ez * ez) > placeMeters) {
            abi::SetEntityCoordsNoOffset(base, p.ped, static_cast<float>(p.x), static_cast<float>(p.y), static_cast<float>(p.z));
            abi::SetEntityVelocity(base, p.ped, static_cast<float>(p.vx), static_cast<float>(p.vy), static_cast<float>(p.vz));
            return;
        }
        const auto limit = [](double v) { return static_cast<float>((std::max)(-60.0, (std::min)(60.0, v))); };
        const float vz = vertical ? limit(p.vz + ez * pull) : abi::GetEntityVelocity(base, p.ped).z;
        abi::SetEntityVelocity(base, p.ped, limit(p.vx + ex * pull), limit(p.vy + ey * pull), vz);
    }

    void Run(uintptr_t base, uint64_t now, const PeerView& p, const abi::Vec3& at) {
        const double aside = std::hypot(p.x - at.x, p.y - at.y), away = Apart(at, p.x, p.y, p.z);
        switch (doing_) {
            case Move::Jump: if (Leap(base, now, p, at)) Finish(base, now, p); return;
            case Move::Climb:
                if (step_ == 0) {
                    Place(base, p, act_.x, act_.y, act_.z, act_.heading);
                    game::TaskStandStill(base, p.ped, 100);
                    step_ = 1;
                    stepMs_ = now;
                } else if (step_ == 1) {
                    if (now - stepMs_ < 40) return;
                    game::TaskClimb(base, p.ped);
                    step_ = 2;
                    stepMs_ = now;
                } else {
                    const bool own = game::IsPedClimbing(base, p.ped) || game::IsPedVaulting(base, p.ped);
                    if ((now - stepMs_ > 250 && !own && act_.move != Move::Climb) || now - since_ > 4500) Finish(base, now, p);
                }
                return;
            case Move::Ladder:
                if (step_ == 0 || (away > 1.2 && now - stepMs_ > 700)) {
                    if (step_ == 0) Place(base, p, act_.x, act_.y, act_.z, act_.heading);
                    else Place(base, p, p.x, p.y, p.z, p.heading);
                    abi::ClearPedTasks(base, p.ped, false);
                    game::TaskClimbLadder(base, p.ped, 1.0f, false, false, 1.0f, false, At(p.x, p.y, p.z));
                    step_ = 1;
                    stepMs_ = now;
                }
                return;
            case Move::Fall:
                if (away > 3.0 || aside > 1.0) Follow(base, p, at, 1.0, 3.0, false);
                return;
            case Move::Ragdoll:
                if (step_ == 0) {
                    abi::SetPedCanRagdoll(base, p.ped, true);
                    game::TaskKnockedOut(base, p.ped, -1, true);
                    step_ = 1;
                }
                if (step_ == 2) {
                    // The order to be down for a while is the one that has a way up. Cutting it leaves the body standing at once.
                    game::TaskKnockedOut(base, p.ped, 3600000, false);
                    step_ = 3;
                    stepMs_ = now;
                } else if (step_ == 3 && now - stepMs_ >= kRiseAgainMs) {
                    game::TaskKnockedOutSetDuration(base, p.ped, 0);
                    step_ = 4;
                    stepMs_ = now;
                } else if (step_ == 4) {
                    const bool up = now - stepMs_ >= kRiseMs && !abi::IsPedRagdoll(base, p.ped);
                    if (up && now - stepMs_ < kRiseMostMs && away < 2.5) { doing_ = Move::Normal; crouched_ = false; return; }
                    if (now - stepMs_ >= kRiseMostMs || away >= 2.5) { doing_ = Move::Normal; crouched_ = false; abi::ClearPedTasks(base, p.ped, false); return; }
                }
                if (step_ >= 2) return;
                if (away > 0.4) Follow(base, p, at, 1.5, 2.5, away > 1.0);
                return;
            case Move::Dive: {
                const bool swims = std::sqrt(p.vx * p.vx + p.vy * p.vy + p.vz * p.vz) > 0.3;
                if (step_ == 0 || swims != left_ || now - stepMs_ > 1000) {
                    game::ForcePedMotionState(base, p.ped, swims ? kDiving : kDivingStill, 0, false);
                    step_ = 1;
                    left_ = swims;
                    stepMs_ = now;
                }
                Follow(base, p, at, 2.0, 4.0, true);
                abi::SetEntityHeading(base, p.ped, static_cast<float>(p.heading));
                return;
            }
            case Move::FreeFall:
                if (step_ == 0) { game::GiveParachute(base, p.ped, true, 0); game::TaskSkyDive(base, p.ped); step_ = 1; }
                Follow(base, p, at, 1.5, 15.0, true);
                return;
            case Move::Parachute:
                if (step_ == 0) { game::GiveParachute(base, p.ped, true, 0); game::TaskParachute(base, p.ped); step_ = 1; stepMs_ = now; }
                else if (step_ < 4 && now - stepMs_ > (step_ == 1 ? 500u : 1800u)) {
                    // Asked too early it stays closed, so it is asked again until it opens.
                    const int32_t chute = game::GetPedParachuteState(base, p.ped);
                    if (step_ > 1 && chute >= 1 && chute <= 3) step_ = 4;
                    else { game::ForcePedToOpenParachute(base, p.ped); ++step_; stepMs_ = now; }
                }
                Follow(base, p, at, 1.5, 15.0, true);
                return;
            case Move::Cover:
                if (p.aiming || p.shooting) return;
                if (step_ == 0 || (aside > 1.2 && now - stepMs_ > 700)) {
                    game::TaskIntoCover(base, p.ped, At(p.x, p.y, p.z), -1);
                    step_ = 1;
                    stepMs_ = now;
                }
                return;
            default: return;
        }
    }

    void Finish(uintptr_t base, uint64_t now, const PeerView& p) {
        const Move was = doing_;
        doing_ = Move::Normal;
        (void)now;
        if (was == Move::Normal || !p.ped.IsValid()) return;
        crouched_ = false;
        const abi::Vec3 at = abi::GetEntityCoords(base, p.ped, true);
        const bool off = std::fabs(p.z - at.z) > 0.8 || std::hypot(p.x - at.x, p.y - at.y) > 1.5;
        switch (was) {
            case Move::Jump:
                // Whoever was made to walk for the jump goes on walking until somebody stops it.
                if (stands_ && way_ != JumpWays::Own && (step_ < 3 || p.Speed() < kStays)) { abi::ClearPedTasks(base, p.ped, false); game::ForcePedMotionState(base, p.ped, kIdle, 0, false); }
                break;
            case Move::Climb:
            case Move::Ladder:
                abi::ClearPedTasks(base, p.ped, false);
                if (off && act_.move != Move::Fall && act_.move != Move::Ragdoll) Place(base, p, p.x, p.y, p.z, p.heading);  // it did not get up there
                break;
            case Move::Ragdoll:
                game::TaskKnockedOutSetDuration(base, p.ped, 0);
                abi::ClearPedTasks(base, p.ped, false);
                break;
            case Move::Dive: game::ForcePedMotionState(base, p.ped, kTreading, 0, false); break;
            case Move::FreeFall:
            case Move::Parachute:
                if (was == Move::FreeFall && act_.move == Move::Parachute) break;
                abi::ClearPedTasksImmediately(base, p.ped);
                game::TakeParachute(base, p.ped, true, true);
                break;
            case Move::Cover: abi::ClearPedTasks(base, p.ped, false); break;
            default: break;
        }
    }

    Hold Seated(uintptr_t base, uint64_t now, const PeerView& p) {
        doing_ = Move::Normal;
        crouched_ = false;
        blow_.Cancel(base, p.ped);
        jumps_ = climbs_ = reloads_ = strikes_ = 0;
        gun_.Step(base, p.ped, (act_.flags & kActDriveBy) != 0 && Armed(p.weapon), act_.aimX, act_.aimY, act_.aimZ, now);
        const bool horn = (act_.flags & kActHorn) != 0 && p.seat == 0 && p.vehicle.IsValid() && now - news_.At() < 1000;
        if (!horn) StopHorn(base);
        else if (!horn_.IsValid() || now - hornMs_ > 400) {
            game::PlayHorn(base, p.vehicle, 700);
            horn_ = p.vehicle;
            hornMs_ = now;
        }
        return Hold::None;
    }

    void StopHorn(uintptr_t base) {
        if (horn_.IsValid() && abi::DoesEntityExist(base, horn_)) game::StopHorn(base, horn_);
        horn_ = NativeHandle{};
    }

    /// Turns the head to where the player looks. The order lasts one frame.
    void Look(uintptr_t base, const PeerView& p, const abi::Vec3& at, const abi::Vec3& me) {
        const bool point = act_.aimX != 0 || act_.aimY != 0 || act_.aimZ != 0;
        if (!point || p.aiming || p.shooting || act_.move != Move::Normal || Apart(at, me.x, me.y, me.z) > 40.0) { looks_ = false; return; }
        const double k = looks_ ? 0.15 : 1.0;
        lookX_ += (act_.aimX - lookX_) * k; lookY_ += (act_.aimY - lookY_) * k; lookZ_ += (act_.aimZ - lookZ_) * k;
        looks_ = true;
        // Nobody looks behind without turning the body.
        const double ahead = -std::sin(p.heading) * (lookX_ - at.x) + std::cos(p.heading) * (lookY_ - at.y);
        if (ahead > 0) game::SetIkTarget(base, p.ped, kHead, NativeHandle{}, -1, At(lookX_, lookY_, lookZ_), 0, -1, -1);
    }

    bool Scenario(uintptr_t base, const PeerView& p) {
        const uint32_t want = p.Speed() < 0.4 ? act_.scenario : 0u;
        if (want == scenario_) return want != 0;
        if (want != 0) abi::TaskStartScenarioInPlace(base, p.ped, want);
        else abi::ClearPedTasks(base, p.ped, false);
        scenario_ = want;
        return want != 0;
    }

    void Crouch(uintptr_t base, const PeerView& p) {
        const bool want = (act_.flags & kActCrouch) != 0;
        if (want == crouched_) return;
        crouched_ = want;
        game::TaskCrouch(base, p.ped, want ? 1 : 0, false);
        game::SetPedCrouch(base, p.ped, want ? 1 : 0, false);
    }

    /// A magazine that is not empty would not be changed, so the one of the copy is emptied first.
    bool Reload(uintptr_t base, uint64_t now, const PeerView& p) {
        if (reloads_ > 0) {
            reloads_ = 0;
            if (Armed(p.weapon) && p.Speed() < 0.4 && !p.shooting) {
                alignas(16) uint8_t which[32]{};
                if (game::GetPedWeaponGuid(base, p.ped, which, 0, false)) game::SetAmmoInClip(base, p.ped, which, 0);
                game::TaskReloadWeapon(base, p.ped);
                reloadMs_ = now;
            }
        }
        if (reloadMs_ == 0) return false;
        const uint64_t since = now - reloadMs_;
        if (since < 300 || (since < 2500 && game::IsPedReloading(base, p.ped) && p.Speed() < 0.4)) return true;
        reloadMs_ = 0;
        return false;
    }

    static constexpr int32_t kJumpTask = 437;
    static constexpr uint32_t kWalking = 0xD827C3DBu, kIdle = 0x9072A713u, kDiving = 0x916E828Cu, kDivingStill = 0x4848CDEDu, kTreading = 0xD1BF11C7u;
    static constexpr int32_t kHead = 1;

    PlayerAct act_;
    Freshness news_;
    Counter countJumps_, countClimbs_, countReloads_, countStrikes_;
    int jumps_ = 0, climbs_ = 0, reloads_ = 0, strikes_ = 0;
    uint64_t jumpMs_ = 0, roseMs_ = 0;  // when its jump was known, and when it was seen to leave the ground
    double jumpX_ = 0, jumpY_ = 0, jumpLow_ = 1e9;
    bool jumpFrom_ = false;
    JumpWays* ways_ = nullptr;
    JumpWays::Way way_ = JumpWays::Stride;
    unsigned tried_ = 0;             // ways that did nothing in this jump
    bool onSpot_ = false, sawTask_ = false, stiff_ = false;
    bool known_ = false, crouched_ = false, stands_ = false, left_ = false, looks_ = false;
    NativeHandle body_{}, horn_{};
    Move doing_ = Move::Normal;
    int step_ = 0, tries_ = 0;
    uint64_t since_ = 0, stepMs_ = 0, reloadMs_ = 0, hornMs_ = 0, landMs_ = 0, tookMs_ = 0, staggerMs_ = 0, airMs_ = 0, leapMs_ = 0;
    double fromZ_ = 0, peak_ = 0, playerFrom_ = 0, playerPeak_ = 0, ownSpeed_ = 0;
    double aside_ = 0, asideMost_ = 0;  // how far beside its player the copy was in the jump
    uint32_t held_ = 0;  // what the copy had in its hand when it was told to hit
    std::vector<std::string> notes_;
    uint32_t scenario_ = 0;
    double lookX_ = 0, lookY_ = 0, lookZ_ = 0;
    Blow blow_;
    SeatGun gun_;
};

}  // namespace scarlett::live
