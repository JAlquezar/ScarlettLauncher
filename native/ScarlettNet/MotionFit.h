// SPDX-License-Identifier: Apache-2.0
// A movement of MotionFile.h on the skeleton of somebody of the game. Each file has a person of its own measures, who at rest may have the arms in
// another way, so what is taken from it is how much each part has turned from its rest and where the hips go, in lengths of leg. What the file does
// not have (fingers, face, clothes) goes on being said by the game.
#pragma once

#include "BodyPlay.h"
#include "MotionFile.h"

#include <array>

namespace scarlett::motion {

/// The bones of the game that take part. SKEL_ROOT is always the first one of a body.
struct Wanted { const char* name; Part part; int side; bool needed; };
inline constexpr Wanted kWanted[] = {
    {"SKEL_Pelvis", Part::Hips, 0, true}, {"SKEL_Spine0", Part::Spine, 0, true}, {"SKEL_Spine1", Part::Spine, 0, false}, {"SKEL_Spine2", Part::Spine, 0, false}, {"SKEL_Spine3", Part::Spine, 0, false},
    {"SKEL_Spine4", Part::Spine, 0, false}, {"SKEL_Neck0", Part::Neck, 0, false}, {"SKEL_Neck1", Part::Neck, 0, false}, {"SKEL_Head", Part::Head, 0, true},
    {"SKEL_L_Clavicle", Part::Clavicle, -1, false}, {"SKEL_L_UpperArm", Part::UpperArm, -1, true}, {"SKEL_L_Forearm", Part::Forearm, -1, true}, {"SKEL_L_Hand", Part::Hand, -1, true},
    {"SKEL_R_Clavicle", Part::Clavicle, 1, false}, {"SKEL_R_UpperArm", Part::UpperArm, 1, true}, {"SKEL_R_Forearm", Part::Forearm, 1, true}, {"SKEL_R_Hand", Part::Hand, 1, true},
    {"SKEL_L_Thigh", Part::Thigh, -1, true}, {"SKEL_L_Calf", Part::Calf, -1, true}, {"SKEL_L_Foot", Part::Foot, -1, true}, {"SKEL_L_Toe0", Part::Toe, -1, false},
    {"SKEL_R_Thigh", Part::Thigh, 1, true}, {"SKEL_R_Calf", Part::Calf, 1, true}, {"SKEL_R_Foot", Part::Foot, 1, true}, {"SKEL_R_Toe0", Part::Toe, 1, false},
};
inline constexpr size_t kBones = std::size(kWanted);
/// Where each one is in the skeleton of a body, or -1.
using Places = std::array<int, kBones>;

/// The skeleton of a body of the game at rest, each bone under the one that it hangs from.
struct Frame {
    std::vector<int> parent;
    std::vector<Turn> turn;
    std::vector<Spot> at;
};

enum class Only : uint8_t { Whole, Upper, Arms };

struct How {
    bool again = false;    // starts again at its end
    bool stays = false;    // keeps its last frame
    bool inPlace = false;  // the hips go up and down, and to no side
    bool asIs = false;     // looks where the file says, not ahead of the body
    Only only = Only::Whole;
    double speed = 1, from = 0, ms = -1;
    double fadeIn = 250, fadeOut = 300;
};

/// How far a movement is on somebody, in seconds.
struct Moving { double at = 0, length = 0; bool ends = false; };

/// The capsule of a body does not go with its bones: further than this it would be hit where it is not seen.
inline constexpr float kFurthest = 1.0f;

class Fit {
public:
    /// @returns why it cannot be, or nothing
    std::string Set(std::shared_ptr<const Motion> motion, const Frame& body, const Places& where, Only only) {
        motion_ = std::move(motion);
        nodes_.clear();
        const Motion& m = *motion_;
        const auto n = static_cast<int>(body.parent.size());
        std::vector<Turn> turn(n);
        std::vector<Spot> at(n);
        for (int i = 0; i < n; ++i) {
            const int p = body.parent[i];
            if (p >= i) return "the skeleton of this body has another order";
            turn[i] = p < 0 ? body.turn[i] : turn[p] * body.turn[i];
            at[i] = p < 0 ? body.at[i] : at[p] + turn[p] * body.at[i];
            if (!body::Settle(turn[i]) || !body::Finite(at[i])) return "the skeleton of this body cannot be read";
        }
        std::vector<int> role(n, -1);
        for (size_t k = 0; k < kBones; ++k) {
            if (where[k] < 0 || where[k] >= n) { if (kWanted[k].needed) return std::string("this body does not have ") + kWanted[k].name; continue; }
            role[where[k]] = static_cast<int>(k);
        }
        const auto bone = [&](Part part, int side) { for (size_t k = 0; k < kBones; ++k) if (kWanted[k].part == part && kWanted[k].side == side && where[k] >= 0) return where[k]; return -1; };
        const int hips = bone(Part::Hips, 0), head = bone(Part::Head, 0);
        const Spot up = Unit(at[head] - at[hips]), right = Unit(at[bone(Part::Thigh, 1)] - at[bone(Part::Thigh, -1)]);
        if (up.z < 0.8f || right.x < 0.8f) return "this body does not stand at rest as the others do";

        int spines = 0, spine = 0;
        for (size_t k = 0; k < kBones; ++k) if (kWanted[k].part == Part::Spine && where[k] >= 0) ++spines;
        // From where on it is said: all of it, the back, or both collar bones.
        std::vector<bool> mine(n, false);
        for (int i = 0; i < n; ++i) {
            const Role r = role[i] < 0 ? Role{} : Role{kWanted[role[i]].part, kWanted[role[i]].side};
            const bool begins = only == Only::Whole ? i == 0 : only == Only::Upper ? i == where[1] : r.part == Part::Clavicle || (r.part == Part::UpperArm && bone(Part::Clavicle, r.side) < 0);
            mine[i] = begins || (body.parent[i] >= 0 && mine[body.parent[i]]);
        }
        std::vector<bool> leads(n, false);
        for (int i = n - 1; i >= 0; --i) { if (role[i] >= 0) leads[i] = true; if (leads[i] && body.parent[i] >= 0) leads[body.parent[i]] = true; }

        const auto& back = m.Back();
        const int hipsOf = m.Find(Part::Hips), chest = back.empty() ? hipsOf : back.back();
        under_ = only == Only::Whole ? -1 : only == Only::Upper ? hipsOf : chest;
        for (int i = 0; i < n; ++i) {
            const bool counts = role[i] >= 0 && kWanted[role[i]].part == Part::Spine;
            if (counts) ++spine;
            if (!mine[i] || !leads[i]) continue;
            Node node;
            node.bone = i;
            node.rest = turn[i];
            node.local = body.turn[i];
            for (size_t k = 0; k < nodes_.size(); ++k) if (nodes_[k].bone == body.parent[i]) node.parent = static_cast<int>(k);
            if (node.parent < 0 && body.parent[i] >= 0) node.over = turn[body.parent[i]];
            if (i == 0) node.a = hipsOf;
            else if (role[i] >= 0) {
                const Wanted& w = kWanted[role[i]];
                if (w.part == Part::Hips) node.a = hipsOf;
                else if (w.part == Part::Spine) Share(node, hipsOf, back, static_cast<float>(spine) / static_cast<float>(spines));
                else if (w.part == Part::Neck) { node.a = m.Find(Part::Neck); node.b = m.Find(Part::Head); if (node.a < 0) node.a = chest; node.share = std::strcmp(w.name, "SKEL_Neck1") == 0 ? 0.5f : 0.0f; }
                else if (w.part == Part::Head) node.a = m.Find(Part::Head) >= 0 ? m.Find(Part::Head) : m.Find(Part::Neck);
                else Limb(node, w, at, bone);
            }
            nodes_.push_back(node);
        }
        // The hips go in lengths of leg, from the ground of each one.
        float low = at[hips].z;
        for (const int side : {-1, 1}) for (const Part p : {Part::Foot, Part::Toe}) if (const int i = bone(p, side); i >= 0) low = (std::min)(low, at[i].z);
        const Still& rest = m.Rest();
        float theirs = rest.at[hipsOf].z;
        for (const int side : {-1, 1}) for (const Part p : {Part::Foot, Part::Toe}) if (const int i = m.Find(p, side); i >= 0) theirs = (std::min)(theirs, rest.at[i].z);
        const float legs = rest.at[hipsOf].z - theirs;
        scale_ = legs > 1e-4f ? (at[hips].z - low) / legs : 0;
        if (!(scale_ > 0) || !std::isfinite(scale_)) return "the legs of the movement have no length";
        // What the feet have below them is not a bone in all the files.
        ground_ = low - (theirs - (rest.at[hipsOf].z - m.Legs())) * scale_;
        hipsAt_ = body::Back(turn[0]) * (at[hips] - at[0]);
        hips_ = hipsOf;
        whole_ = only == Only::Whole;
        Still s;
        m.At(0, s);
        start_ = s.at[hipsOf];
        const Spot ahead = s.turn[hipsOf] * Spot{0, 1, 0};
        heading_ = std::atan2(-ahead.x, ahead.y);
        // The ground of a movement is the lowest point that it reaches: for one that is all in the air, or that begins under the floor, it is that one.
        floor_ = m.Floor();
        return {};
    }

