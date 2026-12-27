// How a copy walks after its player. Only decisions: RemotePeers.h turns them into orders of the game, and selfcheck_foot.cpp
// tries them on a body that starts late, takes a while to stop and slows down near its goal, as those of the game do.
//
// What went wrong before (first try with two people, 2026-12-23): the order was repeated every 450 ms with a goal in front of
// the player, so after a stop the copy went on for one or two metres, and three seconds later it was put back in one go.
//
// And what went wrong on 2026-12-25: copies of somebody at 7 m/s that went at 1.5. An order given at a walk stays a walk, whatever
// pace is asked for afterwards; and a body that stands needs up to a second to set off, and begins again with each new order.
// Seen later in the logs of that same day: putting a body somewhere ends its order too. It got another one 600 ms later, needed a
// second to set off, and by then it was far enough to be put again: it never ran. And an order for each small turn cut its stride.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace scarlett::foot {

inline double Turn(double from, double to) {
    const double d = std::fmod(to - from, 6.283185307179586);
    return d > 3.141592653589793 ? d - 6.283185307179586 : d < -3.141592653589793 ? d + 6.283185307179586 : d;
}

/// The last thing heard of the player.
struct Heard {
    double x = 0, y = 0, vx = 0, vy = 0;
    uint64_t ageMs = 0;
    bool sprint = false;
};

/// Where the copy is, and how fast it goes in this game.
struct Body { double x = 0, y = 0, vx = 0, vy = 0; };

/// Something that its player does not have in front stands in the way: the copy of a car, a door, this same player. After a while
/// without getting any nearer the copy stays where it got to, until its player goes somewhere else.
class Patience {
public:
    static constexpr uint64_t kMs = 1400;
    static constexpr double kElsewhere = 0.3;
    void Reset() { sinceMs_ = 0; gaveUp_ = false; }
    /// It begins to try from here.
    void Again() { sinceMs_ = 0; }
    bool GaveUp(uint64_t now, double gap, double x, double y) {
        if (gaveUp_ && std::hypot(x - x_, y - y_) < kElsewhere) return true;
        gaveUp_ = false;
        if (sinceMs_ == 0 || gap < best_ - 0.05) { sinceMs_ = now; best_ = gap; }
        if (now - sinceMs_ < kMs) return false;
        gaveUp_ = true;
        sinceMs_ = 0;
        x_ = x; y_ = y;
        return true;
    }

private:
    bool gaveUp_ = false;
    uint64_t sinceMs_ = 0;
    double best_ = 0, x_ = 0, y_ = 0;
};

struct Order {
    enum class Kind : uint8_t { Nothing, Go, Stop, Ease };
    Kind kind = Kind::Nothing;
    double x = 0, y = 0;  // Go: the goal. Ease: where to put it in this frame.
};

/// When a copy is put in its place instead of walking there, and whether it goes on running when that happens.
///
/// Try with two people of 2026-12-24: whoever sprinted was put 4 to 10 m further on every three seconds. Each time the copy was
/// stopped, lost the same metres while it picked up speed again, and had to be put forward again.
class Placer {
public:
    enum class Do : uint8_t { Walk, Put, PutRunning };
    static constexpr double kHardMeters = 8.0, kHardUp = 3.0, kFastMeters = 5.0, kFastSpeed = 3.5, kFarMeters = 5.0, kStandMeters = 0.6, kFloorMeters = 1.2, kCloseMeters = 0.8;
    static constexpr uint64_t kFastMs = 1000, kFarMs = 1500, kFloorMs = 2000, kLevelMs = 4000, kStandMs = 6000, kSettleMs = 2500;

    struct Look {
        double gap = 0, up = 0, speed = 0;  // how far it is from its place, how much higher that is, and how fast its player goes
        bool appeared = false;              // it was not on foot here until now
        bool sure = true;                   // the news are recent
        bool going = false, armed = false;
    };

