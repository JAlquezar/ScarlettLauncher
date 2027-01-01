// SPDX-License-Identifier: Apache-2.0
// Shows something that another computer samples with its own clock: a little late, always equally late, so that what the network
// does to the packets is not seen. The feet and the place of a body come from the same instant, and that is why they do not slide.
#pragma once

#include "BodyPose.h"

#include <deque>

namespace scarlett::body {

/// What instant of the other computer has to be seen now. It learns how late the packets come and how uneven they are.
class Playhead {
public:
    static constexpr double kLeastMs = 50, kMostMs = 260, kSpareMs = 8, kJumpMs = 300;
    static constexpr double kWindowMs = 6000, kHurry = 0.12;
    static constexpr size_t kKept = 96;

    void Reset() { *this = Playhead{}; }

    /// @param stamp of the other clock, and when it got here. In order of arrival.
    /// @param spacing from the one before to this one in the other clock, or zero if the other was quiet
    void Heard(double stamp, double arrivedMs, double spacing) {
        late_.push_back({arrivedMs, arrivedMs - stamp, spacing});
        while (late_.size() > kKept || (late_.size() > 1 && arrivedMs - late_.front().at > kWindowMs)) late_.pop_front();
        double least = late_.front().late;
        for (const Sample& s : late_) least = (std::min)(least, s.late);
        sorted_.clear();
        double gap = 0;
        const size_t recent = late_.size() > 16 ? late_.size() - 16 : 0;
        for (size_t i = 0; i < late_.size(); ++i) {
            sorted_.push_back(late_[i].late - least);
            if (i >= recent) gap = (std::max)(gap, late_[i].spacing);
        }
        std::sort(sorted_.begin(), sorted_.end());
        const double uneven = sorted_[(sorted_.size() - 1) * 95 / 100];
        least_ = least;
        const double wanted = (std::max)(kLeastMs, (std::min)(kMostMs, (std::min)(gap, 200.0) + uneven + kSpareMs));
        // Room is made at once, and given back little by little: a wifi that failed once tends to fail again.
        reserve_ = reserve_ <= 0 || wanted > reserve_ ? wanted : (std::max)(wanted, reserve_ - 1.5);
    }

    bool Ready() const { return !late_.empty(); }
    double ReserveMs() const { return reserve_; }

    /// The instant to show. It hurries or waits a little instead of jumping.
    double At(double nowMs) {
        const double goal = nowMs - least_ - reserve_;
        if (!running_ || std::fabs(goal - shown_ - (nowMs - nowMs_)) > kJumpMs) shown_ = goal;
        else if (const double dt = (std::max)(0.0, nowMs - nowMs_); dt > 0) {
            const double behind = goal - (shown_ + dt);
            shown_ += dt + (std::max)(-kHurry * dt, (std::min)(kHurry * dt, behind * (std::min)(1.0, dt / 150.0)));
        }
        running_ = true;
        nowMs_ = nowMs;
        return shown_;
    }

private:
    struct Sample { double at, late, spacing; };
    std::deque<Sample> late_;
    std::vector<double> sorted_;
    double least_ = 0, reserve_ = 0, shown_ = 0, nowMs_ = 0;
    bool running_ = false;
};

/// What a copy has to look like in this frame.
struct Shown {
    float weight = 0;          // how much of it: it comes in and goes away little by little
    uint32_t rig = 0;
    uint8_t flags = 0;
    bool cut = false;          // it has just appeared somewhere else
    double x = 0, y = 0, z = 0, heading = 0, vx = 0, vy = 0, vz = 0;
    std::vector<Joint> joints;
    std::vector<Shift> shifts;
};

class PosePlayer {
public:
    static constexpr double kFadeInMs = 100, kFadeOutMs = 120, kHoldMs = 550, kHoldMovingMs = 220, kAheadMs = 120, kCutMeters = 5.0;
    static constexpr uint32_t kForget = 8 * Teller::kTurnOf;  // poses without a bone before it is left to this game
    static constexpr size_t kKept = 24;

