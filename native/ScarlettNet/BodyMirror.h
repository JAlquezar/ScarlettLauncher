// SPDX-License-Identifier: Apache-2.0
// Whether the arms of a copy come out of the game as they were put. A weapon, or anything else of this game that moves them after
// the posture of their player, shows here with the name of the bone: from outside it is only an arm that looks strange.
#pragma once

#include "BodyRig.h"
#include "BoneTags.h"
#include "GameCalls.h"

#include <cstdio>
#include <string>

namespace scarlett::body {

/// Of one copy. Everything in the thread of the scripts.
class Mirror {
public:
    static constexpr double kEveryMs = 250;
    static constexpr float kTurned = 0.17f, kMoved = 0.015f;  // ten degrees, and a centimetre and a half
    static constexpr double kStill = 0.4;                     // metres a second: of somebody who runs the last frame says nothing

    /// What came out of the posture before, and what is put now.
    void Step(uintptr_t base, abi::NativeHandle ped, uintptr_t skeleton, const Shown& s, double nowMs) {
        if (skeleton != skeleton_) Know(base, ped, skeleton);
        if (puts_ >= 2 && nowMs >= nextMs_) { nextMs_ = nowMs + kEveryMs; Look(); }
        puts_ = s.weight >= 1.0f && std::hypot(s.vx, s.vy) < kStill ? puts_ + 1 : 0;
        now_ ^= 1;
        for (One& o : ones_) {
            Put& p = o.put[now_];
            p = Put{};
            if (o.bone < 0) continue;
            const auto j = std::lower_bound(s.joints.begin(), s.joints.end(), o.bone, [](const Joint& l, int b) { return l.bone < b; });
            if (j == s.joints.end() || j->bone != o.bone) continue;
            p.any = true;
            p.turn = j->turn;
            for (const Shift& t : s.shifts) if (t.bone == o.bone) { p.out = true; p.at = t.at; }
        }
    }

    /// For the log: what was seen since the last time, or nothing.
    std::string Told() {
        if (looks_ == 0) return {};
        char t[120];
        std::snprintf(t, sizeof(t), "arms looked at %u times", looks_);
        std::string all = t;
        bool good = true;
        for (size_t i = 0; i < kNamed; ++i) {
            One& o = ones_[i];
            if (o.off != 0) {
                std::snprintf(t, sizeof(t), "%s %s %u off, %.0f deg, %.0f mm", good ? ":" : ",", kBones[i].name, o.off, o.turned * 57.29578, o.moved * 1000.0);
                all += t;
                good = false;
            }
            o.off = 0;
            o.turned = o.moved = 0;
        }
        looks_ = 0;
        return good ? all + ", as they were put" : all;
    }

private:
    struct Named { const char* name; int32_t tag; };
    static constexpr Named kBones[] = {
        {"L_Clavicle", bones::TagOf("SKEL_L_Clavicle")}, {"L_UpperArm", bones::TagOf("SKEL_L_UpperArm")}, {"L_Forearm", bones::TagOf("SKEL_L_Forearm")}, {"L_Hand", bones::TagOf("SKEL_L_Hand")},
        {"R_Clavicle", bones::TagOf("SKEL_R_Clavicle")}, {"R_UpperArm", bones::TagOf("SKEL_R_UpperArm")}, {"R_Forearm", bones::TagOf("SKEL_R_Forearm")}, {"R_Hand", bones::TagOf("SKEL_R_Hand")},
        {"Spine3", bones::TagOf("SKEL_Spine3")}, {"Head", bones::TagOf("SKEL_Head")},
    };
    static constexpr size_t kNamed = std::size(kBones);
    struct Put { bool any = false, out = false; Turn turn; Spot at; };
    struct One { int bone = -1; Put put[2]; uint32_t off = 0; float turned = 0, moved = 0; };

    void Know(uintptr_t base, abi::NativeHandle ped, uintptr_t skeleton) {
        skeleton_ = skeleton;
        puts_ = 0;
        for (size_t i = 0; i < kNamed; ++i) {
            const int32_t at = game::GetPedBoneIndex(base, ped, kBones[i].tag);
            ones_[i].bone = at > 0 && at < kMostBones ? at : -1;
        }
    }
    void Look() {
        static Body body;
        if (rig::ReadBody(skeleton_, body) != 1) return;
        ++looks_;
        for (One& o : ones_) {
            if (o.bone < 0 || o.bone >= body.bones) continue;
            // The game may have drawn the last one or still the one before.
            float turned = 9, moved = 9;
            for (const Put& p : o.put) {
                if (!p.any) continue;
                turned = (std::min)(turned, Angle(p.turn, body.turn[o.bone]));
                moved = (std::min)(moved, Apart(p.out ? p.at : body.rest[o.bone], body.at[o.bone]));
            }
            if (turned == 9 || (turned <= kTurned && moved <= kMoved)) continue;
            ++o.off;
            o.turned = (std::max)(o.turned, turned);
            o.moved = (std::max)(o.moved, moved);
        }
    }

    uintptr_t skeleton_ = 0;
    int puts_ = 0, now_ = 0;
    double nextMs_ = 0;
    uint32_t looks_ = 0;
    One ones_[kNamed];
};

}  // namespace scarlett::body
