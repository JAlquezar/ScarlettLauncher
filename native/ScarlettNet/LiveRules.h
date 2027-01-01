// SPDX-License-Identifier: Apache-2.0
// Rules of the full synchronization that need neither Windows nor the game: when a movement begins and ends, when to tell it
// and which news are old. selfcheck_live.cpp runs them.
#pragma once

#include "LiveWire.h"

#include <cmath>
#include <map>

namespace scarlett::live {

/// Numbers that wrap around: true when `a` comes after `b`.
inline bool Newer(uint32_t a, uint32_t b) { return static_cast<int32_t>(a - b) > 0; }

/// Where to start counting. It grows with the clock faster than anybody sends, so whoever starts again is not taken for old.
inline uint32_t FirstSeq(uint64_t now) { return static_cast<uint32_t>(now / 10) | 1u; }

/// What the game says of the local player in one frame.
struct RawAct {
    bool seated = false, dead = false;
    bool jumping = false, climbing = false, ladder = false, falling = false, ragdoll = false, inAir = false;
    bool swimming = false, underWater = false, freeFall = false, parachute = false, cover = false;
    bool crouch = false, reloading = false, driveBy = false, horn = false, firing = false;
    double x = 0, y = 0, z = 0, heading = 0, vz = 0;
    uint32_t strike = 0, strikeSet = 0, scenario = 0, targetNet = 0;
    std::string targetPlayer;
    bool looks = false;
    double aimX = 0, aimY = 0, aimZ = 0;
    bool burning = false, bloody = false, torch = false, indoors = false;
    uint8_t wet = 0;
    uint32_t ride = 0;
    double rideX = 0, rideY = 0, rideZ = 0, rideTurn = 0;
    Board board = Board::None;
    uint32_t boardCar = 0;
    uint8_t boardSeat = 0;
};

/// What the body is doing. The other flags say how it is, and may last for minutes.
constexpr uint16_t kActDoing = kActCrouch | kActReload | kActDriveBy | kActStrike | kActHorn | kActFiring;

/// Turns what the game says in each frame into what the others need to know, and decides when to tell it.
class ActTracker {
public:
    static constexpr uint64_t kJumpHoldMs = 300, kJumpMostMs = 2500, kJumpAgainMs = 700, kCalmMs = 1000, kAirMs = 350;

    /// Everything is told again: a new session, or somebody new.
    void Repeat() { repeats_ = 0; sentMs_ = 0; }
    const PlayerAct& Now() const { return act_; }

