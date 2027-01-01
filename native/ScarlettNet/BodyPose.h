// SPDX-License-Identifier: Apache-2.0
// The posture of a body: how each bone that an animation moves is turned under its parent. Here are its numbers, what is worth
// saying of it and how it travels. Nothing of this needs the game: selfcheck_pose.cpp tries it alone. Same bytes as
// Snet2BodyPose.cs in ScarlettServer; both sides share test vectors.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

namespace scarlett::body {

struct Turn { float x = 0, y = 0, z = 0, w = 1; };
struct Spot { float x = 0, y = 0, z = 0; };

inline Spot operator+(Spot a, Spot b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline Spot operator-(Spot a, Spot b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline Spot operator*(Spot a, float k) { return {a.x * k, a.y * k, a.z * k}; }
inline float Length(Spot a) { return std::sqrt(a.x * a.x + a.y * a.y + a.z * a.z); }
inline float Apart(Spot a, Spot b) { return Length(a - b); }
inline bool Finite(Spot a) { return std::isfinite(a.x) && std::isfinite(a.y) && std::isfinite(a.z); }

inline float Dot(Turn a, Turn b) { return a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w; }
inline Turn Back(Turn q) { return {-q.x, -q.y, -q.z, q.w}; }
inline Turn operator*(Turn a, Turn b) {
    return {a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y, a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
            a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w, a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z};
}
inline Spot operator*(Turn q, Spot v) {
    const Spot u{q.x, q.y, q.z}, t{2 * (u.y * v.z - u.z * v.y), 2 * (u.z * v.x - u.x * v.z), 2 * (u.x * v.y - u.y * v.x)};
    return {v.x + q.w * t.x + (u.y * t.z - u.z * t.y), v.y + q.w * t.y + (u.z * t.x - u.x * t.z), v.z + q.w * t.z + (u.x * t.y - u.y * t.x)};
}
/// Of length one. What is not a turn stays as no turn at all.
inline bool Settle(Turn& q) {
    const float n = Dot(q, q);
    if (!(n > 0.25f && n < 4.0f)) { q = Turn{}; return false; }
    const float k = 1.0f / std::sqrt(n);
    q = {q.x * k, q.y * k, q.z * k, q.w * k};
    return true;
}
/// Radians from one to the other.
inline float Angle(Turn a, Turn b) { return 2.0f * std::acos((std::min)(1.0f, std::fabs(Dot(a, b)))); }
inline Turn Between(Turn a, Turn b, float t) {
    const float s = Dot(a, b) < 0 ? -1.0f : 1.0f, r = 1.0f - t;
    Turn q{a.x * r + b.x * s * t, a.y * r + b.y * s * t, a.z * r + b.z * s * t, a.w * r + b.w * s * t};
    Settle(q);
    return q;
}
inline Spot Between(Spot a, Spot b, float t) { return a + (b - a) * t; }

constexpr int kMostBones = 1024;   // that everybody with the same model has
constexpr int kMostJoints = 160, kMostShifts = 10;
constexpr int kRoots = 4;          // the first bones carry the whole body: always said
constexpr float kMostShift = 1.6f;

/// Body flags.
constexpr uint8_t kPoseAir = 1, kPoseHeld = 2, kPoseLimp = 4, kPoseClimbs = 8, kPoseWater = 16;

struct Joint { uint16_t bone = 0; bool fine = false; Turn turn; };
struct Shift { uint16_t bone = 0; Spot at; };

struct Pose {
    uint16_t slot = 0;        // who it is: the server writes it
    uint32_t seq = 0;
    uint32_t stampMs = 0;     // clock of the one it belongs to
    uint8_t stepMs = 0;       // how often that one looks at its body
    uint8_t flags = 0;        // kPoseHeld: until one step before, the body was still as in the last pose said
    uint32_t rig = 0;         // print of the skeleton: another one does not take this pose
    double x = 0, y = 0, z = 0, heading = 0;
    float vx = 0, vy = 0, vz = 0;
    std::vector<Shift> shifts;
    std::vector<Joint> joints;  // in order of bone

    const Joint* Find(uint16_t bone) const {
        const auto it = std::lower_bound(joints.begin(), joints.end(), bone, [](const Joint& j, uint16_t b) { return j.bone < b; });
        return it != joints.end() && it->bone == bone ? &*it : nullptr;
    }
    const Shift* FindShift(uint16_t bone) const {
        for (const Shift& s : shifts) if (s.bone == bone) return &s;
        return nullptr;
    }
};

// ---- The bytes

namespace wire {

constexpr size_t kHeader = 34;
constexpr size_t kMost = 1100;
constexpr double kPlaceStep = 0.002;

/// The largest part of a turn is not sent, since the others say it. `Bits` for each of the other three.
template <int Bits> inline uint64_t Pack(Turn q) {
    Settle(q);
    const float c[4] = {q.x, q.y, q.z, q.w};
    int big = 0;
    for (int i = 1; i < 4; ++i) if (std::fabs(c[i]) > std::fabs(c[big])) big = i;
    constexpr double kTop = (1 << Bits) - 1, kHalf = 0.70710678118654752;
    const double sign = c[big] < 0 ? -1.0 : 1.0;
    uint64_t out = static_cast<uint64_t>(big);
    int at = 2;
    for (int i = 0; i < 4; ++i) {
        if (i == big) continue;
        const double v = (std::max)(0.0, (std::min)(1.0, (c[i] * sign + kHalf) / (2 * kHalf)));
        out |= static_cast<uint64_t>(std::floor(v * kTop + 0.5)) << at;
        at += Bits;
    }
    return out;
}
template <int Bits> inline Turn Unpack(uint64_t in) {
    constexpr double kTop = (1 << Bits) - 1, kHalf = 0.70710678118654752;
    const int big = static_cast<int>(in & 3);
    double c[4]{}, sum = 0;
    int at = 2;
    for (int i = 0; i < 4; ++i) {
        if (i == big) continue;
        c[i] = static_cast<double>(in >> at & ((1ULL << Bits) - 1)) / kTop * (2 * kHalf) - kHalf;
        sum += c[i] * c[i];
        at += Bits;
    }
    c[big] = std::sqrt((std::max)(0.0, 1.0 - sum));
    Turn q{static_cast<float>(c[0]), static_cast<float>(c[1]), static_cast<float>(c[2]), static_cast<float>(c[3])};
    Settle(q);
    return q;
}

struct Writer {
    std::vector<uint8_t> b;
    void U8(uint8_t v) { b.push_back(v); }
    void Le(uint64_t v, int bytes) { for (int i = 0; i < bytes; ++i) b.push_back(static_cast<uint8_t>(v >> (8 * i))); }
    void Place(double v) {
        const double q = std::isfinite(v) ? std::floor(v / kPlaceStep + 0.5) : 0.0;
        Le(static_cast<uint32_t>(static_cast<int32_t>((std::max)(-8388607.0, (std::min)(8388607.0, q)))), 3);
    }
    void Small(double v, double step) {
        const double q = std::isfinite(v) ? std::floor(v / step + 0.5) : 0.0;
        Le(static_cast<uint16_t>(static_cast<int16_t>((std::max)(-32767.0, (std::min)(32767.0, q)))), 2);
    }
};
struct Reader {
    const uint8_t* p;
    size_t left;
    bool ok = true;
    uint64_t Le(int bytes) {
        if (left < static_cast<size_t>(bytes)) { ok = false; left = 0; return 0; }
        uint64_t v = 0;
        for (int i = 0; i < bytes; ++i) v |= static_cast<uint64_t>(p[i]) << (8 * i);
        p += bytes;
        left -= static_cast<size_t>(bytes);
        return v;
    }
    double Place() { const auto v = static_cast<uint32_t>(Le(3)); return (static_cast<int32_t>(v << 8) >> 8) * kPlaceStep; }
    double Small(double step) { return static_cast<int16_t>(Le(2)) * step; }
};

constexpr double kTwoPi = 6.283185307179586, kShiftStep = 0.00005;

inline std::vector<uint8_t> Encode(const Pose& m) {
    Writer w;
    w.b.reserve(kHeader + m.shifts.size() * 8 + m.joints.size() * 5 + 48);
    w.Le(m.slot, 2); w.Le(m.seq, 4); w.Le(m.stampMs, 4); w.U8(m.stepMs); w.U8(m.flags); w.Le(m.rig, 4);
    w.Place(m.x); w.Place(m.y); w.Place(m.z);
    double h = std::isfinite(m.heading) ? std::fmod(m.heading, kTwoPi) : 0.0;
    if (h < 0) h += kTwoPi;
    w.Le(static_cast<uint64_t>(std::floor(h * (65536.0 / kTwoPi) + 0.5)) & 0xFFFF, 2);
    w.Small(m.vx, 0.01); w.Small(m.vy, 0.01); w.Small(m.vz, 0.01);
    const size_t shifts = (std::min)(m.shifts.size(), static_cast<size_t>(kMostShifts));
    w.U8(static_cast<uint8_t>(shifts));
    for (size_t i = 0; i < shifts; ++i) {
        w.Le(m.shifts[i].bone, 2);
        w.Small(m.shifts[i].at.x, kShiftStep); w.Small(m.shifts[i].at.y, kShiftStep); w.Small(m.shifts[i].at.z, kShiftStep);
    }
    // Which bones: how many are skipped and how many follow, until both are zero.
    const size_t joints = (std::min)(m.joints.size(), static_cast<size_t>(kMostJoints));
    int next = 0;
    for (size_t i = 0; i < joints;) {
        size_t end = i + 1;
        while (end < joints && m.joints[end].bone == m.joints[end - 1].bone + 1 && end - i < 255) ++end;
        int skip = m.joints[i].bone - next;
        for (; skip > 255; skip -= 255) { w.U8(255); w.U8(0); }
        w.U8(static_cast<uint8_t>(skip)); w.U8(static_cast<uint8_t>(end - i));
        next = m.joints[end - 1].bone + 1;
        i = end;
    }
    w.U8(0); w.U8(0);
    for (size_t i = 0; i < joints; i += 8) {
        uint8_t bits = 0;
        for (size_t k = i; k < joints && k < i + 8; ++k) if (m.joints[k].fine) bits |= static_cast<uint8_t>(1 << (k - i));
        w.U8(bits);
    }
    for (size_t i = 0; i < joints; ++i) {
        if (m.joints[i].fine) w.Le(Pack<12>(m.joints[i].turn), 5);
        else w.Le(Pack<10>(m.joints[i].turn), 4);
    }
    return std::move(w.b);
}

inline bool Decode(const uint8_t* b, size_t size, Pose& m) {
    if (size < kHeader || size > kMost) return false;
    Reader r{b, size};
    m = Pose{};
    m.slot = static_cast<uint16_t>(r.Le(2)); m.seq = static_cast<uint32_t>(r.Le(4)); m.stampMs = static_cast<uint32_t>(r.Le(4));
    m.stepMs = static_cast<uint8_t>(r.Le(1)); m.flags = static_cast<uint8_t>(r.Le(1)); m.rig = static_cast<uint32_t>(r.Le(4));
    m.x = r.Place(); m.y = r.Place(); m.z = r.Place();
    m.heading = static_cast<double>(r.Le(2)) * (kTwoPi / 65536.0);
    m.vx = static_cast<float>(r.Small(0.01)); m.vy = static_cast<float>(r.Small(0.01)); m.vz = static_cast<float>(r.Small(0.01));
    const size_t shifts = static_cast<size_t>(r.Le(1));
    if (shifts > static_cast<size_t>(kMostShifts)) return false;
    for (size_t i = 0; i < shifts; ++i) {
        Shift s;
        s.bone = static_cast<uint16_t>(r.Le(2));
        s.at = {static_cast<float>(r.Small(kShiftStep)), static_cast<float>(r.Small(kShiftStep)), static_cast<float>(r.Small(kShiftStep))};
        if (s.bone >= kMostBones) return false;
        m.shifts.push_back(s);
    }
    for (int bone = 0; r.ok;) {
        const int skip = static_cast<int>(r.Le(1)), run = static_cast<int>(r.Le(1));
        if (skip == 0 && run == 0) break;
        bone += skip;
        if (bone + run > kMostBones || m.joints.size() + static_cast<size_t>(run) > static_cast<size_t>(kMostJoints)) return false;
        for (int i = 0; i < run; ++i) m.joints.push_back(Joint{static_cast<uint16_t>(bone++), false, Turn{}});
    }
    for (size_t i = 0; i < m.joints.size() && r.ok; i += 8) {
        const auto bits = static_cast<uint8_t>(r.Le(1));
        for (size_t k = i; k < m.joints.size() && k < i + 8; ++k) m.joints[k].fine = (bits >> (k - i) & 1) != 0;
    }
    for (Joint& j : m.joints) {
        if (!r.ok) break;
        j.turn = j.fine ? Unpack<12>(r.Le(5)) : Unpack<10>(r.Le(4));
    }
    return r.ok && r.left == 0;
}

}  // namespace wire

// ---- What is worth saying

/// A look at a body: each common bone under its parent, and how far its turn reaches.
struct Body {
    uint32_t rig = 0;
    int bones = 0;
    std::array<Turn, kMostBones> turn;
    std::array<Spot, kMostBones> at;     // under its parent
    std::array<Spot, kMostBones> rest;   // where the game puts it when nobody moves it
    std::array<float, kMostBones> reach; // metres to the furthest bone that hangs from it
    double x = 0, y = 0, z = 0, heading = 0;
    float vx = 0, vy = 0, vz = 0;
    uint8_t flags = 0;
};

/// Chooses what to say of our own body and when. What moves a lot of the body is said every time. A finger or an eyelid, when it
/// has moved, or when its turn comes, so that whoever arrives late ends up having them all.
class Teller {
public:
    static constexpr uint8_t kStepMs = 45;
    static constexpr uint32_t kStillMs = 250;
    static constexpr float kLongReach = 0.25f;     // metres: from here on it is said each time, and with more detail
    static constexpr float kShortMoves = 0.0015f;  // metres at the end of the bone that make a short one worth saying
    static constexpr float kMoves = 0.004f, kQuite = 0.0015f, kPlaceMoves = 0.01f, kHeadingMoves = 0.01f;
    /// A short bone is said at least once in so many poses. Far away the server passes one of each two, three or four: with this
    /// number all of them end up arriving.
    static constexpr uint32_t kTurnOf = 7;
    static constexpr float kShifted = 0.005f;

    /// @param stepMs how often it is asked
    /// @param mostJoints with fewer than all of them, the ones that move the most of the body go first
    explicit Teller(uint8_t stepMs = kStepMs, int mostJoints = kMostJoints) : stepMs_(stepMs), mostJoints_(static_cast<size_t>(mostJoints)) {}

    void Reset() { said_ = false; }

    /// @param animated whether an animation is who moves each bone; the rest is worked out by each game
    /// @returns false when nobody would notice the difference
    bool Tell(const Body& b, const bool* animated, double nowMs, Pose& out) {
        if (b.bones <= kRoots || b.bones > kMostBones) return false;
        if (!said_ || b.rig != rig_) {
            said_ = false;
            rig_ = b.rig;
            reach_.fill(0.0f);
            shifts_.clear();
        }
        float most = 0;
        for (int i = 0; i < b.bones; ++i) {
            reach_[i] = (std::max)(reach_[i], b.reach[i]);  // a curled limb is as long as before
            if (said_ && (i < kRoots || animated[i])) most = (std::max)(most, Moved(i, b.turn[i]));
        }
        if (said_) {
            for (const Shift& s : shifts_) if (s.bone < b.bones) most = (std::max)(most, Apart(s.at, b.at[s.bone]));
            const double turned = std::fabs(std::remainder(b.heading - heading_, wire::kTwoPi));
            const double went = (std::max)({std::fabs(b.x - x_), std::fabs(b.y - y_), std::fabs(b.z - z_)});
            const bool quite = most < kQuite && went < 0.5 * kPlaceMoves && turned < 0.5 * kHeadingMoves;
            const bool still = most < kMoves && went < kPlaceMoves && turned < kHeadingMoves && b.flags == flags_;
            if (still && nowMs - saidMs_ < kStillMs) { stillBefore_ = quite; ++quiet_; return false; }
        }

        out = Pose{};
        out.seq = ++seq_;
        out.stampMs = static_cast<uint32_t>(static_cast<uint64_t>(nowMs));
        out.stepMs = stepMs_;
        out.flags = static_cast<uint8_t>(b.flags | (said_ && quiet_ > 0 && stillBefore_ ? kPoseHeld : 0));
        out.rig = b.rig;
        out.x = b.x; out.y = b.y; out.z = b.z; out.heading = b.heading;
        out.vx = b.vx; out.vy = b.vy; out.vz = b.vz;

        Choose(b, animated, out);
        PickShifts(b, animated, out);

        said_ = true;
        saidMs_ = nowMs;
        quiet_ = 0;
        stillBefore_ = false;
        x_ = b.x; y_ = b.y; z_ = b.z; heading_ = b.heading; flags_ = b.flags;
        return true;
    }

private:
    float Moved(int i, Turn now) const { return Angle(last_[i], now) * (std::max)(0.02f, reach_[i]); }

    void Choose(const Body& b, const bool* animated, Pose& out) {
        picked_.clear();
        const uint32_t turn = seq_ % kTurnOf;
        for (int i = 0; i < b.bones; ++i) {
            if (i >= kRoots && !animated[i]) continue;
            const bool longOne = i < kRoots || reach_[i] >= kLongReach;
            if (!longOne && said_ && Moved(i, b.turn[i]) < kShortMoves && static_cast<uint32_t>(i) % kTurnOf != turn) continue;
            picked_.push_back(i);
        }
        if (picked_.size() > mostJoints_) {
            std::stable_sort(picked_.begin(), picked_.end(), [&](int l, int r) { return Weight(b, l) > Weight(b, r); });
            picked_.resize(mostJoints_);
            std::sort(picked_.begin(), picked_.end());
        }
        for (const int i : picked_) {
            out.joints.push_back(Joint{static_cast<uint16_t>(i), i < kRoots || reach_[i] >= kLongReach, b.turn[i]});
            last_[i] = b.turn[i];
        }
    }
    /// What was left out goes on moving away from what was said of it, and ends up being the first.
    float Weight(const Body& b, int i) const { return i < kRoots ? 1e6f : said_ ? Moved(i, b.turn[i]) : reach_[i]; }

    void PickShifts(const Body& b, const bool* animated, Pose& out) {
        shifts_.clear();
        for (int i = 0; i < b.bones; ++i) {
            if (i >= 2 && !animated[i]) continue;
            if (!Finite(b.at[i]) || Length(b.at[i]) > kMostShift) continue;
            if (i < 2 || Apart(b.at[i], b.rest[i]) > kShifted) shifts_.push_back(Shift{static_cast<uint16_t>(i), b.at[i]});
        }
        if (shifts_.size() > static_cast<size_t>(kMostShifts)) {
            std::stable_sort(shifts_.begin() + 2, shifts_.end(), [&](const Shift& l, const Shift& r) { return reach_[l.bone] > reach_[r.bone]; });
            shifts_.resize(kMostShifts);
        }
        out.shifts = shifts_;
    }

    uint8_t stepMs_;
    size_t mostJoints_;
    bool said_ = false, stillBefore_ = false;
    uint32_t rig_ = 0, seq_ = 0;
    int quiet_ = 0;
    uint8_t flags_ = 0;
    double saidMs_ = 0, x_ = 0, y_ = 0, z_ = 0, heading_ = 0;
    std::array<Turn, kMostBones> last_{};
    std::array<float, kMostBones> reach_{};
    std::vector<Shift> shifts_;
    std::vector<int> picked_;
};

}  // namespace scarlett::body
