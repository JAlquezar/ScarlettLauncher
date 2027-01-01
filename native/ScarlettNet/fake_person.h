// SPDX-License-Identifier: Apache-2.0
// For the tests: people with the names of the bones of the game, and files of movements as several programs write them.
#pragma once

#include "MotionFit.h"

#include <cstdio>

namespace scarlett::motion {

/// A body at rest with the arms half way down, whose bones have each one its own turn, as the ones of a game have.
struct Person {
    std::vector<std::string> names;
    Frame frame;
    Places where;

    explicit Person(float tall = 1.0f) {
        where.fill(-1);
        const auto add = [&](const char* name, const char* under, Spot at) {
            int p = -1;
            for (size_t i = 0; i < names.size(); ++i) if (names[i] == under) p = static_cast<int>(i);
            names.push_back(name);
            frame.parent.push_back(p);
            placed_.push_back(at * tall);
        };
        add("SKEL_ROOT", "", {0, 0, 0});
        add("SKEL_Pelvis", "SKEL_ROOT", {0, 0, 0.01f});
        add("SKEL_Spine_Root", "SKEL_ROOT", {0, 0, 0.02f});
        for (const int side : {-1, 1}) {
            const std::string s = side < 0 ? "SKEL_L_" : "SKEL_R_";
            const auto x = static_cast<float>(side);
            add((s + "Thigh").c_str(), "SKEL_Pelvis", {0.10f * x, 0, -0.06f});
            add((s + "Calf").c_str(), (s + "Thigh").c_str(), {0.11f * x, 0.01f, -0.50f});
            add((s + "Foot").c_str(), (s + "Calf").c_str(), {0.12f * x, -0.02f, -0.92f});
            add((s + "Toe0").c_str(), (s + "Foot").c_str(), {0.13f * x, 0.13f, -0.99f});
        }
        add("SKEL_Spine0", "SKEL_Spine_Root", {0, -0.01f, 0.08f});
        add("SKEL_Spine1", "SKEL_Spine0", {0, -0.01f, 0.18f});
        add("SKEL_Spine2", "SKEL_Spine1", {0, -0.02f, 0.28f});
        add("SKEL_Spine3", "SKEL_Spine2", {0, -0.02f, 0.40f});
        for (const int side : {-1, 1}) {
            const std::string s = side < 0 ? "SKEL_L_" : "SKEL_R_";
            const auto x = static_cast<float>(side);
            add((s + "Clavicle").c_str(), "SKEL_Spine3", {0.02f * x, 0, 0.50f});
            add((s + "UpperArm").c_str(), (s + "Clavicle").c_str(), {0.18f * x, -0.02f, 0.50f});
            add((s + "Forearm").c_str(), (s + "UpperArm").c_str(), {0.38f * x, -0.02f, 0.31f});
            add((s + "Hand").c_str(), (s + "Forearm").c_str(), {0.56f * x, 0.01f, 0.13f});
            add((s + "Finger00").c_str(), (s + "Hand").c_str(), {0.60f * x, 0.03f, 0.08f});
        }
        add("SKEL_Neck0", "SKEL_Spine3", {0, -0.01f, 0.54f});
        add("SKEL_Neck1", "SKEL_Neck0", {0, 0, 0.60f});
        add("SKEL_Head", "SKEL_Neck1", {0, 0.01f, 0.65f});
        const size_t n = names.size();
        std::vector<Turn> world(n);
        frame.turn.resize(n);
        frame.at.resize(n);
        for (size_t i = 0; i < n; ++i) {
            // Any turn: nobody may count on the bones looking along the limbs.
            world[i] = i == 0 ? Turn{} : Round(Unit({1.0f + static_cast<float>(i % 3), static_cast<float>(i % 5), 2.0f}), 0.7 * static_cast<double>(i % 7));
            const int p = frame.parent[i];
            frame.turn[i] = p < 0 ? world[i] : body::Back(world[p]) * world[i];
            frame.at[i] = p < 0 ? placed_[i] : body::Back(world[p]) * (placed_[i] - placed_[p]);
            for (size_t k = 0; k < kBones; ++k) if (names[i] == kWanted[k].name) where[k] = static_cast<int>(i);
        }
    }
    int Bone(const std::string& name) const { for (size_t i = 0; i < names.size(); ++i) if (names[i] == name) return static_cast<int>(i); return -1; }