    void Update(const RawAct& r, uint64_t now) {
        const double step = std::sqrt((r.x - x_) * (r.x - x_) + (r.y - y_) * (r.y - y_) + (r.z - z_) * (r.z - z_));
        // After leaving a car, a fall or a teleport the game also says that the player is in the air.
        if (r.seated || r.ragdoll || !seen_ || step > 5.0) calmUntil_ = now + kCalmMs;
        seen_ = true;
        x_ = r.x; y_ = r.y; z_ = r.z;
        if (!r.inAir) airSince_ = 0;
        else if (airSince_ == 0) airSince_ = now;

        const bool leap = !r.seated && !r.swimming && !r.climbing && !r.ladder && now >= calmUntil_ &&
            (r.jumping || (r.inAir && r.vz > 2.5));
        if (leap && !leaping_ && now >= nextJump_) {
            ++act_.jumps;
            jumpUntil_ = now + kJumpHoldMs;
            nextJump_ = now + kJumpAgainMs;
            Anchor(r);
        }
        leaping_ = leap;
        const Move move = Decide(r, now);
        if (move != act_.move) {
            if (move == Move::Climb || move == Move::Ladder) ++act_.climbs;
            if (move != Move::Jump) Anchor(r);
            act_.move = move;
            changed_ = true;
        } else if (move != Move::Normal && move != Move::Jump && move != Move::Climb) {
            // These go on for long, and the place goes with them: the server refuses a movement that began far away.
            const double away = std::sqrt((r.x - act_.x) * (r.x - act_.x) + (r.y - act_.y) * (r.y - act_.y) + (r.z - act_.z) * (r.z - act_.z));
            if (move != Move::Ladder || away > 15.0) { act_.x = r.x; act_.y = r.y; act_.z = r.z; act_.heading = r.heading; }
        }
        if (r.reloading && !reloading_) { ++act_.reloads; changed_ = true; }
        reloading_ = r.reloading;
        if (r.strike != 0 && r.strike != strike_) {
            ++act_.strikes;
            act_.strike = r.strike;
            act_.strikeSet = r.strikeSet;
            Anchor(r);
            changed_ = true;
        } else if (r.strike != 0 && r.strikeSet != 0 && r.strikeSet != act_.strikeSet) {
            // The game chooses the animations a moment after the blow began, and nobody waits for that to tell it.
            act_.strikeSet = r.strikeSet;
            changed_ = true;
        }
        strike_ = r.strike;

        uint16_t flags = 0;
        if (r.crouch && move == Move::Normal) flags |= kActCrouch;
        if (r.reloading) flags |= kActReload;
        if (r.driveBy && r.seated) flags |= kActDriveBy;
        if (r.strike != 0) flags |= kActStrike;
        if (r.horn && r.seated) flags |= kActHorn;
        if (r.firing) flags |= kActFiring;
        if (r.burning) flags |= kActBurning;
        if (r.bloody) flags |= kActBloody;
        if (r.torch) flags |= kActTorch;
        if (r.indoors) flags |= kActIndoors;
        // A target only matters during a blow.
        const std::string target = r.strike != 0 ? r.targetPlayer : std::string();
        const uint32_t net = r.strike != 0 ? r.targetNet : 0u;
        const uint32_t scenario = r.seated || r.dead ? 0u : r.scenario;
        if (flags != act_.flags || target != act_.targetPlayer || net != act_.targetNet || scenario != act_.scenario || r.ride != act_.ride) changed_ = true;
        if (r.board != act_.board || r.boardCar != act_.boardCar || r.boardSeat != act_.boardSeat) changed_ = true;
        act_.board = r.board; act_.boardCar = r.boardCar; act_.boardSeat = r.boardSeat;
        act_.flags = flags;
        act_.targetPlayer = target;
        act_.targetNet = net;
        act_.scenario = scenario;
        act_.wet = r.wet;
        act_.ride = r.ride;
        act_.rideX = r.rideX; act_.rideY = r.rideY; act_.rideZ = r.rideZ; act_.rideTurn = r.rideTurn;
        slid_ = r.ride != 0 && (std::hypot(std::hypot(r.rideX - onX_, r.rideY - onY_), r.rideZ - onZ_) > 0.1 || std::fabs(std::remainder(r.rideTurn - onTurn_, 6.283185307179586)) > 0.15);
        if (r.looks) {
            const double d = std::sqrt((r.aimX - toldX_) * (r.aimX - toldX_) + (r.aimY - toldY_) * (r.aimY - toldY_) + (r.aimZ - toldZ_) * (r.aimZ - toldZ_));
            act_.aimX = r.aimX; act_.aimY = r.aimY; act_.aimZ = r.aimZ;
            turned_ = d > ((flags & kActDriveBy) != 0 ? 1.0 : 3.0);
        }
    }

    /// True when it has to be sent now. A change goes three times: it may be lost, and nobody confirms it.
    bool Due(uint64_t now) {
        if (changed_) { changed_ = false; repeats_ = 0; sentMs_ = 0; }
        static constexpr uint64_t kGaps[] = {0, 50, 100};
        const bool busy = act_.move != Move::Normal || (act_.flags & kActDoing) != 0 || act_.ride != 0 || act_.board != Board::None;
        const uint64_t gap = repeats_ < 3 ? kGaps[repeats_] : busy ? 300 : 1000;
        const uint64_t since = now - sentMs_;
        const bool look = turned_ && since >= ((act_.flags & kActDriveBy) != 0 ? 100u : 250u);
        if (sentMs_ != 0 && since < gap && !look && !(slid_ && since >= 100)) return false;
        if (repeats_ < 3) ++repeats_;
        sentMs_ = now;
        toldX_ = act_.aimX; toldY_ = act_.aimY; toldZ_ = act_.aimZ;
        turned_ = slid_ = false;
        onX_ = act_.rideX; onY_ = act_.rideY; onZ_ = act_.rideZ; onTurn_ = act_.rideTurn;
        act_.seq = act_.seq == 0 ? FirstSeq(now) : act_.seq + 1;
        if (act_.seq == 0) act_.seq = 1;
        return true;
    }

private:
    Move Decide(const RawAct& r, uint64_t now) const {
        if (r.seated || r.dead) return Move::Normal;
        if (r.ragdoll) return Move::Ragdoll;
        if (r.parachute) return Move::Parachute;
        if (r.freeFall) return Move::FreeFall;
        if (r.ladder) return Move::Ladder;
        if (r.climbing) return Move::Climb;
        if (r.underWater) return Move::Dive;
        if (r.swimming) return Move::Swim;
        // The body bends its knees for a third of a second before it leaves the ground, and that is part of the jump too.
        if (now < jumpUntil_ || (act_.move == Move::Jump && (r.jumping || r.inAir) && now < jumpUntil_ + kJumpMostMs)) return Move::Jump;
        if (now >= calmUntil_ && airSince_ != 0 && now - airSince_ >= kAirMs && (r.falling || r.vz < -3.0)) return Move::Fall;
        if (r.cover) return Move::Cover;
        return Move::Normal;
    }

