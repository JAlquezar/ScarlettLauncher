// SPDX-License-Identifier: Apache-2.0
// A movement of a person that a resource brings, in a .bvh file: the text that the programs of animation and the free collections of captured
// movement write. It is the tree of the joints, how they are at rest, and how each one is turned in each frame. Here it is read and is found out
// which joint is the elbow and where is up. Nothing of this needs the game: selfcheck_motion.cpp tries it alone. MotionFit.h puts it on a body.
#pragma once

#include "BodyPose.h"

#include <charconv>
#include <memory>
#include <string>
#include <string_view>

namespace scarlett::motion {

using body::Spot;
using body::Turn;

inline constexpr size_t kMostText = 24u << 20, kMostJoints = 256, kMostValues = 6u << 20;
inline constexpr double kLongest = 900;  // seconds

inline float Dot(Spot a, Spot b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline Spot Cross(Spot a, Spot b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
inline Spot Unit(Spot a) { const float n = body::Length(a); return n > 1e-6f ? a * (1 / n) : Spot{}; }
/// @param axis of length one
inline Turn Round(Spot axis, double radians) { const auto s = static_cast<float>(std::sin(radians / 2)); return {axis.x * s, axis.y * s, axis.z * s, static_cast<float>(std::cos(radians / 2))}; }
/// Of length one, whatever it had.
inline Turn Even(Turn q) { const float n = std::sqrt(body::Dot(q, q)); return n > 1e-6f ? Turn{q.x / n, q.y / n, q.z / n, q.w / n} : Turn{}; }
/// The shortest turn that takes one direction to the other.
inline Turn Towards(Spot from, Spot to) {
    from = Unit(from); to = Unit(to);
    const float d = Dot(from, to);
    if (d < -0.9999f) return Round(Unit(std::fabs(from.x) < 0.8f ? Cross(from, {1, 0, 0}) : Cross(from, {0, 1, 0})), 3.14159265358979);
    const Spot c = Cross(from, to);
    return Even({c.x, c.y, c.z, 1 + d});
}

enum class Part : uint8_t { None, Hips, Spine, Neck, Head, Clavicle, UpperArm, Forearm, Hand, Thigh, Calf, Foot, Toe };
struct Role { Part part = Part::None; int side = 0; };  // -1 left, 1 right

struct Link {
    std::string name;
    int parent = -1;
    Spot offset;
    uint8_t channel[6]{};  // 0 to 2 where it is, 3 to 5 how it is turned, in the order in which they are applied
    int channels = 0;
    size_t first = 0;
    bool end = false;      // only says how long the one before is
    Role role;
};

namespace detail {

class Words {
public:
    explicit Words(std::string_view text) : p_(text.data()), end_(text.data() + text.size()) {}
    std::string_view Next() {
        Skip();
        const char* from = p_;
        while (p_ < end_ && !Blank(*p_)) ++p_;
        return {from, static_cast<size_t>(p_ - from)};
    }
    /// The rest of the line: a name may have spaces in it.
    std::string_view Line() {
        while (p_ < end_ && (*p_ == ' ' || *p_ == '\t')) ++p_;
        const char* from = p_;
        while (p_ < end_ && *p_ != '\n' && *p_ != '\r') ++p_;
        const char* to = p_;
        while (to > from && Blank(to[-1])) --to;
        return {from, static_cast<size_t>(to - from)};
    }
    bool Number(double& v) {
        Skip();
        if (p_ < end_ && *p_ == '+') ++p_;
        const auto r = std::from_chars(p_, end_, v);
        if (r.ec != std::errc() || !std::isfinite(v)) return false;
        p_ = r.ptr;
        return p_ == end_ || Blank(*p_);
    }

private:
    static bool Blank(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }
    void Skip() { while (p_ < end_ && Blank(*p_)) ++p_; }
    const char *p_, *end_;
};

inline bool Same(std::string_view a, std::string_view lower) {
    if (a.size() != lower.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) if ((a[i] >= 'A' && a[i] <= 'Z' ? a[i] + 32 : a[i]) != lower[i]) return false;
    return true;
}

/// Every program has names of its own for the same joints.
inline Role RoleOf(std::string_view name) {
    if (const size_t colon = name.rfind(':'); colon != std::string_view::npos) name.remove_prefix(colon + 1);
    std::string low;
    for (const char c : name) if (c >= 'A' && c <= 'Z') low += static_cast<char>(c + 32); else if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) low += c; else low += '_';
    const auto cut = [&](std::string_view what) { if (const size_t at = low.find(what); at != std::string::npos) { low.erase(at, what.size()); return true; } return false; };
    for (const char* const start : {"mixamorig", "bip001", "bip01", "bip1", "character1", "skel_", "j_bip_c_", "j_bip_", "def_", "org_", "joint_", "b_"}) if (low.rfind(start, 0) == 0) { low.erase(0, std::strlen(start)); break; }
    Role r;
    if (cut("left")) r.side = -1;
    else if (cut("right")) r.side = 1;
    else {
        // "lThigh", "l_thigh", "Thigh_L", "thigh.L"
        const auto side = [](char c) { return c == 'l' ? -1 : c == 'r' ? 1 : 0; };
        while (!low.empty() && low.front() == '_') low.erase(0, 1);
        const size_t n = low.size();
        if (n > 2 && low[n - 2] == '_' && side(low[n - 1]) != 0) { r.side = side(low[n - 1]); low.erase(n - 2); }
        else if (n > 2 && low[1] == '_' && side(low[0]) != 0) { r.side = side(low[0]); low.erase(0, 2); }
        else if (n > 3 && side(low[0]) != 0) {
            for (const char* const one : {"shldr", "shoulder", "collar", "clavicle", "upperarm", "uparm", "arm", "humerus", "forearm", "lowarm", "lowerarm", "elbow", "radius", "wrist", "hand", "thigh", "hip", "upleg", "upperleg",
                                          "femur", "hipjoint", "shin", "calf", "knee", "leg", "lowleg", "lowerleg", "tibia", "foot", "ankle", "toe", "toes", "toebase", "buttock"})
                if (low.compare(1, std::string::npos, one) == 0) { r.side = side(low[0]); low.erase(0, 1); break; }
        }
    }
    std::string s;
    for (const char c : low) if (c != '_') s += c;
    size_t number = s.size();
    while (number > 0 && s[number - 1] >= '0' && s[number - 1] <= '9') --number;
    const std::string plain = s.substr(0, number);
    const auto is = [&](std::initializer_list<const char*> all) { for (const char* const one : all) if (plain == one) return true; return false; };
    if (r.side == 0) {
        if (is({"hips", "hip", "pelvis", "cog"})) r.part = Part::Hips;
        else if (is({"spine", "chest", "upperchest", "abdomen", "abdomenlower", "abdomenupper", "lowerback", "upperback", "thorax", "torso", "waist", "chestlower", "chestupper", "spineupper", "spinelower"})) r.part = Part::Spine;
        else if (is({"neck", "lowerneck", "upperneck", "necklower", "neckupper"})) r.part = Part::Neck;
        else if (is({"head"})) r.part = Part::Head;
        return r;
    }
    if (is({"clavicle", "collar", "collarbone", "shoulder"})) r.part = Part::Clavicle;
    else if (is({"upperarm", "uparm", "arm", "shldr", "shldrbend", "humerus"})) r.part = Part::UpperArm;
    else if (is({"forearm", "lowerarm", "lowarm", "elbow", "radius", "forearmbend"})) r.part = Part::Forearm;
    else if (is({"hand", "wrist"})) r.part = Part::Hand;
    else if (is({"upleg", "upperleg", "thigh", "hip", "femur", "thighbend"})) r.part = Part::Thigh;
    else if (is({"leg", "lowerleg", "lowleg", "calf", "shin", "knee", "tibia"})) r.part = Part::Calf;
    else if (is({"foot", "ankle"})) r.part = Part::Foot;
    else if (is({"toe", "toes", "toebase", "ball"})) r.part = Part::Toe;
    return r;
}

/// The side of the world of the file that is nearest: their worlds are straight, and a back at rest is not.
inline Spot Straight(Spot v) {
    const float x = std::fabs(v.x), y = std::fabs(v.y), z = std::fabs(v.z), most = (std::max)({x, y, z});
    if (most < 0.82f * body::Length(v)) return Unit(v);
    return most == x ? Spot{v.x > 0 ? 1.0f : -1.0f, 0, 0} : most == y ? Spot{0, v.y > 0 ? 1.0f : -1.0f, 0} : Spot{0, 0, v.z > 0 ? 1.0f : -1.0f};
}

/// The turn that takes these three sides to x, y and z.
inline Turn FromSides(Spot x, Spot y, Spot z) {
    const float sum = x.x + y.y + z.z;
    Turn q;
    if (sum > 0) q = {z.y - y.z, x.z - z.x, y.x - x.y, 1 + sum};
    else if (x.x > y.y && x.x > z.z) q = {1 + x.x - y.y - z.z, x.y + y.x, x.z + z.x, z.y - y.z};
    else if (y.y > z.z) q = {x.y + y.x, 1 + y.y - x.x - z.z, y.z + z.y, x.z - z.x};
    else q = {x.z + z.x, y.z + z.y, 1 + z.z - x.x - y.y, y.x - x.y};
    return Even(q);
}

}  // namespace detail

/// How a movement is at one instant: each joint in the world of a person that stands (x right, y ahead, z up), turned from how it is at rest.
struct Still {
    std::vector<Turn> turn;
    std::vector<Spot> at;
};

class Motion {
public:
    /// @returns nothing if it is not one, and why
    static std::shared_ptr<const Motion> Read(std::string_view text, std::string& why) {
        auto m = std::make_shared<Motion>();
        why = text.size() > kMostText ? "the file is too big" : m->ReadAll(text);
        return why.empty() ? m : nullptr;
    }

    double Length() const { return frames_ > 1 ? (frames_ - 1) * step_ : 0; }
    size_t Frames() const { return frames_; }
    size_t Bytes() const { return values_.size() * sizeof(float) + sizeof(*this); }
    const std::vector<Link>& Links() const { return links_; }
    /// The joint that does that, or -1.
    int Find(Part part, int side = 0) const {
        for (size_t i = 0; i < links_.size(); ++i) if (links_[i].role.part == part && links_[i].role.side == side) return static_cast<int>(i);
        return -1;
    }
    /// The ones between the hips and the neck, upwards.
    const std::vector<int>& Back() const { return back_; }
    const Still& Rest() const { return rest_; }
    /// From the lowest point of somebody who stands to the hips, and the height of the ground of the whole movement.
    float Legs() const { return legs_; }
    float Floor() const { return floor_; }

    void At(double seconds, Still& out) const {
        const double f = frames_ > 1 ? (std::clamp)(seconds / step_, 0.0, static_cast<double>(frames_ - 1)) : 0.0;
        const auto one = static_cast<size_t>(f);
        const auto part = static_cast<float>(f - static_cast<double>(one));
        out.turn.resize(links_.size());
        out.at.resize(links_.size());
        const float* a = &values_[one * width_];
        const float* b = part > 0 && one + 1 < frames_ ? a + width_ : nullptr;
        for (size_t i = 0; i < links_.size(); ++i) {
            const Link& l = links_[i];
            Turn q;
            Spot at = l.offset;
            Local(l, a, q, at);
            if (b != nullptr) {
                Turn q2;
                Spot at2 = l.offset;
                Local(l, b, q2, at2);
                q = body::Between(q, q2, part);
                at = body::Between(at, at2, part);
            }
            if (l.parent < 0) { out.turn[i] = q; out.at[i] = at; continue; }
            out.at[i] = out.at[l.parent] + out.turn[l.parent] * at;
            out.turn[i] = out.turn[l.parent] * q;
            body::Settle(out.turn[i]);
        }
        Stand(out);
    }

private:
    static void Local(const Link& l, const float* v, Turn& q, Spot& at) {
        static constexpr Spot axes[3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
        for (int c = 0; c < l.channels; ++c) {
            const float value = v[l.first + c];
            if (l.channel[c] < 3) (l.channel[c] == 0 ? at.x : l.channel[c] == 1 ? at.y : at.z) = value;
            else q = q * Round(axes[l.channel[c] - 3], value * 0.017453292519943295);
        }
    }
    void Stand(Still& s) const {
        const Turn back = body::Back(sides_);
        for (Turn& q : s.turn) q = sides_ * q * back;
        for (Spot& p : s.at) p = sides_ * p;
    }

    std::string ReadAll(std::string_view text) {
        if (text.size() >= 3 && static_cast<uint8_t>(text[0]) == 0xEF) text.remove_prefix(3);
        detail::Words w(text);
        if (!detail::Same(w.Next(), "hierarchy")) return "it does not begin with HIERARCHY: it is not a .bvh";
        std::vector<int> open;
        int fresh = -1;  // the one whose brace comes now
        for (;;) {
            const std::string_view word = w.Next();
            if (word.empty()) return "it ends before the movement";
            const bool end = detail::Same(word, "end");
            if (end || detail::Same(word, "root") || detail::Same(word, "joint")) {
                if (links_.size() >= kMostJoints) return "it has too many joints";
                if (open.empty() && !links_.empty()) return "it has more than one person: export one each time";
                Link l;
                l.name = std::string(w.Line());
                l.end = end;
                l.parent = open.empty() ? -1 : open.back();
                if (!end) l.role = detail::RoleOf(l.name);
                fresh = static_cast<int>(links_.size());
                links_.push_back(std::move(l));
            } else if (word == "{") {
                if (fresh < 0) return "a brace is in a place where none goes";
                open.push_back(fresh);
                fresh = -1;
            } else if (word == "}") {
                if (open.empty()) return "a brace is closed twice";
                open.pop_back();
            } else if (detail::Same(word, "offset")) {
                double x, y, z;
                if (open.empty() || !w.Number(x) || !w.Number(y) || !w.Number(z)) return "an OFFSET is not three numbers";
                links_[open.back()].offset = {static_cast<float>(x), static_cast<float>(y), static_cast<float>(z)};
            } else if (detail::Same(word, "channels")) {
                double n;
                if (open.empty() || !w.Number(n) || n < 0 || n > 6) return "CHANNELS has a number that is not one";
                Link& l = links_[open.back()];
                l.channels = static_cast<int>(n);
                l.first = width_;
                width_ += static_cast<size_t>(l.channels);
                for (int c = 0; c < l.channels; ++c) {
                    const std::string_view what = w.Next();
                    const int axis = what.empty() ? -1 : (what[0] | 32) - 'x';
                    if (axis < 0 || axis > 2 || what.size() < 2) return "a channel is called " + std::string(what);
                    if (detail::Same(what.substr(1), "position")) l.channel[c] = static_cast<uint8_t>(axis);
                    else if (detail::Same(what.substr(1), "rotation")) l.channel[c] = static_cast<uint8_t>(3 + axis);
                    else return "a channel is called " + std::string(what);
                }
            } else if (detail::Same(word, "motion")) {
                if (!open.empty() || links_.empty()) return "the movement begins before the joints end";
                break;
            } else return "it says " + std::string(word.substr(0, 24)) + " where a joint was expected";
        }
        double frames, step;
        if (!detail::Same(w.Next(), "frames:") || !w.Number(frames) || frames < 1 || frames != std::floor(frames)) return "it does not say how many frames there are";
        if (!detail::Same(w.Next(), "frame") || !detail::Same(w.Next(), "time:") || !w.Number(step) || step < 0.001 || step > 1) return "it does not say how long a frame is";
        if (width_ == 0) return "nothing moves in it";
        if (frames * static_cast<double>(width_) > static_cast<double>(kMostValues) || frames * step > kLongest) return "the movement is too long";
        frames_ = static_cast<size_t>(frames);
        step_ = step;
        values_.resize(frames_ * width_);
        for (float& v : values_) { double d; if (!w.Number(d)) return "the movement ends before its last frame, or has something that is not a number"; v = static_cast<float>(d); }
        return Understand();
    }

    /// Which joint is which, and where is up.
    std::string Understand() {
        // Where a shoulder and an arm are both called after the shoulder, the nearest one to the chest is the collar bone.
        for (const int side : {-1, 1}) if (Find(Part::UpperArm, side) < 0) if (const int i = Find(Part::Clavicle, side); i >= 0) links_[i].role.part = Part::UpperArm;
        // In a hand or a foot with two joints of that name, or a back that is also called after the hips, the first one is.
        for (size_t i = 0; i < links_.size(); ++i) {
            const Role r = links_[i].role;
            if (r.part != Part::None && r.part != Part::Spine && r.part != Part::Neck && Find(r.part, r.side) != static_cast<int>(i)) links_[i].role = {};
        }
        int hips = Find(Part::Hips);
        if (hips < 0 && links_[0].channels > 3) { hips = 0; links_[0].role = {Part::Hips, 0}; }
        const int head = Find(Part::Head) >= 0 ? Find(Part::Head) : Find(Part::Neck);
        if (hips < 0 || head < 0) return "no joint is called Hips, or none is called Head";
        for (const int side : {-1, 1})
            for (const Part p : {Part::UpperArm, Part::Forearm, Part::Thigh, Part::Calf})
                if (Find(p, side) < 0) return std::string("the ") + (side < 0 ? "left " : "right ") + (p == Part::UpperArm ? "upper arm" : p == Part::Forearm ? "forearm" : p == Part::Thigh ? "thigh" : "lower leg") + " is not found by its name";
        for (int i = links_[head].parent; i >= 0 && i != hips; i = links_[i].parent) if (links_[i].role.part == Part::Spine) back_.insert(back_.begin(), i);

        rest_.turn.assign(links_.size(), Turn{});
        rest_.at.resize(links_.size());
        for (size_t i = 0; i < links_.size(); ++i) rest_.at[i] = links_[i].parent < 0 ? Spot{} : rest_.at[links_[i].parent] + links_[i].offset;
        const Spot up = detail::Straight(rest_.at[head] - rest_.at[hips]);
        Spot right = rest_.at[Find(Part::Thigh, 1)] - rest_.at[Find(Part::Thigh, -1)];
        right = right - up * Dot(right, up);
        if (body::Length(up) < 0.5f || body::Length(right) < 1e-5f) return "at rest it does not look like somebody who stands";
        right = detail::Straight(right);
        right = Unit(right - up * Dot(right, up));
        sides_ = detail::FromSides(right, Cross(up, right), up);
        for (Spot& p : rest_.at) p = sides_ * p;
        float low = rest_.at[hips].z;
        for (const Spot& p : rest_.at) low = (std::min)(low, p.z);
        legs_ = rest_.at[hips].z - low;
        if (!(legs_ > 1e-4f)) return "at rest it does not look like somebody who stands";

        Still s;
        const size_t every = frames_ / 600 + 1;
        floor_ = 1e30f;
        for (size_t f = 0; f < frames_; f += every) {
            At(static_cast<double>(f) * step_, s);
            for (const Spot& p : s.at) { if (!body::Finite(p)) return "a joint is nowhere"; floor_ = (std::min)(floor_, p.z); }
        }
        return {};
    }

    std::vector<Link> links_;
    std::vector<int> back_;
    std::vector<float> values_;
    size_t width_ = 0, frames_ = 0;
    double step_ = 0;
    Turn sides_;
    Still rest_;
    float legs_ = 0, floor_ = 0;
};

}  // namespace scarlett::motion
