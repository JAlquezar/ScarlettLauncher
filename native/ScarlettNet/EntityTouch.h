// SPDX-License-Identifier: Apache-2.0
// What the copy of a vehicle does with what it has around it in this game: the car of this player, somebody on foot, another vehicle
// where it has to go, and a floor that is not its own. Only numbers: selfcheck_entities.cpp runs it.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace scarlett::ent {

/// A crash between the car of this player and the copy of the one of another. Each game works out its own. A copy that is being pulled
/// towards its place is a wall, so from the moment they touch nobody pulls it until the news of its owner can already tell the crash.
class Bump {
public:
    static constexpr double kNear = 12.0, kHigh = 2.0, kSoftest = 3.0;       // metres, and metres per second at which they come together
    static constexpr uint64_t kSolveMs = 30, kLateMs = 120, kApartMs = 400;  // what the game gets to work it out; after that it is not a crash any more
    static constexpr double kShare = 0.35, kMostPush = 5.0, kLeastPush = 0.5;

    struct Seen { double x = 0, y = 0, z = 0, myX = 0, myY = 0, itsX = 0, itsY = 0; };  // where it is from here, and both speeds
    struct Told { bool loose = false, hit = false, solved = false; double closing = 0, lost = 0, pushX = 0, pushY = 0; };

    /// @param newsMs how long the news of its owner takes
    /// @param touching asked only when it matters
    template <class Touching> Told Step(const Seen& s, double newsMs, uint64_t now, Touching touching) {
        Told t;
        const double gap = std::hypot(s.x, s.y);
        if (gap > kNear || gap < 0.1 || std::fabs(s.z) > kHigh) { *this = Bump{}; return t; }
        const double nx = s.x / gap, ny = s.y / gap, mine = s.myX * nx + s.myY * ny, closing = mine - (s.itsX * nx + s.itsY * ny);
        // Once they have been seen apart, they only matter again when they come together.
        const bool asks = !apart_ || closing >= kSoftest || closing_ >= kSoftest, touches = asks && touching();
        if (touches && apart_ && closing_ >= kSoftest && now - lastMs_ <= kLateMs) {
            // What each one had before is what was seen the time before: now the game has already changed it.
            hitMs_ = now;
            looseUntil_ = now + static_cast<uint64_t>((std::max)(120.0, (std::min)(260.0, newsMs * 2.0)));
            hitX_ = nx_; hitY_ = ny_; hitMine_ = mine_; hitClosing_ = closing_;
            t.hit = true;
        } else if (hitMs_ != 0 && now - hitMs_ >= kSolveMs) {
            // Two that weigh the same share what they came together with. If the crash took almost nothing from this one, it was not felt.
            t.solved = true;
            t.lost = hitMine_ - (s.myX * hitX_ + s.myY * hitY_);
            const double missing = (std::min)(kMostPush, hitClosing_ * kShare) - (std::max)(0.0, t.lost);
            if (now - hitMs_ <= kLateMs && t.lost > -1.0 && missing >= kLeastPush) { t.pushX = -hitX_ * missing; t.pushY = -hitY_ * missing; }
            hitMs_ = 0;
        }
        if (touches) { touchedMs_ = now; apart_ = false; }
        else if (now - touchedMs_ >= kApartMs) apart_ = true;
        t.closing = t.hit || t.solved ? hitClosing_ : closing;
        t.loose = now < looseUntil_;
        lastMs_ = now;
        nx_ = nx; ny_ = ny; mine_ = mine; closing_ = closing;
        return t;
    }
    bool Loose(uint64_t now) const { return now < looseUntil_; }

private:
    bool apart_ = false;  // they were seen without touching: a new copy that appears against this car did not crash into it
    uint64_t lastMs_ = 0, touchedMs_ = 0, hitMs_ = 0, looseUntil_ = 0;
    double nx_ = 0, ny_ = 0, mine_ = 0, closing_ = 0, hitX_ = 0, hitY_ = 0, hitMine_ = 0, hitClosing_ = 0;
};

/// How much room a copy has until whoever is on foot in front of it, in metres. Negative if nobody is.
/// (x, y, z) from the copy to that person, and (vx, vy) where the copy goes.
inline double RoomAhead(double x, double y, double z, double vx, double vy) {
    constexpr double kFront = 2.8, kWide = 1.6, kHigh = 2.0;  // from the middle of a car to its front, half of it and a bit more
    const double speed = std::hypot(vx, vy);
    if (speed < 0.5 || std::fabs(z) > kHigh) return -1.0;
    const double along = (x * vx + y * vy) / speed, across = std::fabs(x * vy - y * vx) / speed;
    if (along <= 0.0 || across > kWide) return -1.0;
    return (std::max)(0.0, along - kFront);
}
/// The fastest that it may go to stop with that much room, half a metre before.
inline double SpeedToStop(double room) { return room <= 0.5 ? 0.0 : std::sqrt(2.0 * 7.0 * (room - 0.5)); }

/// A copy that stays on another floor: on the bridge while its owner is under it. It is near, so nothing else notices it.
class FloorWatch {
public:
    static constexpr double kHigh = 2.0, kCalm = 1.5;
    static constexpr uint64_t kWaitMs = 1200;
    /// @param dz from the copy to where its owner has it
    /// @param ownerVz while it goes up or down, both heights change and the copy comes behind
    bool Lost(double dz, double ownerVz, double copyVz, uint64_t now) {
        const bool off = std::fabs(dz) >= kHigh && std::fabs(ownerVz) < kCalm && std::fabs(copyVz) < kCalm;
        if (!off || now - lastMs_ > 500) sinceMs_ = off ? now : 0;
        lastMs_ = now;
        if (sinceMs_ == 0 || now - sinceMs_ < kWaitMs) return false;
        sinceMs_ = now;
        return true;
    }

private:
    uint64_t sinceMs_ = 0, lastMs_ = 0;
};

/// A copy is not put where there is something. It waits, and only a vehicle of nobody makes it wait for so long that it goes anyway.
class PlaceWait {
public:
    static constexpr uint64_t kMostMs = 1500;
    /// @param person whether what is there is this player, or the vehicle of this player: then it always waits
    bool May(bool taken, bool person, uint64_t now) {
        if (!taken) { sinceMs_ = 0; return true; }
        if (sinceMs_ == 0 || now - lastMs_ > 1000) sinceMs_ = now;
        lastMs_ = now;
        return !person && now - sinceMs_ >= kMostMs;
    }

private:
    uint64_t sinceMs_ = 0, lastMs_ = 0;
};

}  // namespace scarlett::ent