    /// Seconds of its way that a copy which runs is put in front: the game has to set it going again, and that is lost.
    static double Ahead(double speed) { return (std::min)(0.35, 2.5 / (std::max)(0.1, speed)); }
    void Reset() { fastMs_ = farMs_ = floorMs_ = levelMs_ = stillMs_ = settlesMs_ = 0; stands_ = floors_ = 0; }
    const char* Why() const { return why_; }

    Do Step(uint64_t now, const Look& l) {
        const auto lasts = [&](uint64_t& since, bool is, uint64_t ms) {
            if (!is) { since = 0; return false; }
            if (since == 0) since = now;
            return now - since >= ms;
        };
        const double up = std::fabs(l.up);
        // One that has just been put further on is still setting off. Putting it again would only make it begin once more.
        const bool settles = settlesMs_ != 0 && now - settlesMs_ < kSettleMs;
        const bool fast = lasts(fastMs_, l.speed > kFastSpeed && l.gap > kFastMeters && !settles, kFastMs);
        const bool away = lasts(farMs_, l.speed >= 0.5 && l.gap > kFarMeters && !settles, kFarMs);
        // On top of something, or under it: walking does not take it there.
        const bool floor = lasts(floorMs_, up > kFloorMeters, kFloorMs << (std::min)(floors_, 4));
        if (lasts(levelMs_, up <= kFloorMeters, kLevelMs)) floors_ = 0;
        const bool still = lasts(stillMs_, l.speed < 0.18, kStandMs << (std::min)(stands_, 4));
        if (l.speed >= 0.18) stands_ = 0;
        if (l.appeared) {
            why_ = "firstSnap";
            Reset();
            return l.gap > kCloseMeters || up > kCloseMeters ? Do::Put : Do::Walk;
        }
        if (!l.sure) return Do::Walk;
        why_ = l.gap > kHardMeters || up > kHardUp ? "hardDesync" : fast ? "fastSnap" : away ? "farSnap" : floor ? "floorSnap" : still && l.gap > kStandMeters && !l.armed ? "standSnap" : nullptr;
        if (why_ == nullptr) return Do::Walk;
        // Whatever does not let it stay there would push it out again, and it would be put there without end.
        // The same with something to stand on that only exists in the other game: it would fall and be put up again.
        const int stands = still ? stands_ + 1 : stands_, floors = floor ? floors_ + 1 : floors_;
        Reset();
        stands_ = stands;
        floors_ = floors;
        const bool runs = l.going && l.speed > 2.0 && up < kFloorMeters && l.gap < 4.0 * kHardMeters;
        settlesMs_ = runs ? now : 0;
        return runs ? Do::PutRunning : Do::Put;
    }

private:
    uint64_t fastMs_ = 0, farMs_ = 0, floorMs_ = 0, levelMs_ = 0, stillMs_ = 0, settlesMs_ = 0;
    int stands_ = 0, floors_ = 0;
    const char* why_ = nullptr;
};

/// A copy that was told to stop and goes on. What its body does by itself, like staggering from a blow or landing, is not that:
/// cutting it was one of the reasons for blows and jumps that ended halfway.
class Runaway {
public:
    enum class Do : uint8_t { Nothing, Ask, Stop };
    static constexpr double kMps = 0.8;
    static constexpr uint64_t kSureMs = 700;
    void Reset() { sinceMs_ = 0; asked_ = false; }
    /// @param told it has been told to stop, and nothing else moves it
    template <class Busy> Do Step(uint64_t now, bool told, double own, Busy busy) {
        if (!told || own < kMps || busy()) { Reset(); return Do::Nothing; }
        if (sinceMs_ == 0) sinceMs_ = now;
        if (now - sinceMs_ < kSureMs) return Do::Nothing;
        sinceMs_ = now;
        asked_ = !asked_;
        return asked_ ? Do::Ask : Do::Stop;
    }

private:
    uint64_t sinceMs_ = 0;
    bool asked_ = false;
};