    void Reset() { *this = PosePlayer{}; }

    /// One that arrived late is still useful if what it says has not been shown yet.
    bool Hear(Pose p, double arrivedMs) {
        if (!kept_.empty() && p.rig != kept_.back().pose.rig) Reset();
        double stamp = p.stampMs;
        if (known_) {
            stamp = newest_ + static_cast<int32_t>(p.stampMs - static_cast<uint32_t>(static_cast<uint64_t>(newest_)));
            if (std::fabs(stamp - newest_) > 10000) { Reset(); stamp = p.stampMs; }
        }
        if (stamp < 0) return false;
        const auto after = std::find_if(kept_.begin(), kept_.end(), [&](const Kept& k) { return k.at >= stamp; });
        if (after != kept_.end() && after->at == stamp) return false;
        if (after != kept_.end()) {
            if (after == kept_.begin()) return false;  // older than everything that is known
            head_.Heard(stamp, arrivedMs, 0);
            Fill(p, std::prev(after)->pose, false);
            kept_.insert(after, Kept{stamp, std::move(p)});
            return true;
        }
        double spacing = 0;
        if (known_) {
            Kept& last = kept_.back();
            const bool next = p.seq == last.pose.seq + 1;
            spacing = next && stamp - last.at > 1.5 * p.stepMs ? 0 : stamp - last.at;
            Fill(p, last.pose, true);
            // It was still, so nothing was said of it, until one step before this.
            if (next && (p.flags & kPoseHeld) != 0 && p.stepMs != 0 && stamp - last.at > 1.5 * p.stepMs) {
                Kept same = last;
                same.at = stamp - p.stepMs;
                same.pose.vx = same.pose.vy = same.pose.vz = 0;
                kept_.push_back(std::move(same));
            }
        }
        if (!known_) { said_.assign(kMostBones, p.seq - kForget); for (const Joint& j : p.joints) said_[j.bone] = p.seq; }
        head_.Heard(stamp, arrivedMs, spacing);
        kept_.push_back(Kept{stamp, std::move(p)});
        newest_ = stamp;
        known_ = true;
        while (kept_.size() > kKept) kept_.pop_front();
        return true;
    }

    bool Any() const { return known_; }
    double ReserveMs() const { return head_.ReserveMs(); }
    /// For the log: milliseconds of the other clock that are still to be shown. Less than zero, it ran out.
    double LeftMs() const { return newest_ - shownMs_; }