    void Anchor(const RawAct& r) {
        act_.x = r.x; act_.y = r.y; act_.z = r.z; act_.heading = r.heading;
        changed_ = true;
    }

    PlayerAct act_;
    bool seen_ = false, leaping_ = false, reloading_ = false, changed_ = true, turned_ = false, slid_ = false;
    uint32_t strike_ = 0;
    int repeats_ = 0;
    uint64_t sentMs_ = 0, calmUntil_ = 0, jumpUntil_ = 0, nextJump_ = 0, airSince_ = 0;
    double x_ = 0, y_ = 0, z_ = 0, toldX_ = 0, toldY_ = 0, toldZ_ = 0;
    double onX_ = 0, onY_ = 0, onZ_ = 0, onTurn_ = 0;
};

/// The head comes down when somebody crouches. How high it is standing is measured in each character while it walks.
class CrouchWatch {
public:
    bool Update(double headAboveBody, bool steady, bool fast, uint64_t now) {
        if (fast && headAboveBody > 0.3) standing_ = standing_ == 0 ? headAboveBody : standing_ + (headAboveBody - standing_) * 0.05;
        const bool low = steady && standing_ > 0.3 && headAboveBody < standing_ * 0.68;
        if (low == down_) since_ = now;
        else if (now - since_ >= 350) { down_ = low; since_ = now; }
        return down_;
    }
    void Forget() { standing_ = 0; down_ = false; }
    double Standing() const { return standing_; }

private:
    double standing_ = 0;
    bool down_ = false;
    uint64_t since_ = 0;
};

/// A copy that stays on the ground while its player has been standing for a while. First its orders are taken away, and if that is not
/// enough it is made again.
class FallenWatch {
public:
    enum class Do : uint8_t { Nothing, Free, Again };
    static constexpr uint64_t kFreeMs = 2000, kAgainMs = 3500, kRestMs = 10000;
    Do Step(bool copyDown, bool playerUp, uint64_t now) {
        if (!copyDown || !playerUp) { since_ = 0; freed_ = false; return Do::Nothing; }
        if (since_ == 0) since_ = now;
        if (!freed_ && now - since_ >= kFreeMs) { freed_ = true; return Do::Free; }
        if (now - since_ < kAgainMs || now < restMs_) return Do::Nothing;
        since_ = 0;
        freed_ = false;
        restMs_ = now + kRestMs;
        return Do::Again;
    }

private:
    uint64_t since_ = 0, restMs_ = 0;
    bool freed_ = false;
};

/// How many times something happened since the last look. The counters have 8 bits and wrap around.
class Counter {
public:
    /// The first value is not news: it only says where to start.
    int Take(uint8_t v, bool first) {
        const int n = first ? 0 : static_cast<uint8_t>(v - last_);
        last_ = v;
        return n > 8 ? 1 : n;  // after a long silence only one is repeated
    }

private:
    uint8_t last_ = 0;
};

/// Keeps only the newest of what arrives without order. After a silence it accepts a sender that started counting again.
class Freshness {
public:
    bool Accept(uint32_t seq, uint64_t now) {
        const bool fresh = !any_ || Newer(seq, seq_) || now - at_ > 4000;
        if (!fresh) return false;
        any_ = true;
        seq_ = seq;
        at_ = now;
        return true;
    }
    uint64_t At() const { return at_; }
    /// Somebody else sends from now on, and counts from another number.
    void Another() { any_ = false; }

private:
    bool any_ = false;
    uint32_t seq_ = 0;
    uint64_t at_ = 0;
};


/// A song goes on by itself, so it is only told when it is not where the last time said that it would be.
inline bool Differs(const Radio& a, const Radio& b) {
    if (a.station != b.station || a.song != b.song || a.list != b.list) return true;
    return a.song != 0 && std::abs(static_cast<int64_t>(static_cast<int32_t>(a.began - b.began))) > 1500;
}

/// What is worth telling of a vehicle. The dirt, the doors and the fuel move all the time, so small changes wait.
inline bool Differs(const VehicleAct& a, const VehicleAct& b) {
    if (a.flags != b.flags || a.windows != b.windows || std::abs(a.dirt - b.dirt) > 25 || std::abs(a.tank - b.tank) > 25) return true;
    if (std::abs(a.fuel - b.fuel) > 3 || std::memcmp(a.plate, b.plate, sizeof(a.plate)) != 0 || Differs(a.radio, b.radio)) return true;
    for (int i = 0; i < kDoors; ++i) if (std::abs(a.doors[i] - b.doors[i]) > 25) return true;
    return false;
}

}  // namespace scarlett::live