    const Motion& Of() const { return *motion_; }
    /// In metres of this body, and radians: where the one of the file begins. Two files of the same take are put together with this.
    Spot Begins() const { return start_ * scale_; }
    double Looks() const { return heading_; }

    void At(double seconds, const How& how, body::Shown& out) {
        const double length = motion_->Length();
        Pose(seconds, how, out);
        constexpr double kSeam = 0.25;
        if (!how.again || length < 2 * kSeam || seconds < length - kSeam) return;
        // It begins again without a jump.
        Pose(0, how, next_);
        const auto t = static_cast<float>((std::min)(1.0, (seconds - (length - kSeam)) / kSeam));
        for (size_t i = 0; i < out.joints.size(); ++i) out.joints[i].turn = body::Between(out.joints[i].turn, next_.joints[i].turn, t);
        for (size_t i = 0; i < out.shifts.size(); ++i) out.shifts[i].at = body::Between(out.shifts[i].at, next_.shifts[i].at, t);
    }

private:
    struct Node {
        int bone = 0, parent = -1;  // the parent, among the nodes
        int a = -1, b = -1;         // the joints of the file that say how it is, and how much of the second one
        float share = 0;
        Turn fix;                   // from its rest to the one of the file
        Turn rest, local, over;     // in the body, under its parent, and the one of a parent that is not said here
    };