    /// Where every bone is, with what a movement says and the rest as it is at rest.
    std::vector<Spot> Put(const body::Shown& s) const {
        std::vector<Turn> world(names.size());
        std::vector<Spot> at(names.size());
        for (size_t i = 0; i < names.size(); ++i) {
            Turn q = frame.turn[i];
            Spot here = frame.at[i];
            for (const auto& j : s.joints) if (j.bone == i) q = j.turn;
            for (const auto& t : s.shifts) if (t.bone == i) here = t.at;
            const int p = frame.parent[i];
            world[i] = p < 0 ? q : world[p] * q;
            at[i] = p < 0 ? here : at[p] + world[p] * here;
        }
        return at;
    }

private:
    std::vector<Spot> placed_;
};

/// Writes a file: a person with straight arms, in centimetres, with the height in Y or in Z.
struct Film {
    struct J { std::string name; int parent; Spot at; };  // x right, y ahead, z up, in metres
    std::vector<J> all;
    bool tall = true;      // Y is up, and ahead is Z: what nearly everybody writes
    float size = 100;
    std::vector<std::vector<Turn>> frames;  // how each one is turned, under the one before, in our sides
    std::vector<Spot> hips;
    double step = 1.0 / 30;

    enum Names { Mixamo, Cmu, Blender };
    explicit Film(Names names = Mixamo) {
        const auto add = [&](std::string name, int parent, Spot at) { all.push_back({std::move(name), parent, at}); return static_cast<int>(all.size()) - 1; };
        const char* const lists[3][12] = {
            {"Hips", "Spine", "Spine1", "Neck", "Head", "%sShoulder", "%sArm", "%sForeArm", "%sHand", "%sUpLeg", "%sLeg", "%sFoot"},
            {"hip", "abdomen", "chest", "neck", "head", "%Collar", "%Shldr", "%ForeArm", "%Hand", "%Thigh", "%Shin", "%Foot"},
            {"pelvis", "spine", "chest", "neck", "head", "shoulder.%", "upper_arm.%", "forearm.%", "hand.%", "thigh.%", "shin.%", "foot.%"}};
        const auto named = [&](int k, int side) {
            std::string s = lists[names][k];
            const std::string mark = names == Mixamo ? (side < 0 ? "Left" : "Right") : names == Cmu ? (side < 0 ? "l" : "r") : (side < 0 ? "L" : "R");
            if (const size_t at = s.find(names == Mixamo ? "%s" : "%"); at != std::string::npos) s.replace(at, names == Mixamo ? 2 : 1, mark);
            return (names == Mixamo ? "mixamorig:" : "") + s;
        };
        const int hip = add(named(0, 0), -1, {0, 0, 1.0f});
        const int back = add(named(1, 0), hip, {0, 0, 1.12f});
        const int chest = add(named(2, 0), back, {0, 0, 1.30f});
        const int neck = add(named(3, 0), chest, {0, 0, 1.52f});
        add(named(4, 0), neck, {0, 0.02f, 1.62f});
        add("", 4, {0, 0.02f, 1.80f});
        for (const int side : {-1, 1}) {
            const auto x = static_cast<float>(side);
            const int collar = add(named(5, side), chest, {0.05f * x, 0, 1.46f});
            const int arm = add(named(6, side), collar, {0.18f * x, 0, 1.46f});
            const int fore = add(named(7, side), arm, {0.46f * x, 0, 1.46f});
            const int hand = add(named(8, side), fore, {0.72f * x, 0, 1.46f});
            add("", hand, {0.88f * x, 0, 1.46f});
        }
        for (const int side : {-1, 1}) {
            const auto x = static_cast<float>(side);
            const int thigh = add(named(9, side), hip, {0.10f * x, 0, 0.94f});
            const int calf = add(named(10, side), thigh, {0.10f * x, 0, 0.50f});
            const int foot = add(named(11, side), calf, {0.10f * x, 0, 0.08f});
            add("", foot, {0.10f * x, 0.16f, 0.0f});
        }
    }
    int Of(Part part, int side = 0) const { for (size_t i = 0; i < all.size(); ++i) { const Role r = detail::RoleOf(all[i].name); if (r.part == part && r.side == side) return static_cast<int>(i); } return -1; }
    size_t Add(Spot hip = {0, 0, 1.0f}) { frames.emplace_back(all.size()); hips.push_back(hip); return frames.size() - 1; }

