// SPDX-License-Identifier: Apache-2.0
// The numbers of the bones. This game numbers a bone from its name (0x028D4C90 over 0x05523250): the usual hash of ELF files of the name in
// capitals, modulo 0xFE8F, plus 0x170. GTA V has other numbers for the same names, and the resources of FiveM are written with those, so they
// are turned into the ones of here. No number means one bone there and another one here, so there is nothing to guess.
#pragma once

#include <cstdint>
#include <iterator>
#include <string_view>

namespace scarlett::bones {

constexpr int32_t TagOf(std::string_view name) {
    uint32_t h = 0;
    for (const char c : name) {
        h = (h << 4) + static_cast<uint8_t>(c >= 'a' && c <= 'z' ? c - 32 : c);
        h = (h & 0x0FFFFFFFu) ^ ((h >> 24) & 0xF0u);
    }
    return static_cast<int32_t>(h % 0xFE8Fu + 0x170u);
}

constexpr int32_t kHead = TagOf("SKEL_Head");
static_assert(kHead == 21030);

struct Old { int32_t tag; std::string_view name, instead; };
/// The number in GTA V, the bone, and the one that takes its place if a body does not have it. In order.
constexpr Old kOld[] = {
    {1356, "SKEL_Head", ""}, {2108, "SKEL_L_Toe0", ""}, {2992, "MH_R_Elbow", "SKEL_R_Forearm"},
    {4082, "SKEL_L_Finger01", "SKEL_L_Hand"}, {4083, "SKEL_L_Finger02", "SKEL_L_Hand"},
    {4162, "SKEL_L_Finger31", "SKEL_L_Hand"}, {4163, "SKEL_L_Finger32", "SKEL_L_Hand"},
    {4178, "SKEL_L_Finger41", "SKEL_L_Hand"}, {4179, "SKEL_L_Finger42", "SKEL_L_Hand"},
    {4194, "SKEL_L_Finger11", "SKEL_L_Hand"}, {4195, "SKEL_L_Finger12", "SKEL_L_Hand"},
    {4210, "SKEL_L_Finger21", "SKEL_L_Hand"}, {4211, "SKEL_L_Finger22", "SKEL_L_Hand"},
    {4484, "RB_L_ArmRoll", "SKEL_L_UpperArm"}, {6286, "IK_R_Hand", "SKEL_R_Hand"}, {6442, "RB_R_ThighRoll", "SKEL_R_Thigh"},
    {10706, "SKEL_R_Clavicle", ""}, {11174, "SKEL_Head", ""}, {11816, "SKEL_Pelvis", ""}, {12844, "IK_Head", "SKEL_Head"},
    {14201, "SKEL_L_Foot", ""}, {16335, "MH_R_Knee", "SKEL_R_Calf"}, {17719, "SKEL_Head", ""}, {18905, "SKEL_L_Hand", ""},
    {19336, "SKEL_Head", ""}, {20178, "SKEL_Head", ""}, {20279, "SKEL_Head", ""}, {20623, "SKEL_Head", ""},
    {20781, "SKEL_R_Toe0", ""}, {21550, "SKEL_Head", ""}, {22711, "MH_L_Elbow", "SKEL_L_Forearm"}, {23553, "SKEL_Spine0", ""},
    {23639, "RB_L_ThighRoll", "SKEL_L_Thigh"}, {24806, "PH_R_Foot", "SKEL_R_Foot"}, {24816, "SKEL_Spine1", ""},
    {24817, "SKEL_Spine2", ""}, {24818, "SKEL_Spine4", "SKEL_Spine3"}, {25260, "SKEL_Head", ""},
    {26610, "SKEL_L_Finger00", "SKEL_L_Hand"}, {26611, "SKEL_L_Finger10", "SKEL_L_Hand"},
    {26612, "SKEL_L_Finger20", "SKEL_L_Hand"}, {26613, "SKEL_L_Finger30", "SKEL_L_Hand"},
    {26614, "SKEL_L_Finger40", "SKEL_L_Hand"}, {27474, "SKEL_Head", ""}, {28252, "SKEL_R_Forearm", ""},
    {28422, "PH_R_Hand", "SKEL_R_Hand"}, {29868, "SKEL_Head", ""}, {31086, "SKEL_Head", ""},
    {35502, "IK_R_Foot", "SKEL_R_Foot"}, {35731, "RB_Neck_1", "SKEL_Neck0"}, {36029, "IK_L_Hand", "SKEL_L_Hand"},
    {36864, "SKEL_R_Calf", ""}, {37114, "RB_R_ArmRoll", "SKEL_R_UpperArm"}, {37193, "SKEL_Head", ""},
    {39317, "SKEL_Neck0", "SKEL_Neck1"}, {40269, "SKEL_R_UpperArm", ""}, {43536, "SKEL_Head", ""},
    {43810, "RB_R_ForeArmRoll", "SKEL_R_Forearm"}, {45509, "SKEL_L_UpperArm", ""}, {45750, "SKEL_Head", ""},
    {46078, "MH_L_Knee", "SKEL_L_Calf"}, {46240, "SKEL_Head", ""}, {47419, "SKEL_Head", ""}, {47495, "SKEL_Head", ""},
    {49979, "SKEL_Head", ""}, {51826, "SKEL_R_Thigh", ""}, {52301, "SKEL_R_Foot", ""}, {57005, "SKEL_R_Hand", ""},
    {57597, "SKEL_Spine_Root", "SKEL_Spine0"}, {57717, "PH_L_Foot", "SKEL_L_Foot"}, {58271, "SKEL_L_Thigh", ""},
    {58331, "SKEL_Head", ""}, {58866, "SKEL_R_Finger00", "SKEL_R_Hand"}, {58867, "SKEL_R_Finger10", "SKEL_R_Hand"},
    {58868, "SKEL_R_Finger20", "SKEL_R_Hand"}, {58869, "SKEL_R_Finger30", "SKEL_R_Hand"},
    {58870, "SKEL_R_Finger40", "SKEL_R_Hand"}, {60309, "PH_L_Hand", "SKEL_L_Hand"},
    {61007, "RB_L_ForeArmRoll", "SKEL_L_Forearm"}, {61163, "SKEL_L_Forearm", ""}, {61839, "SKEL_Head", ""},
    {63931, "SKEL_L_Calf", ""}, {64112, "SKEL_R_Finger01", "SKEL_R_Hand"}, {64113, "SKEL_R_Finger02", "SKEL_R_Hand"},
    {64192, "SKEL_R_Finger31", "SKEL_R_Hand"}, {64193, "SKEL_R_Finger32", "SKEL_R_Hand"},
    {64208, "SKEL_R_Finger41", "SKEL_R_Hand"}, {64209, "SKEL_R_Finger42", "SKEL_R_Hand"},
    {64224, "SKEL_R_Finger11", "SKEL_R_Hand"}, {64225, "SKEL_R_Finger12", "SKEL_R_Hand"},
    {64240, "SKEL_R_Finger21", "SKEL_R_Hand"}, {64241, "SKEL_R_Finger22", "SKEL_R_Hand"}, {64729, "SKEL_L_Clavicle", ""},
    {65068, "SKEL_Head", ""}, {65245, "IK_L_Foot", "SKEL_L_Foot"},
};

constexpr const Old* OldOf(int32_t tag) {
    for (const Old& o : kOld) if (o.tag == tag) return &o;
    return nullptr;
}

/// The bone that a resource of FiveM means: first itself, then the one that takes its place. Zero when there is no other.
struct Meant { int32_t first = 0, then = 0; };
constexpr Meant FromGtaV(int32_t tag) {
    const Old* o = OldOf(tag);
    return o == nullptr ? Meant{tag, 0} : Meant{TagOf(o->name), o->instead.empty() ? 0 : TagOf(o->instead)};
}

/// The other way, for what this game answers. What GTA V does not know stays as it is.
constexpr int32_t ToGtaV(int32_t tag) {
    if (tag == kHead) return 31086;  // the parts of the face are the head too
    for (const Old& o : kOld) if (TagOf(o.name) == tag) return o.tag;
    for (const Old& o : kOld) if (!o.instead.empty() && TagOf(o.instead) == tag) return o.tag;
    return tag;
}

}  // namespace scarlett::bones