    static void Share(Node& node, int hips, const std::vector<int>& back, float much) {
        if (back.empty()) { node.a = hips; return; }  // a file without a back that is known
        const float u = much * static_cast<float>(back.size());
        const auto one = static_cast<size_t>((std::max)(0.0f, std::ceil(u) - 1));
        const auto link = [&](size_t i) { return i == 0 ? hips : back[(std::min)(i, back.size()) - 1]; };
        node.a = link(one);
        node.b = link(one + 1);
        node.share = back.empty() ? 0 : u - static_cast<float>(one);
    }

    template <class Find>
    void Limb(Node& node, const Wanted& w, const std::vector<Spot>& at, const Find& bone) {
        const Motion& m = *motion_;
        const Still& rest = m.Rest();
        node.a = m.Find(w.part, w.side);
        const auto along = [&](Part part, Part next) {
            const int i = m.Find(part, w.side), mine = bone(part, w.side), after = bone(next, w.side);
            if (i < 0 || mine < 0 || after < 0) return Turn{};
            int j = m.Find(next, w.side);
            for (size_t k = 0; j < 0 && k < m.Links().size(); ++k) if (m.Links()[k].parent == i) j = static_cast<int>(k);
            return j < 0 ? Turn{} : Towards(at[after] - at[mine], rest.at[j] - rest.at[i]);
        };
        switch (w.part) {
            case Part::UpperArm: node.fix = along(Part::UpperArm, Part::Forearm); break;
            case Part::Forearm: case Part::Hand: node.fix = along(Part::Forearm, Part::Hand); if (node.a < 0) node.a = m.Find(Part::Forearm, w.side); break;
            case Part::Thigh: node.fix = along(Part::Thigh, Part::Calf); break;
            case Part::Calf: node.fix = along(Part::Calf, Part::Foot); break;
            case Part::Foot: if (node.a < 0) node.a = m.Find(Part::Calf, w.side); break;
            default: break;  // a toe or a collar bone that the file does not have stays with what it hangs from
        }
    }

    void Pose(double seconds, const How& how, body::Shown& out) {
        motion_->At(seconds, still_);
        const Turn face = Round({0, 0, 1}, how.asIs ? 0.0 : -static_cast<double>(heading_));
        const Turn base = under_ < 0 ? face : body::Back(still_.turn[under_]);
        out.joints.clear();
        out.shifts.clear();
        world_.resize(nodes_.size());
        for (size_t i = 0; i < nodes_.size(); ++i) {
            const Node& n = nodes_[i];
            const Turn over = n.parent >= 0 ? world_[n.parent] : n.over;
            Turn w = over * n.local;
            if (n.a >= 0) {
                Turn q = still_.turn[n.a];
                if (n.share > 0 && n.b >= 0) q = body::Between(q, still_.turn[n.b], n.share);
                w = base * q * n.fix * n.rest;
            }
            body::Settle(w);
            world_[i] = w;
            Turn local = body::Back(over) * w;
            body::Settle(local);
            out.joints.push_back({static_cast<uint16_t>(n.bone), false, local});
        }
        if (!whole_) return;
        const Spot go = face * (still_.at[hips_] - start_) * scale_;
        const float far_ = std::hypot(go.x, go.y);
        const float k = how.inPlace ? 0.0f : far_ > kFurthest ? kFurthest / far_ : 1.0f;
        const Spot want{go.x * k, go.y * k, ground_ + (still_.at[hips_].z - floor_) * scale_};
        out.shifts.push_back({0, want - world_[0] * hipsAt_});
    }

    std::shared_ptr<const Motion> motion_;
    std::vector<Node> nodes_;
    std::vector<Turn> world_;
    Still still_;
    body::Shown next_;
    int under_ = -1, hips_ = 0;
    bool whole_ = true;
    float scale_ = 1, ground_ = 0, floor_ = 0, heading_ = 0;
    Spot hipsAt_, start_;
};

}  // namespace scarlett::motion