    /// @returns false when there is nothing of it to show
    bool At(double nowMs, Shown& out) {
        out.joints.clear();
        out.shifts.clear();
        out.weight = 0;
        out.cut = false;
        if (!known_) return false;
        const double at = head_.At(nowMs), dt = lastMs_ <= 0 ? 0.0 : (std::max)(0.0, nowMs - lastMs_);
        lastMs_ = nowMs;
        shownMs_ = at;
        size_t i = 0;
        while (i + 1 < kept_.size() && kept_[i + 1].at <= at) ++i;
        const Kept& a = kept_[i];
        const bool pair = i + 1 < kept_.size() && a.at <= at;
        const Kept& b = pair ? kept_[i + 1] : a;
        const double span = b.at - a.at;
        float t = pair && span > 0 ? static_cast<float>((at - a.at) / span) : 1.0f;

        const double went = std::sqrt((b.pose.x - a.pose.x) * (b.pose.x - a.pose.x) + (b.pose.y - a.pose.y) * (b.pose.y - a.pose.y) + (b.pose.z - a.pose.z) * (b.pose.z - a.pose.z));
        const bool jumps = pair && went > (std::max)(kCutMeters, 90.0 * span / 1000.0);
        if (jumps) t = t < 0.5f ? 0.0f : 1.0f;
        const double from = jumps && t >= 1.0f ? b.at : a.at;
        out.cut = jumps && t >= 1.0f && cutAt_ != from;
        if (out.cut) cutAt_ = from;

        const Pose& p = t >= 1.0f || !pair ? b.pose : a.pose;
        out.rig = p.rig;
        out.flags = t < 0.5f ? a.pose.flags : b.pose.flags;
        Place(a, b, t, jumps, out);
        const double speed = std::sqrt(out.vx * out.vx + out.vy * out.vy), past = at - kept_.back().at;
        if (!pair && past > 0) {
            // Nothing newer yet: it goes on as it went for a moment.
            const double on = (std::min)(past, kAheadMs) / 1000.0;
            out.x += out.vx * on; out.y += out.vy * on;
            if ((out.flags & kPoseAir) != 0) out.z += out.vz * on;
            if (past > kAheadMs) out.vx = out.vy = out.vz = 0;
        }
        Mix(a.pose, b.pose, t, out);

        // Whoever runs and is not heard any more would be seen skating.
        const double hold = speed > 0.5 ? kHoldMovingMs : kHoldMs;
        const bool lost = past > hold || at < kept_.front().at - 400;
        weight_ = lost ? (std::max)(0.0, weight_ - dt / kFadeOutMs) : (std::min)(1.0, weight_ + dt / kFadeInMs);
        out.weight = static_cast<float>(weight_);
        // What is behind is not needed any more, except the one that is being left.
        while (kept_.size() > 2 && kept_[1].at < at - 50) kept_.pop_front();
        return out.weight > 0;
    }

private:
    struct Kept { double at = 0; Pose pose; };

    /// The bones that this one does not say are as in the one before, unless nobody has said them for a long time.
    void Fill(Pose& p, const Pose& last, bool newest) {
        if (newest) for (const Joint& j : p.joints) said_[j.bone] = p.seq;
        merged_.clear();
        size_t i = 0, k = 0;
        while (i < p.joints.size() || k < last.joints.size()) {
            const int mine = i < p.joints.size() ? p.joints[i].bone : kMostBones, before = k < last.joints.size() ? last.joints[k].bone : kMostBones;
            if (mine <= before) { merged_.push_back(p.joints[i++]); if (mine == before) ++k; }
            else { if (p.seq - said_[before] < kForget || !newest) merged_.push_back(last.joints[k]); ++k; }
        }
        p.joints = merged_;
    }

    static void Place(const Kept& a, const Kept& b, float t, bool jumps, Shown& out) {
        const Pose &p = a.pose, &q = b.pose;
        const double span = (b.at - a.at) / 1000.0, u = t;
        if (jumps || span <= 0 || span > 0.35) {
            out.x = p.x + (q.x - p.x) * u; out.y = p.y + (q.y - p.y) * u; out.z = p.z + (q.z - p.z) * u;
        } else {
            // A curve that leaves and arrives at the speeds that were said.
            const double u2 = u * u, u3 = u2 * u, h1 = u3 - 2 * u2 + u, h2 = u3 - u2, e = -2 * u3 + 3 * u2;
            const auto along = [&](double x0, double x1, double v0, double v1) {
                const double straight = x1 - x0, most = 2.5 * std::fabs(straight) + 0.02;
                const auto sane = [&](double v) { return (std::max)(-most, (std::min)(most, v * span)); };
                return x0 + straight * e + sane(v0) * h1 + sane(v1) * h2;
            };
            out.x = along(p.x, q.x, p.vx, q.vx);
            out.y = along(p.y, q.y, p.vy, q.vy);
            out.z = along(p.z, q.z, p.vz, q.vz);
        }
        out.heading = p.heading + std::remainder(q.heading - p.heading, wire::kTwoPi) * u;
        out.vx = p.vx + (q.vx - p.vx) * u; out.vy = p.vy + (q.vy - p.vy) * u; out.vz = p.vz + (q.vz - p.vz) * u;
    }