class Follower {
public:
    static constexpr double kNearMeters = 0.12;   // closer than this it is well placed
    static constexpr double kEaseMeters = 0.8;    // up to here a body at rest is slid, further away it walks
    static constexpr double kEaseSpeed = 0.5;
    static constexpr double kCatchSpeed = 2.5, kCatchStep = 0.2, kCatchPace = 1.2;  // m/s from which it is done, metres of each time, and m/s gained
    static constexpr double kTrail = 0.07;        // seconds. The news of a stop comes late: going a bit behind, it does not go past.

    /// The copy has lost its order: somebody else moved it, or it has just appeared.
    void Reset() { going_ = false; moved_ = false; stillMs_ = 0; gain_ = 0; easing_ = false; catching_ = false; coasting_ = false; peak_ = 0; restMs_ = 0; trim_ = 0; placed_ = false; patience_.Reset(); }
    bool Going() const { return going_; }
    /// How hard it has to move while it goes: 1 walks, 2 runs, 3 sprints.
    float Ratio() const { return static_cast<float>(ratio_); }
    /// The pace with which the order is given. Afterwards it can be slowed down, but not sped up.
    float OrderRatio() const { return static_cast<float>(given_); }
    /// How much is missing to its speed, 0..1.
    double Lack() const { return lack_; }
    /// For the log: how a copy keeps up with somebody that runs. What it is asked for, what it does and how far behind it is.
    struct Running {
        double asked = 0, own = 0, behind = 0;
        int frames = 0, pushes = 0;
        int orders[7]{};  // by reason, as in Why
        double given = 0, after = 0;  // the last run that began: the pace of its order, and its own speed one second later
    };
    enum Why : uint8_t { kBegins, kPace, kForgotten, kTurn, kSpent, kOld, kPlaced };
    Running TakeRunning() { const Running r = running_; running_ = Running{}; return r; }

    /// A body at rest needs up to a second to break into a run. Once for each run, if it has not begun yet, it can be helped.
    bool Kick(uint64_t now) {
        if (!going_ || kicked_ || stillMs_ == 0 || given_ < 2.0 || heardSpeed_ < 3.5 || now - orderMs_ < 150) return false;
        return kicked_ = true;
    }

    /// It was put further on. That ended its order, so it gets another one at once, at full pace.
    void Moved() { trim_ = 0; placed_ = going_; }

    /// A body that sprints goes as fast as its player at the most, so what it lost at the start would be lost until the end.
    /// Now and then it is put a few centimetres further on: so little does not stop its legs.
    /// @returns true when it has to be put `x`, `y` from where it is
    bool CatchUp(double dt, const Body& b, double& x, double& y) {
        const double own = std::hypot(b.vx, b.vy);
        // One that is still gaining speed would lose it.
        if (!going_ || behind_ < 0.5 || own < kCatchSpeed || own < 0.8 * heardSpeed_) catching_ = false;
        else if (behind_ > 1.5) catching_ = true;
        waited_ += dt;
        if (!catching_ || ++frames_ < 3) { if (!catching_) waited_ = 0; return false; }
        frames_ = 0;
        ++running_.pushes;
        // The frame in which it is put somewhere does not count its own step.
        const double step = (std::min)((std::min)(kCatchStep, kCatchPace * waited_), behind_ * 0.1);
        waited_ = 0;
        x = b.vx * dt + along_[0] * step;
        y = b.vy * dt + along_[1] * step;
        return true;
    }