    /// Where each joint is in one frame, in our sides.
    std::vector<Spot> Placed(size_t f) const {
        std::vector<Turn> world(all.size());
        std::vector<Spot> at(all.size());
        for (size_t i = 0; i < all.size(); ++i) {
            const int p = all[i].parent;
            world[i] = p < 0 ? frames[f][i] : world[p] * frames[f][i];
            at[i] = p < 0 ? hips[f] : at[p] + world[p] * (all[i].at - all[p].at);
        }
        return at;
    }
    std::string Text() const {
        std::string out = "HIERARCHY\n";
        const auto sides = [&](Spot s) { return tall ? Spot{-s.x, s.z, s.y} * size : s * size; };  // looking to +Z, the right hand is at -X
        const auto line = [&](int deep, const std::string& s) { out += std::string(static_cast<size_t>(deep), '\t') + s + "\n"; };
        const auto three = [](Spot s) { char t[96]; std::snprintf(t, sizeof(t), "%.6f %.6f %.6f", s.x, s.y, s.z); return std::string(t); };
        std::vector<int> order;
        const auto one = [&](const auto& self, int i, int deep) -> void {
            const J& j = all[i];
            line(deep, j.name.empty() ? "End Site" : (j.parent < 0 ? "ROOT " : "JOINT ") + j.name);
            line(deep, "{");
            line(deep + 1, "OFFSET " + three(j.parent < 0 ? Spot{} : sides(j.at - all[j.parent].at)));
            if (!j.name.empty()) { line(deep + 1, j.parent < 0 ? "CHANNELS 6 Xposition Yposition Zposition Zrotation Xrotation Yrotation" : "CHANNELS 3 Zrotation Xrotation Yrotation"); order.push_back(i); }
            for (size_t k = 0; k < all.size(); ++k) if (all[k].parent == i) self(self, static_cast<int>(k), deep + 1);
            line(deep, "}");
        };
        one(one, 0, 0);
        char t[96];
        std::snprintf(t, sizeof(t), "MOTION\nFrames: %zu\nFrame Time: %.6f\n", frames.size(), step);
        out += t;
        for (size_t f = 0; f < frames.size(); ++f) {
            for (const int i : order) {
                if (i == 0) out += three(sides(hips[f])) + " ";
                Turn q = frames[f][i];
                if (tall) { const Spot v = sides({q.x, q.y, q.z}) * (1 / size); q = {v.x, v.y, v.z, q.w}; }
                // q = Z * X * Y
                const Spot x = q * Spot{1, 0, 0}, y = q * Spot{0, 1, 0}, z = q * Spot{0, 0, 1};
                const double k = 57.29577951308232, rx = std::asin((std::max)(-1.0f, (std::min)(1.0f, y.z)));
                out += three({static_cast<float>(std::atan2(-y.x, y.y) * k), static_cast<float>(rx * k), static_cast<float>(std::atan2(-x.z, z.z) * k)}) + " ";
            }
            out += "\n";
        }
        return out;
    }
};

}  // namespace scarlett::motion
