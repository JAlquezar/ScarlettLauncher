// SPDX-License-Identifier: Apache-2.0
// How the body of a vehicle is bent. The game can keep the whole condition of a vehicle and give it to another one; what it keeps
// is read here, and to bend a copy its points are changed for those of the original before giving it back. The game checks by
// itself that they fit the model. Build 1.0.2.1.
#pragma once

#include "GameReads.h"

namespace scarlett::game {

/// Plain memory, large: the caller keeps one.
struct Bodywork {
    static constexpr uint32_t kPoints = 2048, kGroups = 256, kLoose = 64;
    uint32_t points = 0, groups = 0, loose = 0;
    float at[kPoints][4]{};               // meters from the centre of the vehicle; the fourth repeats the first
    uint16_t group[kGroups]{};            // which groups of the model
    uint32_t part[kLoose]{};              // names of the parts that came off
};

#ifdef SCARLETT_FAKE_GAME

inline bool ReadBodywork(uintptr_t base, abi::NativeHandle veh, Bodywork& out) {
    const abi::Ent* e = abi::E(base, veh);
    if (e == nullptr || !e->vehicle) return false;
    out.points = static_cast<uint32_t>(e->bent.size());
    out.groups = out.points != 0 ? 1u : 0u;
    out.group[0] = 3;
    for (uint32_t i = 0; i < out.points; ++i) for (int k = 0; k < 4; ++k) out.at[i][k] = e->bent[i][k == 3 ? 0 : k];
    out.loose = static_cast<uint32_t>(e->loose.size());
    std::copy(e->loose.begin(), e->loose.end(), out.part);
    return true;
}
inline bool WriteBodywork(uintptr_t base, abi::NativeHandle veh, Bodywork& in) {
    abi::Ent* e = abi::E(base, veh);
    if (e == nullptr || !e->vehicle) return false;
    e->bent.clear();
    for (uint32_t i = 0; i < in.points; ++i) e->bent.push_back({in.at[i][0], in.at[i][1], in.at[i][2]});
    for (uint32_t i = 0; i < in.loose; ++i) if (std::find(e->loose.begin(), e->loose.end(), in.part[i]) == e->loose.end()) e->loose.push_back(in.part[i]);
    abi::W(base).Note("Bent", veh.lo);
    return true;
}

#else

namespace detail {
/// Looks for a kept condition by its number. It says where the list of all of them is.
constexpr uintptr_t kConditionOf = 0x024EF550;
constexpr uint32_t kMaxConditions = 4096;
constexpr uint64_t kOnlyShape = 0x100000004ull;

inline Part& Shapes() { static Part p; return p; }

inline bool CheckShapes(uintptr_t base) {
    static constexpr uint8_t a[] = {0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x8B, 0x05};
    static constexpr uint8_t b[] = {0x48, 0x85, 0xC0, 0x74, 0x20, 0x4C, 0x8B, 0x15};
    static constexpr uint8_t c[] = {0x48, 0xC1, 0xE0, 0x03, 0x45, 0x31, 0xDB, 0x4B, 0x8B, 0x34, 0x1A, 0x39, 0x56, 0x10};
    return abi::MatchesPrologue(base, kConditionOf, a, sizeof(a)) && abi::MatchesPrologue(base, kConditionOf + 13, b, sizeof(b)) &&
           abi::MatchesPrologue(base, kConditionOf + 25, c, sizeof(c));
}

struct Condition {                         // only the fields that are used
    uint64_t has;                          // which of the others count
    uint8_t x08[8];
    uint32_t id;
    uint8_t x14[0x5C];
    uint32_t pointRoom, pointCount; float (*points)[4];
    uint32_t groupRoom, groupCount; uint16_t* groups;
    uint8_t x90[0x10];
    uint32_t partRoom, partCount; uint32_t* parts;
};
static_assert(offsetof(Condition, id) == 0x10 && offsetof(Condition, pointCount) == 0x74 && offsetof(Condition, points) == 0x78 &&
              offsetof(Condition, groupCount) == 0x84 && offsetof(Condition, groups) == 0x88 && offsetof(Condition, partCount) == 0xA4 && offsetof(Condition, parts) == 0xA8);

inline Condition* FindCondition(uintptr_t base, uint32_t id) noexcept {
    __try {
        const uintptr_t f = base + kConditionOf;
        const uint32_t count = *reinterpret_cast<const uint32_t*>(f + 13 + *reinterpret_cast<const int32_t*>(f + 9));
        Condition* const* list = *reinterpret_cast<Condition* const* const*>(f + 25 + *reinterpret_cast<const int32_t*>(f + 21));
        if (id == 0 || list == nullptr || count > kMaxConditions) return nullptr;
        for (uint32_t i = 0; i < count; ++i) if (list[i] != nullptr && list[i]->id == id) return list[i];
        return nullptr;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return nullptr; }
}

inline bool CopyShape(const Condition* c, Bodywork& out) noexcept {
    __try {
        if (c->pointCount > Bodywork::kPoints || c->groupCount > Bodywork::kGroups || c->partCount > Bodywork::kLoose) return false;
        out.points = c->pointCount; out.groups = c->groupCount; out.loose = c->partCount;
        if (out.points != 0) std::memcpy(out.at, c->points, out.points * sizeof(out.at[0]));
        if (out.groups != 0) std::memcpy(out.group, c->groups, out.groups * sizeof(out.group[0]));
        if (out.loose != 0) std::memcpy(out.part, c->parts, out.loose * sizeof(out.part[0]));
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

/// Puts ours in the place of what it kept, or the other way round. What was there goes to `was`.
inline bool Exchange(Condition* c, const Condition& put, Condition* was) noexcept {
    __try {
        if (was != nullptr) std::memcpy(was, c, sizeof(Condition));
        c->has = put.has;
        c->pointRoom = put.pointRoom; c->pointCount = put.pointCount; c->points = put.points;
        c->groupRoom = put.groupRoom; c->groupCount = put.groupCount; c->groups = put.groups;
        c->partRoom = put.partRoom; c->partCount = put.partCount; c->parts = put.parts;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
}  // namespace detail

inline bool ReadBodywork(uintptr_t base, abi::NativeHandle veh, Bodywork& out) {
    if (!veh.IsValid() || !detail::Good(detail::Shapes(), &detail::CheckShapes, base)) return false;
    const uint32_t id = TakeVehicleCondition(base, veh);
    if (id == 0) return false;
    const detail::Condition* c = detail::FindCondition(base, id);
    const bool ok = c != nullptr && detail::CopyShape(c, out);
    DropVehicleCondition(base, static_cast<int32_t>(id));
    return ok;
}

/// The parts that came off come off here too. What is still on the original does not come back: that takes a repair first.
inline bool WriteBodywork(uintptr_t base, abi::NativeHandle veh, Bodywork& in) {
    if (!veh.IsValid() || in.points == 0 || !detail::Good(detail::Shapes(), &detail::CheckShapes, base)) return false;
    const uint32_t id = TakeVehicleCondition(base, veh);
    if (id == 0) return false;
    bool ok = false;
    if (detail::Condition* c = detail::FindCondition(base, id)) {
        detail::Condition ours{}, was{};
        ours.has = detail::kOnlyShape;
        ours.pointRoom = ours.pointCount = in.points; ours.points = in.at;
        ours.groupRoom = ours.groupCount = in.groups; ours.groups = in.group;
        ours.partRoom = ours.partCount = in.loose; ours.parts = in.part;
        if (detail::Exchange(c, ours, &was)) {
            ok = PutVehicleCondition(base, veh, static_cast<int32_t>(id), false);
            // Its own memory goes back before the game frees it. If that fails nothing of this is used again.
            if (!detail::Exchange(c, was, nullptr)) { detail::Shapes().state.store(-1); return false; }
        }
    }
    DropVehicleCondition(base, static_cast<int32_t>(id));
    return ok;
}

#endif

}  // namespace scarlett::game