    Order Step(uint64_t now, const Heard& news, const Body& b) {
        // In a silence others take the player for stopped. How they were going when they were last heard is what counts here.
        Heard p = news;
        if (p.ageMs < 400) { heardX_ = p.vx; heardY_ = p.vy; } else { p.vx = heardX_; p.vy = heardY_; }
        if (now - lastMs_ > 300) Reset();  // it was in a car, or on the ground: its order is no longer that one
        const double dt = lastMs_ == 0 || now <= lastMs_ ? 0.0 : (std::min)(0.1, (now - lastMs_) / 1000.0);
        lastMs_ = now;
        const double own = std::hypot(b.vx, b.vy);
        Learn(b, own);
        if (own >= kStill) { stillMs_ = 0; moved_ = true; }
        else if (stillMs_ == 0) stillMs_ = now;

        // In silence it goes on as it was for a moment and then slows down, instead of running on and coming back.
        const double age = static_cast<double>(p.ageMs), late = (std::min)(kFadeMs, (std::max)(0.0, age - kTrustMs));
        const double fade = 1.0 - late / kFadeMs;
        const double ahead = ((std::min)(age, kTrustMs) + late - late * late / (2.0 * kFadeMs)) / 1000.0;
        const double heard = std::hypot(p.vx, p.vy), speed = heard * fade;
        const double tx = p.x + p.vx * ahead, ty = p.y + p.vy * ahead;

        peak_ = (std::max)(speed, peak_ - peak_ * 1.2 * dt);
        Slowing(now, p, heard);
        const bool braking = peak_ - speed > 0.8 && (slowing_ > 3.0 || fade < 1.0), resting = speed < (going_ && !braking ? 0.25 : 0.35);
        const double gx = tx - b.x, gy = ty - b.y, gap = std::hypot(gx, gy);

        behind_ = 0;
        if (resting) return Rest(now, dt, b, own, tx, ty, gx, gy, gap);
        restMs_ = 0;
        easing_ = false;
        patience_.Reset();

        const double ux = p.vx / heard, uy = p.vy / heard, behind = gx * ux + gy * uy - speed * kTrail;
        // The player also takes a while to stop: this is what is left to them.
        const double left = braking && slowing_ > 3.0 ? (std::min)(3.0, speed * speed / (2.0 * slowing_)) : 0.0;
        // It also stops for an instant when its player only changes to a walk: waiting to be sure costs half a metre in every stop.
        if (braking && going_ && behind + left <= Coast(own)) return Halt(b, own);
        if (braking && !going_ && behind < kEaseMeters) return {};
        if (!braking) { behind_ = behind; along_[0] = ux; along_[1] = uy; }
        Pace(dt, now, speed + 1.0 * behind, own, p.sprint || speed > 4.6 || behind > 2.0);
        // Until it has most of the speed of somebody who runs, all that it can give.
        if (speed > 3.5 && own < 0.6 * speed) ratio_ = 3.0;
        if (speed > 5.0 && going_ && now - startMs_ > 1500) { running_.asked += speed; running_.own += own; running_.behind += behind; ++running_.frames; }
        if (going_ && !timed_ && now - startMs_ >= 1000) { timed_ = true; if (speed > 3.5) { running_.given = given_; running_.after = own; } }
        // Towards a point of its way that is in front of it, so that it joins the way little by little.
        const double front = (std::max)(2.0, speed * 0.8);
        double wx = gx + ux * front, wy = gy + uy * front;
        const double away = std::hypot(wx, wy);
        // It is ahead of its player: it waits for them on the way instead of turning round.
        if (wx * ux + wy * uy < 0.3 * away || away < 0.5) { wx = ux; wy = uy; } else { wx /= away; wy /= away; }
        return Go(now, b, wx, wy, (std::max)(8.0, speed * 8.0));
    }

private:
    static constexpr double kTrustMs = 200.0, kFadeMs = 300.0;
    static constexpr double kStill = 0.3, kHalfPace = 0.5;
    static constexpr double kRunGain = 6.0;  // m/s2. Whoever only walks gains less when setting off.
    static constexpr uint64_t kSetOffMs = 1300, kDeadMs = 600;

