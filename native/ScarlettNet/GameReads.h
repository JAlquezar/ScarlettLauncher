// SPDX-License-Identifier: Apache-2.0
// Things of the game that no native tells: which objects are near and broken, the lights that a driver has on and the blow that
// somebody is giving. They only read, except for the reference of an object. Every function of the game is recognized by its
// first bytes before the first call. Build 1.0.2.1.
#pragma once

#include "GameCalls.h"

namespace scarlett::game {

/// What TASK_SHOOT_WITH_WEAPON reads (0x044DBE60), field by field and in its place.
struct alignas(16) WeaponOrder {
    uint32_t mode = 0;               // 0 raises the weapon and holds it there, 1 fires
    uint32_t somebody[4]{};          // instead of a point
    uint32_t a = 0, b[2]{};
    float from[4]{}, at[4]{};
    int32_t ms = -1;                 // until it is told something else
    uint32_t pattern = 0;
    uint8_t flags[8]{};
    float rate = 1.0f;
    uint32_t d = 0, e = 0, f = 1, g = 0, h = 0, rest[2]{};
};
static_assert(offsetof(WeaponOrder, from) == 0x20 && offsetof(WeaponOrder, at) == 0x30 && offsetof(WeaponOrder, ms) == 0x40 && offsetof(WeaponOrder, flags) == 0x48 &&
              offsetof(WeaponOrder, rate) == 0x50 && offsetof(WeaponOrder, f) == 0x5C && offsetof(WeaponOrder, h) == 0x64 && sizeof(WeaponOrder) == 0x70);

/// Raises the weapon towards a point and keeps it there. Until 2026-12-25 this was asked with 0x40B49B1BA7BD7DB7, that is to flee
/// from the point: it ends in the same place as TASK_FLEE_PED (0x05B4DBC0).
inline void AimAt(uintptr_t base, abi::NativeHandle ped, const abi::Vec3& at) {
    if (!ped.IsValid()) return;
    WeaponOrder order;
    order.at[0] = at.x; order.at[1] = at.y; order.at[2] = at.z;
    TaskShootWithWeapon(base, ped, &order);
}

/// The task of whoever has a weapon up.
constexpr int32_t kGunTask = 0x152;
inline bool HoldsItUp(uintptr_t base, abi::NativeHandle ped) { return GetIsTaskActive(base, ped, kGunTask); }

/// Only a body that already aims obeys the order to fire (0x044E7950 looks for its task and, without it, goes away). Whoever does
/// not is told to aim, and this gives false: ask again in a moment.
inline bool FireAt(uintptr_t base, abi::NativeHandle ped, const abi::Vec3& at, int32_t ms, uint32_t pattern) {
    if (!HoldsItUp(base, ped)) { AimAt(base, ped, at); return false; }
    abi::TaskForceShootAtCoord(base, ped, at, ms, pattern, true);
    return true;
}

/// Walks with the weapon towards a point. The one that was used until 2026-12-25 (0xE14CCE035AAAB87F) aims at the enemies that it
/// finds around that point, and copies have none.
inline void WalkAndAim(uintptr_t base, abi::NativeHandle ped, const abi::Vec3& to, const abi::Vec3& at, float blend, bool fire, uint32_t pattern) {
    if (ped.IsValid()) TaskGoWhileAimingAt(base, ped, to, at, blend, 0.5f, 0, fire ? 0x40 : 0, fire ? pattern : 0u, abi::NativeHandle{});
}

/// Each game keeps its own trains and its own animals. A train follows its rails by itself, and the copy of one is only its first
/// carriage, pushed along; an animal has no clothes, no seat and no weapon to copy. A question that the game cannot answer says no.
inline bool IsTrain(uintptr_t base, uint64_t model) { return model != 0 && IsThisModelATrain(base, model); }
inline bool IsAnimal(uintptr_t base, abi::NativeHandle ped) { return ped.IsValid() && !game::IsPedHuman(base, ped) && StateOf(Fn::IsPedHuman).load(std::memory_order_relaxed) < 2; }

/// Where an entity is, as the game keeps it in +0x70: inside a square of 32 m, and in +0x7C the number of that square.
inline abi::Vec3 PlaceOf(const void* entity) {
    const auto* at = static_cast<const uint8_t*>(entity) + 0x70;
    float in[3];
    int16_t square[2];
    std::memcpy(in, at, sizeof(in));
    std::memcpy(square, at + 0x0C, sizeof(square));
    abi::Vec3 v{};
    v.x = in[0] + 32.0f * square[0]; v.y = in[1] + 32.0f * square[1]; v.z = in[2];
    return v;
}

struct ObjectSeen { abi::NativeHandle handle{}; uint64_t key = 0; float x = 0, y = 0, z = 0; bool broken = false; };

/// The blow that a body is giving, or taking.
struct Melee {
    uint32_t action = 0, set = 0;  // which one, and the animations that it comes from
    bool taken = false;            // it is how the body takes the blow of somebody else
    bool plays = false;            // its animation is running: before that the game only looks for it
};

constexpr uint32_t kMarkLeft = 0xE91D4563u, kMarkRight = 0xF9C8D7FCu, kMarkHighBeam = 0xE3A0BAC9u, kMarkLow = 0xC6A2C4F2u,
                   kMarkHazard = 0x45497C0Du, kMarkInDark = 0x3EDD8F5Cu;  // the last one: the engine is on and it is not day

#ifdef SCARLETT_FAKE_GAME

inline int ObjectsNear(uintptr_t base, const abi::Vec3& c, float radius, bool onlyBroken, ObjectSeen* out, int max) {
    int n = 0;
    for (const auto& kv : abi::W(base).ents) {
        const abi::Ent& e = kv.second;
        if (!e.object || (onlyBroken && !e.broken) || n >= max) continue;
        if (std::hypot(e.x - c.x, e.y - c.y) <= radius) out[n++] = ObjectSeen{abi::H(kv.first), kv.first, e.x, e.y, e.z, e.broken};
    }
    return n;
}
inline int ObjectsAround(uintptr_t base, const abi::Vec3& c, float radius, ObjectSeen* out, int max) { return ObjectsNear(base, c, radius, false, out, max); }
inline bool VehicleMark(uintptr_t base, abi::NativeHandle veh, uint32_t mark) { const abi::Ent* e = abi::E(base, veh); return e && (e->marks.count(mark) != 0 || (mark == kMarkLow && e->lights == 2 && e->engineOn)); }
inline Melee MeleeNow(uintptr_t base, abi::NativeHandle ped) {
    const abi::Ent* e = abi::E(base, ped);
    return e ? Melee{e->blow, e->blow != 0 ? e->blowSet : 0u, e->blowTaken, e->blow != 0} : Melee{};
}
inline Melee LendMelee(uintptr_t base, abi::NativeHandle ped, uint32_t action, uint32_t set, uint32_t before) {
    abi::Ent* e = abi::E(base, ped);
    const abi::World& w = abi::W(base);
    if (!e || w.outOfReach || e->nextBlow == 0 || w.now < e->blowFrom || w.now >= e->blowFrom + 0.5) return Melee{};
    if (set != 0 && e->nextBlow == action && (e->lentSet == 0 || e->lentSet == before)) e->lentSet = set;
    return Melee{e->nextBlow, e->lentSet, false, !w.setsMissing || e->lentSet != 0};
}

#else

namespace detail {
constexpr uintptr_t kObjectPool = 0x0ABBE7E0, kVehicleObject = 0x00D35050, kVehicleStore = 0x04E9DBE0, kStoreMark = 0x0006BD00,
                    kReferences = 0x098F84A0, kPedTasks = 0x04DA10F0, kMeleeTask = 0x052F0240, kMeleeClass = 0x066605F0;

/// 0 not looked at yet, 1 good, -1 another build or it failed once.
struct Part { std::atomic<int> state{0}; };
inline Part& Objects() { static Part p; return p; }
inline Part& Marks() { static Part p; return p; }
inline Part& Blows() { static Part p; return p; }

inline bool Good(Part& p, bool (*check)(uintptr_t), uintptr_t base) {
    int s = p.state.load(std::memory_order_relaxed);
    if (s == 0) p.state.store(s = check(base) ? 1 : -1, std::memory_order_relaxed);
    return s > 0;
}

inline bool CheckObjects(uintptr_t base) {
    static constexpr uint8_t place[] = {0xC5, 0xF8, 0x28, 0x40, 0x70}, square[] = {0xC5, 0xF9, 0x6F, 0x01, 0xC5, 0xF9, 0x69, 0xC8, 0xC5, 0xF1, 0x72, 0xE1, 0x10},
                             list[] = {0x48, 0x8B, 0x0D, 0x67, 0xC9, 0xBB, 0x08}, free[] = {0x48, 0x8B, 0x41, 0x20, 0x3D, 0xFE, 0xFF, 0xFF, 0x00}, used[] = {0xF0, 0xFF, 0x41, 0x10};
    return abi::VerifySpatialEnumPrologues(base) && abi::MatchesPrologue(base, 0x003501D6, place, sizeof(place)) && abi::MatchesPrologue(base, 0x04DC3790, square, sizeof(square)) &&
           abi::MatchesPrologue(base, 0x00D3BB32, list, sizeof(list)) && abi::MatchesPrologue(base, 0x00D3BB43, free, sizeof(free)) && abi::MatchesPrologue(base, 0x00D3BB77, used, sizeof(used));
}
/// The references to things without one come from a list that does not grow, and the game stops when it is full. A quarter of it is left alone.
inline bool RoomForReferences(uintptr_t base) {
    const uintptr_t list = *reinterpret_cast<const uintptr_t*>(base + kReferences);
    if (list < 0x10000) return false;
    const uint32_t most = *reinterpret_cast<const uint32_t*>(list + 0x0C), used = *reinterpret_cast<const uint32_t*>(list + 0x10);
    return most > 0 && most < 0x00FFFFFE && used < most - most / 4;
}

inline bool CheckMarks(uintptr_t base) {
    static constexpr uint8_t a[] = {0x56, 0x48, 0x83, 0xEC, 0x20, 0xE8, 0x76, 0x22, 0x70, 0xFF, 0x48, 0x85, 0xC0, 0x74, 0x1E, 0x48};
    static constexpr uint8_t b[] = {0x89, 0xC8, 0x25, 0x00, 0x00, 0x3E, 0x00, 0x3D, 0x00, 0x00, 0x04, 0x00, 0x75, 0x3A, 0x81, 0xE1};
    static constexpr uint8_t c[] = {0x56, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x89, 0xCE, 0x89, 0xD1, 0xE8, 0xD1, 0x01, 0x00, 0x00, 0x83};
    return abi::MatchesPrologue(base, kVehicleObject, a, sizeof(a)) && abi::MatchesPrologue(base, kVehicleStore, b, sizeof(b)) &&
           abi::MatchesPrologue(base, kStoreMark, c, sizeof(c));
}
inline bool CheckBlows(uintptr_t base) {
    static constexpr uint8_t a[] = {0x89, 0xC8, 0x25, 0x00, 0x00, 0x3E, 0x00, 0x3D, 0x00, 0x00, 0x06, 0x00, 0x75, 0x3A, 0x81, 0xE1};
    static constexpr uint8_t b[] = {0xBA, 0x8B, 0x00, 0x00, 0x00, 0xE9, 0xF6, 0xE7, 0xC4, 0xFF};
    static constexpr uint8_t c[] = {0x56, 0x48, 0x83, 0xEC, 0x20, 0xE8, 0x86, 0x8F, 0x1C, 0xFB, 0x48, 0x85, 0xC0, 0x74, 0x1E, 0x48};
    return abi::MatchesPrologue(base, kPedTasks, a, sizeof(a)) && abi::MatchesPrologue(base, kMeleeTask, b, sizeof(b)) &&
           abi::MatchesPrologue(base, abi::kRvaPedResolve, c, sizeof(c));
}

inline int ReadObjects(uintptr_t base, float cx, float cy, float cz, float radius, bool onlyBroken, ObjectSeen* out, int max, bool refers = true) noexcept {
    __try {
        const uintptr_t pool = *reinterpret_cast<const uintptr_t*>(base + kObjectPool);
        if (pool < 0x10000) return 0;
        const uintptr_t items = *reinterpret_cast<const uintptr_t*>(pool);
        const uint32_t size = *reinterpret_cast<const uint32_t*>(pool + 0x08), slots = *reinterpret_cast<const uint32_t*>(pool + 0x0C);
        const uint32_t* used = *reinterpret_cast<const uint32_t* const*>(pool + 0x28);
        const uint32_t mask = *reinterpret_cast<const uint32_t*>(pool + 0x30);
        if (items < 0x10000 || reinterpret_cast<uintptr_t>(used) < 0x10000 || mask == 0 || size < 0x100 || size > 0x4000 || slots == 0 || slots > 32768) return -1;
        if (refers && !RoomForReferences(base)) return 0;
        auto lock = reinterpret_cast<void(__fastcall*)(void*)>(base + abi::kRvaScriptMutexLock);
        auto unlock = reinterpret_cast<void(__fastcall*)(void*)>(base + abi::kRvaScriptMutexUnlock);
        auto refer = reinterpret_cast<void(__fastcall*)(uintptr_t, abi::NativeHandle*, int32_t)>(base + abi::kRvaCreatePedHandle);
        void* gate = reinterpret_cast<void*>(base + abi::kRvaScriptEntityMutex);
        int n = 0;
        lock(gate);
        __try {
            for (uint32_t i = 0; i < slots && n < max; ++i) {
                if ((used[i] & mask) != mask) continue;
                const uintptr_t e = items + static_cast<uintptr_t>(i) * size;
                if (*reinterpret_cast<const uint8_t*>(e + 0x30) != 4) continue;
                const bool broken = (*reinterpret_cast<const uint32_t*>(e + 0xB0) & 2u) != 0;
                if (onlyBroken && !broken) continue;
                const abi::Vec3 at = PlaceOf(reinterpret_cast<const void*>(e));
                const float dx = at.x - cx, dy = at.y - cy, dz = at.z - cz;
                if (!(dx * dx + dy * dy + dz * dz <= radius * radius)) continue;
                // A reference only for the few that are going to be used.
                alignas(16) abi::NativeHandle h{};
                if (refers) refer(e, &h, 2);
                if (refers && !h.IsValid()) continue;
                out[n].handle = h;
                out[n].key = static_cast<uint64_t>(e) ^ (static_cast<uint64_t>(used[i]) << 48);
                out[n].x = at.x; out[n].y = at.y; out[n].z = at.z;
                out[n].broken = broken;
                ++n;
            }
        } __finally { unlock(gate); }
        return n;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}

inline int ReadMark(uintptr_t base, abi::NativeHandle veh, uint32_t mark) noexcept {
    alignas(16) abi::NativeHandle h = veh;
    __try {
        const uintptr_t v = reinterpret_cast<uintptr_t(__fastcall*)(const abi::NativeHandle*)>(base + kVehicleObject)(&h);
        if (v == 0) return 0;
        const uintptr_t store = reinterpret_cast<uintptr_t(__fastcall*)(uint32_t)>(base + kVehicleStore)(*reinterpret_cast<const uint32_t*>(v + 0x9C));
        return store != 0 && reinterpret_cast<bool(__fastcall*)(uintptr_t, uint32_t)>(base + kStoreMark)(store, mark) ? 1 : 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}

/// The path that IS_PED_PERFORMING_MELEE_ACTION follows, up to the task of the blow: its state is in the bits 18 to 24 of +0xD0
/// (2 looks for the animation, 3 plays it), the set of animations in +0x500 and the animation itself in +0x188.
/// @param lend set for a body that did not find one, and `before` the one that it was lent earlier. With 0 it only reads.
inline int ReadMelee(uintptr_t base, abi::NativeHandle ped, Melee* out, uint32_t action, uint32_t lend, uint32_t before) noexcept {
    alignas(16) abi::NativeHandle h = ped;
    __try {
        const uintptr_t p = reinterpret_cast<uintptr_t(__fastcall*)(const abi::NativeHandle*)>(base + abi::kRvaPedResolve)(&h);
        if (p == 0) return 0;
        const uintptr_t tasks = reinterpret_cast<uintptr_t(__fastcall*)(uint32_t)>(base + kPedTasks)(*reinterpret_cast<const uint32_t*>(p + 0x9C));
        const uintptr_t manager = tasks != 0 ? *reinterpret_cast<const uintptr_t*>(tasks + 0x650) : 0;
        const uintptr_t task = manager != 0 ? reinterpret_cast<uintptr_t(__fastcall*)(uintptr_t)>(base + kMeleeTask)(manager) : 0;
        const uintptr_t blow = task != 0 ? *reinterpret_cast<const uintptr_t*>(task + 0x128) : 0;
        if (blow == 0) return 0;
        out->action = *reinterpret_cast<const uint32_t*>(blow + 0x10);
        out->taken = (*reinterpret_cast<const uint8_t*>(blow + 0x7D) & 1) != 0;
        if (*reinterpret_cast<const uintptr_t*>(task) != base + kMeleeClass) return 0;
        uint32_t* set = reinterpret_cast<uint32_t*>(task + 0x500);
        const uint32_t state = *reinterpret_cast<const uint32_t*>(task + 0xD0) >> 18 & 0x7F;
        out->plays = state >= 3;
        if (lend != 0 && out->action == action && state <= 2 && (*set == 0 || *set == before) && *reinterpret_cast<const uintptr_t*>(task + 0x188) == 0) *set = lend;
        out->set = *set;
        return 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
}  // namespace detail

inline int ObjectsNear(uintptr_t base, const abi::Vec3& c, float radius, bool onlyBroken, ObjectSeen* out, int max) {
    if (!detail::Good(detail::Objects(), &detail::CheckObjects, base)) return 0;
    const int n = detail::ReadObjects(base, c.x, c.y, c.z, radius, onlyBroken, out, max);
    if (n < 0) detail::Objects().state.store(-1);
    return n < 0 ? 0 : n;
}
inline bool VehicleMark(uintptr_t base, abi::NativeHandle veh, uint32_t mark) {
    if (!veh.IsValid() || !detail::Good(detail::Marks(), &detail::CheckMarks, base)) return false;
    const int r = detail::ReadMark(base, veh, mark);
    if (r < 0) detail::Marks().state.store(-1);
    return r > 0;
}
/// A body that the plugin told to give a blow may not have its animations: the game waits a second for them and nothing is seen.
/// With the set of whoever gave the real one it finds them.
inline Melee LendMelee(uintptr_t base, abi::NativeHandle ped, uint32_t action, uint32_t set, uint32_t before) {
    Melee m;
    if (!ped.IsValid() || !detail::Good(detail::Blows(), &detail::CheckBlows, base)) return m;
    if (detail::ReadMelee(base, ped, &m, action, set, before) < 0) { detail::Blows().state.store(-1); return Melee{}; }
    return m;
}
inline Melee MeleeNow(uintptr_t base, abi::NativeHandle ped) { return LendMelee(base, ped, 0, 0, 0); }
/// Only where they are, without a reference to each one: this may be asked many times each second.
inline int ObjectsAround(uintptr_t base, const abi::Vec3& c, float radius, ObjectSeen* out, int max) {
    if (!detail::Good(detail::Objects(), &detail::CheckObjects, base)) return 0;
    const int n = detail::ReadObjects(base, c.x, c.y, c.z, radius, false, out, max, false);
    if (n < 0) detail::Objects().state.store(-1);
    return n < 0 ? 0 : n;
}
namespace detail { inline Part& Shapes(); }
/// For the log: which of them is not available, once.
inline const char* TakeMissing() {
    static bool told[4]{};
    const std::pair<const char*, detail::Part*> all[] = {{"broken objects", &detail::Objects()}, {"lights", &detail::Marks()}, {"blows", &detail::Blows()}, {"dents", &detail::Shapes()}};
    for (int i = 0; i < 4; ++i) if (all[i].second->state.load() < 0 && !told[i]) { told[i] = true; return all[i].first; }
    return nullptr;
}

#endif
#ifdef SCARLETT_FAKE_GAME
inline const char* TakeMissing() { return nullptr; }
#endif

}  // namespace scarlett::game
