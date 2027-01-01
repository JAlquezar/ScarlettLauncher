// SPDX-License-Identifier: Apache-2.0
// How a copy of a registered entity is moved and dressed inside the game.
#pragma once

#include "EntityRules.h"
#include "EntityTouch.h"
#include "CarControls.h"
#include "Craft.h"
#ifdef SCARLETT_FAKE_GAME
#include "fake_game.h"  // the same natives over a small invented world: interop_world.cpp
#else
#include "GameAbi.h"
#include "GameBackend.h"
#include "RemotePeerTypes.h"
#endif
#include "CarHealth.h"
#include "CarLights.h"
#include "GameCalls.h"
#include "PedLook.h"
#include "SyncTraceLog.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <string>
#include <vector>

namespace scarlett::ent {

using NativeHandle = scarlett::abi::NativeHandle;
namespace abi = scarlett::abi;

constexpr uint32_t kFlagDead = 1u << 16;
constexpr uint32_t kFlagCop = 1u << 17;
constexpr uint32_t kFlagFleeing = 1u << 19;

constexpr float kDegrees = 57.2957795f;
inline float Radians(double degrees) { return static_cast<float>(degrees) / kDegrees; }
inline float F(double v) { return static_cast<float>(v); }
inline float Limit(float v, float limit) { return (std::max)(-limit, (std::min)(limit, v)); }

/// What this game holds for one registered entity.
struct Body {
    NativeHandle handle{};
    bool created = false;       // made by us, so it is ours to delete
    ULONGLONG createdMs = 0;
    bool replacing = false;     // a new one is on its way because this one does not obey
    int replaced = 0;
    CreateRetry retry;
    ULONGLONG modelAskedMs = 0;
    MotionWatch watch;
    FarCarry carry;
    Bump bump;                  // against the car of this player
    FloorWatch floor;
    PlaceWait wait;
    bool yields = false;        // it stopped for somebody on foot
    bool placed = false;
    ULONGLONG inheritedMs = 0, handsOffUntilMs = 0, lastPushMs = 0, lastSnapLogMs = 0;
    ULONGLONG sampledMs = 0, detailsMs = 0;
    // Somebody else's character that is ours now. It gets something to do, and is left alone while it does it.
    ULONGLONG sentMs = 0, wentMs = 0;
    int sent = 0;
    // Vehicles
    bool stateApplied = false;
    uint32_t appliedFlags = 0;
    ULONGLONG stateMs = 0;
    float steer = 0.0f;
    game::CopyPedals pedals;
    game::Ride ride = game::Ride::Unknown;
    bool rideKnown = false;
    bool craft = false;           // what flies and what floats goes its own way
    bool Flies() const { return craft && game::Flies(ride); }
    bool Floats() const { return craft && game::Floats(ride); }
    scarlett::craft::Care care;
    scarlett::backend::VehicleVisualDamageState damage{};
    ULONGLONG holdDamageUntilMs = 0;
    float probeEngine = 1000.0f, probeBody = 1000.0f;
    uint8_t probeTyres = 0;
    uint8_t probeGlass = 0;       // windows that are gone
    ULONGLONG glassMs = 0, impactMs = 0;
    bool wasMine = false;
    uint32_t attachedTo = 0;
    // Pedestrians
    int32_t probeHealth = 200;
    ULONGLONG brokenSinceMs = 0;  // destroyed here but fine for its owner
    ULONGLONG oursMs = 0;         // the last time that this player hurt it
    int rebuilt = 0;              // how many times in a row it was made again because it broke here
    bool dead = false;
    PedDresser dresser;
    ULONGLONG lookMs = 0;         // when what it wears was last read, being ours
    int looks = 0;
    uint32_t scenario = 0, seatedIn = 0;
    ULONGLONG standingMs = 0;     // since when it is known in which vehicle it goes, and not in which seat
    float wayX = 0.0f, wayY = 0.0f;  // of its last order to walk
    bool faraway = false;            // it was sent farther than where its owner was going to be
    ULONGLONG gaitMs = 0, seatMs = 0;
    ULONGLONG busyUntilMs = 0;    // it is fighting, and somebody else gives it orders
    ULONGLONG posedUntilMs = 0;   // it has the posture of its character, and somebody else puts it in its place
    ULONGLONG lightsUntilMs = 0;  // somebody else gives its lights
    bool lightsOwed = false;      // and meanwhile nobody gave it the ones of its pose
    bool lightsHeld = false;      // its switch was moved here, so its game does not decide by itself
    ULONGLONG lightsAskedMs = 0;  // when it was last given others, until somebody looks whether it has them
    bool unexplained = false;     // it broke, and nobody of this game did it
    bool tough = false;           // something here broke it again and again: until its owner says so, nothing does
    ULONGLONG engineRestMs = 0;   // until then it goes without engine
    ULONGLONG jumpedMs = 0;       // when it was last put in its place with the engine on
    float gaitX = 0, gaitY = 0;
    Bytes look;                   // the paint and the parts that it was last given
    int wears = 0;                // times that it was given them, until it has them. Zero: there is nothing to look at
    ULONGLONG wearMs = 0;
};

inline Bytes VehicleLook(uintptr_t base, NativeHandle veh) {
    uint32_t items[200]{};
    size_t count = 0;
    uint32_t preset = 0;
    abi::ReadVehicleCustomItemsSeh(base, veh, items, 200, count);
    abi::ReadVehiclePresetSeh(base, veh, preset);
    detail::Writer w;
    w.U32(preset);
    for (size_t i = 0; i < count; ++i) w.U32(items[i]);
    return std::move(w.b);
}

inline void WearVehicleLook(uintptr_t base, NativeHandle veh, const Bytes& look) {
    if (look.size() < 4 || look.size() % 4 != 0) return;
    detail::Reader r(look.data(), look.size());
    const uint32_t preset = r.U32();
    std::vector<uint32_t> items;
    for (size_t i = 4; i < look.size(); i += 4) items.push_back(r.U32());
    if (!items.empty()) abi::SyncVehicleCustomItems(base, veh, items.data(), items.size());
    else if (preset != 0) abi::ApplyVehiclePreset(base, veh, preset);
}

/// How many parts are in one and not in the other. Their order says nothing, and the preset only counts without parts.
inline size_t LooksApart(const Bytes& a, const Bytes& b) {
    const auto parts = [](const Bytes& look) {
        std::vector<uint32_t> out;
        detail::Reader r(look.data(), look.size());
        r.U32();
        for (size_t i = 4; i + 4 <= look.size(); i += 4) out.push_back(r.U32());
        std::sort(out.begin(), out.end());
        return out;
    };
    const std::vector<uint32_t> one = parts(a), two = parts(b);
    std::vector<uint32_t> apart;
    std::set_symmetric_difference(one.begin(), one.end(), two.begin(), two.end(), std::back_inserter(apart));
    return apart.size();
}

inline Pose ReadPose(uintptr_t base, NativeHandle h) {
    const abi::Vec3 at = abi::GetEntityCoords(base, h, true);
    const abi::Vec3 v = abi::GetEntityVelocity(base, h);
    const abi::Vec3 r = abi::GetEntityRotation(base, h, 2);
    Pose p;
    p.x = at.x; p.y = at.y; p.z = at.z;
    p.yaw = abi::GetEntityHeading(base, h);
    p.pitch = r.x * kDegrees; p.roll = r.y * kDegrees;
    p.vx = v.x; p.vy = v.y; p.vz = v.z;
    return p;
}

inline uint8_t ReadBurstTyres(uintptr_t base, NativeHandle veh) {
    uint8_t mask = 0;
    for (int32_t w = 0; w < 8; ++w) if (abi::IsVehicleTyreBurst(base, veh, w, false)) mask = static_cast<uint8_t>(mask | (1u << w));
    return mask;
}

/// @param real gives it the pedals of its driver, and not only the steering
inline void ApplyVehicleState(uintptr_t base, Body& b, uint32_t flags, float steer, bool ambient, ULONGLONG now, bool real) {
    using namespace scarlett::peers;
    if (!b.rideKnown) { b.ride = game::RideOf(base, b.handle); b.rideKnown = true; }
    // With the engine on, the physics of a car with an NPC at the wheel fights the speed that arrives.
    // But without it the car has no lights, so in the dark it is on, unless this copy does not follow with it.
    // An aircraft needs it: without it its blades stop.
    if (ambient && !b.Flies()) {
        const bool lit = (flags & (kVehFlagHeadlights | kVehFlagHighbeams)) != 0 || now < b.lightsUntilMs;
        flags = lit && now >= b.engineRestMs ? flags | kVehFlagEngineOn : flags & ~kVehFlagEngineOn;
    }
    const bool all = !b.stateApplied || abi::ElapsedMs(now, b.stateMs) >= 2000ULL;
    uint32_t changed = all ? ~0u : (flags ^ b.appliedFlags);
    constexpr uint32_t kLamps = kVehFlagHeadlights | kVehFlagHighbeams;
    if (now < b.lightsUntilMs) { changed &= ~kLamps; b.lightsOwed = true; }
    else if (b.lightsOwed) { changed |= kLamps; b.lightsOwed = false; }
    if (changed != 0) {
        if (changed & kVehFlagEngineOn) abi::SetVehicleEngineOn(base, b.handle, (flags & kVehFlagEngineOn) != 0, true, false);
        if (changed & kLamps) {
            // Traffic decides by itself in every game, by the same hour. What a player drives is as that player has it.
            live::ShowLights(base, b.handle, (flags & kVehFlagHeadlights) != 0, (flags & kVehFlagHighbeams) != 0, !ambient);
            if (!ambient && (!b.lightsHeld || ((flags ^ b.appliedFlags) & kLamps) != 0)) b.lightsAskedMs = now;
            b.lightsHeld = b.lightsHeld || !ambient;
        }
        if (changed & kVehFlagHandbrake) abi::SetVehicleHandbrake(base, b.handle, (flags & kVehFlagHandbrake) != 0);
        if (changed & kVehFlagSiren) {
            abi::SetVehicleSiren(base, b.handle, (flags & kVehFlagSiren) != 0);
            if ((flags & kVehFlagSiren) != 0) abi::ApplyVehicleSirenParts(base, b.handle);
        }
        b.appliedFlags = flags;
        b.stateApplied = true;
        if (all) b.stateMs = now;
    }
    // The game chooses the short ones again about once a second.
    if (b.lightsHeld && now >= b.lightsUntilMs && (flags & kVehFlagHighbeams) != 0 && !game::VehicleMark(base, b.handle, game::kMarkHighBeam))
        abi::SetVehicleFullbeam(base, b.handle, true);
    if ((flags & kVehFlagBrake) != 0 || (changed & kVehFlagBrake) != 0)
        abi::SetVehicleBrakeLights(base, b.handle, (flags & kVehFlagBrake) != 0);
    if (real && !ambient && game::HasPedals(b.ride) && !b.pedals.Deaf()) {
        game::Pedals p = game::UnpackPedals(flags, steer, (flags & kVehFlagHandbrake) != 0, (flags & kVehFlagThrottle) != 0, (flags & kVehFlagBrake) != 0);
        if ((flags & kVehFlagEngineOn) == 0) p.throttle = 0.0f;
        if (b.yields) { p.throttle = 0.0f; p.brake = 1.0f; }
        b.steer = p.steer;
        // A parked one is left alone, and its wheels as they were.
        const bool driven = (flags & kVehFlagEngineOn) != 0 || p.handbrake || p.brake > 0.0f;
        if (driven && b.pedals.Press(base, b.handle, p)) return;
    }
    b.pedals.Release(base, b.handle);
    b.steer += (steer - b.steer) * 0.25f;
    abi::SetVehicleSteerBias(base, b.handle, b.steer);
}

enum class Moved { Fine, Snapped, Ignores, Carried, Waits, Floor };
/// What there is where a copy has to go. Mine is this player, or the vehicle of this player.
enum class Taken { No, Other, Mine };

/// Pushes a vehicle copy towards its pose with speed, so its own wheels and suspension keep working.
/// @param watchful whether it minds its floor and what there is where it goes
/// @param taken asked only before it jumps
template <class Ask> Moved DriveCopy(uintptr_t base, Body& b, const Pose& p, double metersAway, ULONGLONG now, float& outError, bool watchful, Ask taken) {
    const abi::Vec3 at = abi::GetEntityCoords(base, b.handle, true);
    const abi::Vec3 rot = abi::GetEntityRotation(base, b.handle, 2);
    const float ex = F(p.x) - at.x, ey = F(p.y) - at.y, ez = F(p.z) - at.z;
    const float error = std::sqrt(ex * ex + ey * ey + ez * ez);
    const float speed = F(p.Speed());
    const float dPitch = F(WrapPi(Radians(p.pitch) - rot.x));
    const float dRoll = F(WrapPi(Radians(p.roll) - rot.y));
    const float yawNow = abi::GetEntityHeading(base, b.handle);
    const float dYaw = F(WrapPi(p.yaw - yawNow));
    outError = error;

    const auto place = [&] {
        const float z = F(p.z) + (speed > 2.0f ? 0.05f : 0.15f);
        abi::SetEntityCoordsNoOffset(base, b.handle, F(p.x), F(p.y), z);
        abi::SetEntityRotation(base, b.handle, Radians(p.pitch), Radians(p.roll), F(p.yaw), 2);
        abi::SetEntityVelocity(base, b.handle, F(p.vx), F(p.vy), F(p.vz));
        b.placed = true;
        b.watch.Reset();
        b.carry.Placed(p.x, p.y, z, p.vx, p.vy, p.vz);
    };
    if (b.placed && b.carry.On() && (speed > 0.3f || error > 0.35f) && b.carry.Update(at.x, at.y, at.z, p.vx, p.vy, p.vz, metersAway, now)) {
        place();
        return Moved::Carried;
    }
    const bool floor = watchful && b.placed && std::fabs(ez) >= F(FloorWatch::kHigh) && b.floor.Lost(ez, p.vz, abi::GetEntityVelocity(base, b.handle).z, now);
    if (!b.placed || floor || error >= F(SnapMeters(speed))) {
        const bool first = !b.placed;
        const Taken there = first || !watchful || b.carry.On() ? Taken::No : taken();
        if (!b.wait.May(there != Taken::No, there == Taken::Mine, now)) {
            // It goes as its owner goes, and hardly towards its place: that would be against whatever is there.
            abi::SetEntityVelocity(base, b.handle, F(p.vx) + Limit(ex, 1.5f), F(p.vy) + Limit(ey, 1.5f), abi::GetEntityVelocity(base, b.handle).z);
            b.watch.Reset();
            return Moved::Waits;
        }
        place();
        return first ? Moved::Fine : floor ? Moved::Floor : Moved::Snapped;
    }
    const bool flies = b.Flies() && game::IsEntityInAir(base, b.handle), floats = b.Floats() && game::IsEntityInWater(base, b.handle);
    if (b.Flies()) b.care.KeepTurning(base, b.handle, flies && (b.appliedFlags & scarlett::peers::kVehFlagEngineOn) != 0, now);
    const bool rests = floats ? std::hypot(p.vx, p.vy) <= 0.5 && std::hypot(ex, ey) <= 0.8f : speed <= 0.3f && error <= 0.35f && !flies;
    if ((b.Flies() || b.Floats()) && b.care.LetGo(base, b.handle, !rests, now)) b.watch.Reset();
    if (rests) {
        // Parked: leave it alone so that it rests on its wheels. A boat at rest does not listen to how fast it has to turn.
        if (floats && std::fabs(dYaw) > 0.5f) abi::SetEntityRotation(base, b.handle, rot.x, rot.y, F(p.yaw), 2);
        else if (std::fabs(dYaw) > 0.05f) abi::SetEntityAngularVelocity(base, b.handle, 0.0f, 0.0f, Limit(dYaw * 4.0f, 2.0f));
        b.watch.Reset();
        return Moved::Fine;
    }
    const float limit = F(PullLimit(speed));
    const float vx = F(p.vx) + Limit(ex * 3.0f, limit);
    const float vy = F(p.vy) + Limit(ey * 3.0f, limit);
    const float vz = floats && std::fabs(ez) < scarlett::craft::kSwell ? abi::GetEntityVelocity(base, b.handle).z : F(p.vz) + Limit(ez * 3.0f, limit * 0.5f);
    if (std::fabs(p.forward) > 0.25f && !flies) abi::SetVehicleForwardSpeed(base, b.handle, p.forward, false);
    abi::SetEntityVelocity(base, b.handle, vx, vy, vz);
    if (flies) {
        const turns::Spin s = turns::Between(turns::FrameOf({rot.x, rot.y, rot.z}), turns::FrameOf({Radians(p.pitch), Radians(p.roll), p.yaw}));
        if (s.Size() < 0.65) abi::SetEntityAngularVelocity(base, b.handle, Limit(F(s.x) * 8.0f, 6.0f), Limit(F(s.y) * 8.0f, 6.0f), Limit(F(s.z) * 8.0f, 6.0f));
        else abi::SetEntityRotation(base, b.handle, Radians(p.pitch), Radians(p.roll), F(p.yaw), 2);
    } else if ((std::max)(std::fabs(dPitch), (std::max)(std::fabs(dRoll), std::fabs(dYaw))) < 0.65f) {
        const float c = std::cos(yawNow), s = std::sin(yawNow);
        abi::SetEntityAngularVelocity(base, b.handle, Limit((dPitch * c - dRoll * s) * 8.0f, 6.0f),
            Limit((dPitch * s + dRoll * c) * 8.0f, 6.0f), Limit(dYaw * 8.0f, 6.0f));
    } else {
        abi::SetEntityRotation(base, b.handle, Radians(p.pitch), Radians(p.roll), F(p.yaw), 2);
    }
    if (b.carry.Update(at.x, at.y, at.z, vx, vy, vz, metersAway, now)) {
        place();
        return Moved::Carried;
    }
    // What holds it is a floor: it is put on its own in a moment, and another copy would not do better.
    if (watchful && std::fabs(ez) >= F(FloorWatch::kHigh) && std::hypot(ex, ey) < 3.0f) { b.watch.Reset(); return Moved::Fine; }
    return b.watch.Ignores(at.x, at.y, at.z, vx, vy, vz, now) ? Moved::Ignores : Moved::Fine;
}

/// Pedestrians walk with their own animations towards where their owner sees them.
inline void WalkCopy(uintptr_t base, Body& b, const Registry::Copy& c, const Pose& p, NativeHandle localPed, ULONGLONG now) {
    if ((c.stateFlags & kFlagDead) != 0 || c.health <= 0) {
        if (!b.dead) { abi::SetEntityHealth(base, b.handle, 0); b.dead = true; }
        return;
    }
    // Whoever flees is not told to flee: from whom is not known here, and each game would choose another way. It runs where its
    // owner sees it.
    if (now < b.busyUntilMs) {
        const abi::Vec3 at = abi::GetEntityCoords(base, b.handle, false);
        b.scenario = 0;
        if (b.placed && std::sqrt((p.x - at.x) * (p.x - at.x) + (p.y - at.y) * (p.y - at.y) + (p.z - at.z) * (p.z - at.z)) < 4.0) return;
        abi::SetEntityCoordsNoOffset(base, b.handle, F(p.x), F(p.y), F(p.z));
        b.placed = true;
        return;
    }
    if (c.scenario != 0) {
        if (b.scenario != c.scenario) abi::TaskStartScenarioInPlace(base, b.handle, c.scenario);
        b.scenario = c.scenario;
        return;
    }
    b.scenario = 0;
    const abi::Vec3 at = abi::GetEntityCoords(base, b.handle, false);
    const float ex = F(p.x) - at.x, ey = F(p.y) - at.y, ez = F(p.z) - at.z;
    const float error = std::sqrt(ex * ex + ey * ey + ez * ez);
    const float speed = std::hypot(F(p.vx), F(p.vy));
    const bool posed = b.placed && now < b.posedUntilMs;
    if (!b.placed || (error > 4.0f && !posed)) {
        abi::SetEntityCoordsNoOffset(base, b.handle, F(p.x), F(p.y), F(p.z));
        abi::SetEntityHeading(base, b.handle, F(p.yaw));
        b.placed = true;
    } else if (speed > 0.35f) {
        const abi::Vec3 v = abi::GetEntityVelocity(base, b.handle);
        const float own = std::hypot(v.x, v.y), wx = F(p.vx) / speed, wy = F(p.vy) / speed;
        // A body at rest needs up to a second to set off, and another order in the meantime makes it begin again.
        // Far from the player the game does not move what a script made, whatever its task says: it goes from step to step.
        const abi::Vec3 me = localPed.IsValid() ? abi::GetEntityCoords(base, localPed) : at;
        const bool distant = std::hypot(at.x - me.x, at.y - me.y) > 40.0f;
        const bool setsOff = !distant && own < 0.3f && abi::ElapsedMs(now, b.gaitMs) < 1300ULL && wx * b.wayX + wy * b.wayY > 0.8f;
        if (abi::ElapsedMs(now, b.gaitMs) < 350ULL || setsOff) return;
        b.wayX = wx;
        b.wayY = wy;
        const bool still = abi::ElapsedMs(now, b.gaitMs) < 1000ULL && std::hypot(at.x - b.gaitX, at.y - b.gaitY) < 0.1f;
        b.gaitMs = now;
        b.gaitX = at.x;
        b.gaitY = at.y;
        if (still && distant && error > 0.6f && !posed) {
            abi::SetEntityCoordsNoOffset(base, b.handle, F(p.x), F(p.y), F(p.z));
            abi::SetEntityHeading(base, b.handle, F(p.yaw));
            return;
        }
        // Half a second ahead: the task slows down when it reaches its target. Whoever falls behind walks faster until it is there.
        const float behind = (ex * F(p.vx) + ey * F(p.vy)) / speed;
        const float hurry = (std::min)(1.0f, (std::max)(0.0f, (behind - 0.6f) * 0.4f));
        const bool rests = own < 0.3f && !distant;
        const double ahead = rests ? 2.5 : 0.5;
        abi::TaskGoStraightToCoord(base, b.handle, F(p.x + p.vx * ahead), F(p.y + p.vy * ahead), F(p.z), (std::min)(3.0f, (speed > 4.6f ? 3.0f : speed > 3.2f ? 2.0f : 1.0f) + hurry), rests ? 3000 : 1200, F(p.yaw), false);
        b.faraway = rests;
    } else if (b.faraway) {
        // It was sent far and its owner has stopped.
        b.faraway = false;
        abi::TaskGoStraightToCoord(base, b.handle, F(p.x), F(p.y), F(p.z), 1.0f, 1200, F(p.yaw), true);
    } else if (error > 0.6f && !posed) {
        abi::SetEntityCoordsNoOffset(base, b.handle, at.x + ex * 0.25f, at.y + ey * 0.25f, at.z + ez * 0.25f);
        abi::SetEntityHeading(base, b.handle, F(p.yaw));
    }
}

inline scarlett::backend::VehicleVisualDamageState ToGame(const VehicleDamage& d) {
    scarlett::backend::VehicleVisualDamageState s{};
    s.engHp = d.engine;
    s.bodyHp = d.body;
    s.tyreMask = d.tyres;
    s.doorMask = d.doors;
    s.winMask = d.windows;
    std::memcpy(s.deformZones, d.zones, sizeof(s.deformZones));
    return s;
}

inline VehicleDamage FromGame(const scarlett::backend::VehicleVisualDamageState& s) {
    VehicleDamage d;
    d.engine = static_cast<int16_t>((std::max)(-32000, (std::min)(32000, s.engHp)));
    d.body = static_cast<int16_t>((std::max)(-32000, (std::min)(32000, s.bodyHp)));
    d.tyres = s.tyreMask;
    d.doors = s.doorMask;
    d.windows = s.winMask;
    std::memcpy(d.zones, s.deformZones, sizeof(d.zones));
    return d;
}

}  // namespace scarlett::ent