    Order Rest(uint64_t now, double dt, const Body& b, double own, double tx, double ty, double gx, double gy, double gap) {
        if (gap < kNearMeters) patience_.Again();
        else if (patience_.GaveUp(now, gap, tx, ty)) { easing_ = false; return going_ ? Halt(b, own) : Order{}; }
        if (going_) {
            // How much is left in the direction in which it goes. Past the place it stops at once.
            const double along = own > 0.3 ? (gx * b.vx + gy * b.vy) / own : gap;
            if (along <= Coast(own) + 0.05 || gap < kNearMeters) return Halt(b, own);
            Pace(dt, now, (std::max)(1.2, 1.3 * gap), own, gap > 3.0);
            return Go(now, b, gx / gap, gy / gap, gap, tx, ty);
        }
        if (own > 0.4) { restMs_ = 0; return {}; }  // it is still stopping
        if (restMs_ == 0) restMs_ = now;
        if (now - restMs_ < 200) { patience_.Again(); return {}; }
        if (gap > kEaseMeters) { easing_ = false; trim_ = 0; Pace(dt, now, (std::max)(1.2, 1.3 * gap), own, gap > 3.0); return Go(now, b, gx / gap, gy / gap, gap, tx, ty); }
        if (gap < (easing_ ? 0.03 : kNearMeters)) { easing_ = false; return {}; }
        easing_ = true;
        const double step = (std::min)(kEaseSpeed * dt, gap * 0.5);
        return {Order::Kind::Ease, b.x + gx / gap * step, b.y + gy / gap * step};
    }

    Order Go(uint64_t now, const Body& b, double wx, double wy, double lead) { return Go(now, b, wx, wy, lead, b.x + wx * lead, b.y + wy * lead); }

    /// An order that changes nothing is not given: each one begins the stride again.
    Order Go(uint64_t now, const Body& b, double wx, double wy, double lead, double x, double y) {
        const uint64_t since = now - orderMs_;
        const double off = std::fabs(Turn(std::atan2(way_[1], way_[0]), std::atan2(wy, wx)));
        const bool spent = std::hypot(goal_[0] - b.x, goal_[1] - b.y) < 0.4 * lead_ && lead > 0.6 * lead_;
        const bool moved = lead < 6.0 && std::hypot(goal_[0] - x, goal_[1] - y) > 0.5;
        // The game may forget it, for example when somebody knocks the character down: then it does not move, and it is told again.
        const bool forgotten = stillMs_ != 0 && now - (std::max)(stillMs_, orderMs_) >= (moved_ && now - startMs_ >= kSetOffMs ? kDeadMs : kSetOffMs);
        // Each order begins the stride again, so a turn has to be worth it. And much more so while it sets off.
        const double own = std::hypot(b.vx, b.vy);
        const bool setsOff = !moved_ || (own < 0.6 * want_ && now - startMs_ < kSetOffMs);
        const bool turned = setsOff ? off > 0.7 && since >= 200 : (off > 0.6 && since >= 60) || (off > (want_ > 3.5 ? 0.35 : 0.17) && since >= 300);
        const bool faster = ratio_ > given_ + kHalfPace && since >= 150;
        const Why why = !going_ ? kBegins : placed_ ? kPlaced : faster ? kPace : forgotten ? kForgotten : turned ? kTurn : (spent || moved) && since >= 200 ? kSpent : kOld;
        if (why == kOld && since < 5000) return {};
        ++running_.orders[why];
        if (!going_ || placed_) { startMs_ = now; timed_ = kicked_ = false; }
        if (!going_ || placed_ || forgotten) { moved_ = false; stillMs_ = 0; }
        placed_ = false;
        // Whoever begins to run has hardly any speed in the first news: how fast they gain it tells.
        given_ = (std::max)(ratio_, gain_ > kRunGain || (going_ && ratio_ > 1.6) ? 3.0 : ratio_);
        going_ = true;
        easing_ = coasting_ = false;
        orderMs_ = now;
        way_[0] = wx; way_[1] = wy;
        goal_[0] = x; goal_[1] = y;
        lead_ = lead;
        return {Order::Kind::Go, x, y};
    }