    static void Mix(const Pose& a, const Pose& b, float t, Shown& out) {
        size_t k = 0;
        for (const Joint& j : b.joints) {
            while (k < a.joints.size() && a.joints[k].bone < j.bone) ++k;
            const bool both = k < a.joints.size() && a.joints[k].bone == j.bone;
            out.joints.push_back(Joint{j.bone, j.fine, both && t < 1.0f ? Between(a.joints[k].turn, j.turn, t) : j.turn});
        }
        for (const Shift& s : b.shifts) {
            const Shift* was = a.FindShift(s.bone);
            out.shifts.push_back(Shift{s.bone, was != nullptr ? Between(was->at, s.at, t) : s.at});
        }
    }

    std::deque<Kept> kept_;
    std::vector<uint32_t> said_;  // in which pose each bone was last said
    std::vector<Joint> merged_;
    Playhead head_;
    bool known_ = false;
    double newest_ = 0, weight_ = 0, lastMs_ = 0, shownMs_ = 0, cutAt_ = -1;
};

/// Takes the capsule of a copy to where its player was at the instant that is being shown. The legs come from the posture, so
/// nothing of this is seen on them. The body also moves by itself in this game, and how much is measured from one frame to the next
/// instead of asked: what the game answers about its speed changes with each thing that it does.
class Guide {
public:
    static constexpr double kFarMeters = 3.0, kFarUp = 2.0, kPerSecond = 12.0, kMostStep = 0.5, kGroundUp = 0.08, kLeast = 0.003;

    struct Move { bool any = false, put = false; double x = 0, y = 0, z = 0; };

    void Reset() { *this = Guide{}; }

    /// @returns where to leave it in this frame
    Move Step(double dt, const Shown& s, double x, double y, double z) {
        dt = (std::max)(0.001, (std::min)(0.1, dt));
        if (left_) {
            const double k = 1.0 - std::exp(-dt / 0.06);
            const double at[3] = {x - x_, y - y_, z - z_};
            for (int i = 0; i < 3; ++i) {
                const double v = (std::max)(-12.0, (std::min)(12.0, at[i] / dt));
                own_[i] += (v - own_[i]) * k;
            }
        }
        Move m;
        const double ex = s.x - x, ey = s.y - y, ez = s.z - z;
        if (s.cut || !left_ || std::hypot(ex, ey) > kFarMeters + 0.15 * std::hypot(s.vx, s.vy) || std::fabs(ez) > kFarUp) {
            m.any = m.put = s.cut || std::hypot(ex, ey) > 0.3 || std::fabs(ez) > 0.5;
            m.x = m.put ? s.x : x; m.y = m.put ? s.y : y; m.z = m.put ? s.z : z;
            own_[0] = own_[1] = own_[2] = 0;
            return Leave(m);
        }
        const double part = 1.0 - std::exp(-kPerSecond * dt);
        double dx = ex * part + (s.vx - own_[0]) * dt, dy = ey * part + (s.vy - own_[1]) * dt, dz = 0;
        const bool loose = (s.flags & (kPoseAir | kPoseClimbs | kPoseWater)) != 0;
        if (loose) dz = ez * part + (s.vz - own_[2]) * dt;
        else if (std::fabs(ez) > kGroundUp) dz = ez * part;  // on its own ground it stands by itself
        const double size = std::sqrt(dx * dx + dy * dy + dz * dz);
        if (size > kMostStep) { const double k = kMostStep / size; dx *= k; dy *= k; dz *= k; }
        m.any = size > kLeast;
        m.x = m.any ? x + dx : x; m.y = m.any ? y + dy : y; m.z = m.any ? z + dz : z;
        return Leave(m);
    }

private:
    Move Leave(const Move& m) { left_ = true; x_ = m.x; y_ = m.y; z_ = m.z; return m; }

    bool left_ = false;
    double x_ = 0, y_ = 0, z_ = 0, own_[3]{};
};

}  // namespace scarlett::body