    Order Halt(const Body& b, double own) {
        going_ = false;
        restMs_ = 0;
        trim_ = 0;
        lack_ = 0;
        patience_.Again();
        coasting_ = own > 0.8;
        from_[0] = b.x; from_[1] = b.y;
        fromSpeed_ = own;
        return {Order::Kind::Stop, b.x, b.y};
    }

    /// The speed of each pace is not the same in every character, so what is missing is added little by little.
    void Pace(double dt, uint64_t now, double want, double own, bool fast) {
        want_ = want = (std::min)(7.5, (std::max)(0.6, want));
        const double usual = want < 1.7 ? 0.6 + 0.4 * want / 1.7 : want < 4.4 ? 1.0 + (want - 1.7) / 2.7 : 2.0 + (want - 4.4) / 2.6;
        if (going_ && now - orderMs_ > 400) trim_ = (std::max)(-0.5, (std::min)(0.6, trim_ + (want - own) * 0.5 * dt));
        ratio_ = (std::max)(0.6, (std::min)(fast ? 3.0 : 2.2, usual + trim_));
        lack_ = (std::max)(0.0, (std::min)(1.0, 3.0 * (want - own) / (std::max)(1.0, want)));
    }

    /// How fast the player loses speed, from one thing heard to the next.
    void Slowing(uint64_t now, const Heard& p, double heard) {
        const uint64_t at = now - (std::min)(now, p.ageMs);
        if (at <= heardAt_ + 5) return;
        const double span = (at - heardAt_) / 1000.0, loss = (heardSpeed_ - heard) / span;
        gain_ = heardAt_ == 0 || span > 0.5 ? 0.0 : gain_ <= 0.0 ? -loss : (gain_ - loss) / 2.0;
        slowing_ = heardAt_ == 0 || span > 0.5 ? 0.0 : loss <= 0.0 ? 0.0 : slowing_ <= 0.0 ? loss : (slowing_ + loss) / 2.0;
        heardAt_ = at;
        heardSpeed_ = heard;
    }

    static int Gait(double speed) { return speed < 2.5 ? 0 : speed < 5.0 ? 1 : 2; }
    double Coast(double own) const { return own * coast_[Gait(own)]; }

    /// How far a body goes after it is told to stop is measured each time that it stops.
    void Learn(const Body& b, double own) {
        if (!coasting_ || own > 0.2) return;
        coasting_ = false;
        const double took = std::hypot(b.x - from_[0], b.y - from_[1]) / fromSpeed_;
        double& known = coast_[Gait(fromSpeed_)];
        known = (std::max)(0.03, (std::min)(0.6, known * 0.6 + took * 0.4));
    }

    bool going_ = false, easing_ = false, coasting_ = false, moved_ = false, catching_ = false, timed_ = false, kicked_ = false, placed_ = false;
    uint64_t stillMs_ = 0;  // since when its body does not move
    double given_ = 1, gain_ = 0;
    int frames_ = 0;
    double waited_ = 0, behind_ = 0, along_[2]{1, 0};  // how far its player is, and which way they go
    Patience patience_;
    double want_ = 0, heardX_ = 0, heardY_ = 0;
    uint64_t lastMs_ = 0, orderMs_ = 0, restMs_ = 0, startMs_ = 0;
    Running running_;
    double way_[2]{1, 0}, goal_[2]{}, lead_ = 0, from_[2]{}, fromSpeed_ = 1;
    uint64_t heardAt_ = 0;
    double heardSpeed_ = 0, slowing_ = 0;
    double peak_ = 0, ratio_ = 1, trim_ = 0, lack_ = 0;
    double coast_[3]{0.12, 0.2, 0.3};  // seconds of its own speed
};

}  // namespace scarlett::foot
