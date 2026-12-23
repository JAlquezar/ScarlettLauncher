// SPDX-License-Identifier: Apache-2.0
// Development tool: a small invented world with the same functions that GameAbi.h offers, so that EntitySync runs without the game.
// "base" points to a World, so one program can hold several players. It never becomes part of the plugin.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <map>
#include <random>
#include <set>
#include <string>
#include <vector>

#include "TaskSlots.h"

namespace scarlett::abi {

struct Vec3 { float x = 0.0f, y = 0.0f, z = 0.0f, w = 0.0f; };
struct NativeHandle {
    uint64_t lo = 0, hi = 0;
    bool IsValid() const { return lo != 0 || hi != 0; }
    bool operator==(const NativeHandle& o) const { return lo == o.lo && hi == o.hi; }
    bool operator!=(const NativeHandle& o) const { return !(*this == o); }
};

constexpr uint64_t kFakeCars[] = {0xE35F4C932B2E9C3FULL, 0x370BE17E0B6B7ED5ULL, 0xC5DFEB180225A12AULL};
constexpr uint64_t kFakePeds[] = {0x1111000011110000ULL, 0x2222000022220000ULL};

struct Ent {
    bool vehicle = false, mission = false, player = false, dead = false, engineOn = false, siren = false;
    bool native = false;        // the game drives it
    bool stubborn = false;      // ignores the speed that it is given
    uint64_t model = 0;
    float x = 0, y = 0, z = 0, yaw = 0, pitch = 0, roll = 0, vx = 0, vy = 0, vz = 0, wz = 0;
    int health = 200;
    float engine = 1000, body = 1000;
    uint8_t tyres = 0, doors = 0, windows = 0;
    std::map<int, uint64_t> seats;
    uint64_t in = 0, trailer = 0, hurtBy = 0;
    float walkX = 0, walkY = 0, walkSpeed = 0;
    std::vector<uint32_t> look;
};

class World {
public:
    explicit World(uint32_t seed) : rng(seed) { player = Add(false, kFakePeds[0], 0, 0, 0); ents[player].player = true; }

    struct Task { uint64_t model = 0, ent = 0; float x = 0, y = 0, z = 0, yaw = 0; bool vehicle = false; double due = 0; uint8_t state = 2; bool late = false; };

    std::mt19937 rng;
    std::map<uint64_t, Ent> ents;
    std::map<uint64_t, Task> tasks;
    std::map<uint64_t, double> models;
    uint64_t player = 0, next = 0x1000;
    double now = 0, lastSpawn = 0;
    int wantedCars = 0, wantedPeds = 0;
    double failRate = 0.0, stubbornRate = 0.0;
    double physicsMeters = 1e9;  // beyond it, what a script made keeps its speed and does not move
    double lateRate = 0.0;      // the task is recycled before it finishes, and what it made appears later
    int deleted = 0, created = 0;

    double Rand(double a, double b) { return std::uniform_real_distribution<double>(a, b)(rng); }

    uint64_t Add(bool vehicle, uint64_t model, double x, double y, double yaw) {
        const uint64_t id = ++next;
        Ent& e = ents[id];
        e.vehicle = vehicle;
        e.model = model;
        e.health = vehicle ? 1000 : 200;
        e.x = static_cast<float>(x); e.y = static_cast<float>(y); e.yaw = static_cast<float>(yaw);
        return id;
    }
    Ent* Get(uint64_t id) { const auto it = ents.find(id); return it == ents.end() ? nullptr : &it->second; }

    void Sit(uint64_t ped, uint64_t veh, int seat) {
        Ent* p = Get(ped);
        Ent* v = Get(veh);
        if (!p || !v || v->seats.count(seat) != 0) return;
        Leave(ped);
        v->seats[seat] = ped;
        p->in = veh;
    }
    void Leave(uint64_t ped) {
        Ent* p = Get(ped);
        if (!p || p->in == 0) return;
        if (Ent* v = Get(p->in)) {
            for (auto it = v->seats.begin(); it != v->seats.end();) it = it->second == ped ? v->seats.erase(it) : std::next(it);
            p->x = v->x + 1.5f; p->y = v->y; p->z = v->z;
        }
        p->in = 0;
    }
    void Delete(uint64_t id) {
        Ent* e = Get(id);
        if (!e || id == player) return;
        if (e->vehicle) for (const auto& s : std::map<int, uint64_t>(e->seats)) { if (s.second == player) Leave(player); else Delete(s.second); }
        else Leave(id);
        ents.erase(id);
        ++deleted;
    }

    void Step(double dt) {
        now += dt;
        for (auto& kv : tasks) Advance(kv.second);
        Ent me = ents[player];
        if (me.in != 0) if (Ent* v = Get(me.in)) { ents[player].x = v->x; ents[player].y = v->y; me.x = v->x; me.y = v->y; }
        const float k = static_cast<float>(dt);
        std::vector<uint64_t> tooFar;
        int cars = 0, peds = 0;
        for (auto& kv : ents) {
            Ent& e = kv.second;
            if (kv.first == player || e.in != 0) continue;
            const double d = std::hypot(e.x - me.x, e.y - me.y);
            if (e.native && !e.mission) {
                if (d > 230) { tooFar.push_back(kv.first); continue; }
                ++(e.vehicle ? cars : peds);
            }
            if (!e.mission || d < physicsMeters) Move(e, k);
        }
        for (uint64_t id : tooFar) Delete(id);
        if (now - lastSpawn > 0.25) {
            lastSpawn = now;
            if (cars < wantedCars) Generate(true, me);
            if (peds < wantedPeds) Generate(false, me);
        }
    }

private:
    void Advance(Task& t) {
        if ((t.state != 2 && !t.late) || now < t.due) return;
        if (!t.late && Rand(0, 1) < failRate) { t.state = 6; return; }
        if (!t.late && Rand(0, 1) < lateRate) { t.late = true; t.state = 0; t.due = now + Rand(0.2, 1.5); return; }
        t.ent = Add(t.vehicle, t.model, t.x, t.y, t.yaw);
        ents[t.ent].z = t.z;
        ents[t.ent].mission = true;  // like everything that a script creates
        if (t.late) { t.late = false; t.due = 1e18; ++created; return; }
        ents[t.ent].stubborn = t.vehicle && Rand(0, 1) < stubbornRate;
        t.state = 5;
        ++created;
    }

    void Move(Ent& e, float dt) {
        const bool driven = e.vehicle && e.seats.count(0 - 1) != 0;
        if (e.vehicle && e.native && driven) {
            // Straight on, with a gentle turn: enough to be somewhere else all the time.
            const float want = 11.0f;
            const float speed = std::hypot(e.vx, e.vy) + (want - std::hypot(e.vx, e.vy)) * (std::min)(1.0f, dt);
            e.yaw += 0.05f * dt;
            e.vx = -std::sin(e.yaw) * speed;
            e.vy = std::cos(e.yaw) * speed;
        } else if (!e.vehicle && e.walkSpeed > 0) {
            const float dx = e.walkX - e.x, dy = e.walkY - e.y, d = std::hypot(dx, dy);
            if (d < 0.2f) { e.vx = e.vy = 0; }
            else { e.vx = dx / d * e.walkSpeed; e.vy = dy / d * e.walkSpeed; e.yaw = std::atan2(-e.vx, e.vy); }
        } else if (e.vehicle) {
            // An engine that is on without a real driver holds the car back.
            const float hold = e.engineOn && driven ? 3.0f : 0.4f;
            e.vx -= e.vx * hold * dt;
            e.vy -= e.vy * hold * dt;
        } else {
            e.vx = e.vy = 0;
        }
        if (e.stubborn) return;
        e.vz -= 9.8f * dt;
        e.x += e.vx * dt; e.y += e.vy * dt; e.z += e.vz * dt;
        if (e.z < 0) { e.z = 0; e.vz = 0; }
        e.yaw += e.wz * dt;
        e.wz -= e.wz * 2.0f * dt;
    }

    void Generate(bool vehicle, const Ent& me) {
        const double a = Rand(0, 6.283), d = Rand(vehicle ? 70 : 30, vehicle ? 140 : 80), yaw = Rand(-3.1, 3.1);
        const uint64_t id = Add(vehicle, vehicle ? kFakeCars[rng() % 3] : kFakePeds[rng() % 2], me.x + std::cos(a) * d, me.y + std::sin(a) * d, yaw);
        Ent& e = ents[id];
        e.native = true;
        if (vehicle) {
            e.engineOn = true;
            if (Rand(0, 1) < 0.75) {
                const uint64_t npc = Add(false, kFakePeds[rng() % 2], e.x, e.y, yaw);
                ents[npc].native = true;
                Sit(npc, id, -1);
            }
        } else {
            e.walkSpeed = 1.4f;
            e.walkX = e.x + static_cast<float>(std::cos(yaw) * 400);
            e.walkY = e.y + static_cast<float>(std::sin(yaw) * 400);
        }
    }
};

/// Added to the clock of EntitySync, so that a test can move the time without waiting.
inline uint64_t& ClockAhead() { static uint64_t ms = 0; return ms; }

inline World& W(uintptr_t base) { return *reinterpret_cast<World*>(base); }
inline Ent* E(uintptr_t base, NativeHandle h) { return h.hi == 7 ? W(base).Get(h.lo) : nullptr; }
inline NativeHandle H(uint64_t id) { return id == 0 ? NativeHandle{} : NativeHandle{id, 7}; }

inline uint64_t ElapsedMs(uint64_t nowMs, uint64_t prevMs) noexcept { return nowMs > prevMs ? nowMs - prevMs : 0; }
inline uint32_t JoaatLower(const char* s) { uint32_t h = 0; for (; *s; ++s) h = h * 31 + static_cast<uint8_t>(*s); return h; }

inline bool DoesEntityExist(uintptr_t b, NativeHandle h) { return E(b, h) != nullptr; }
inline Vec3 GetEntityCoords(uintptr_t b, NativeHandle h, bool = true) {
    const Ent* e = E(b, h);
    if (!e) return {};
    if (const Ent* v = e->in != 0 ? W(b).Get(e->in) : nullptr) return {v->x, v->y, v->z, 0};
    return {e->x, e->y, e->z, 0};
}
inline Vec3 GetEntityVelocity(uintptr_t b, NativeHandle h) {
    const Ent* e = E(b, h);
    if (const Ent* v = e && e->in != 0 ? W(b).Get(e->in) : nullptr) e = v;
    return e ? Vec3{e->vx, e->vy, e->vz, 0} : Vec3{};
}
inline Vec3 GetEntityRotation(uintptr_t b, NativeHandle h, int32_t = 2) { const Ent* e = E(b, h); return e ? Vec3{e->pitch, e->roll, e->yaw, 0} : Vec3{}; }
inline float GetEntityHeading(uintptr_t b, NativeHandle h) { const Ent* e = E(b, h); return e ? e->yaw : 0.0f; }
inline uint64_t GetEntityModel(uintptr_t b, NativeHandle h) { const Ent* e = E(b, h); return e ? e->model : 0; }
inline int32_t GetEntityHealth(uintptr_t b, NativeHandle h) { const Ent* e = E(b, h); return e ? e->health : 0; }
inline bool IsEntityDead(uintptr_t b, NativeHandle h) { const Ent* e = E(b, h); return e && (e->dead || e->health <= 0); }
inline bool IsPedDeadOrDying(uintptr_t b, NativeHandle h) { return IsEntityDead(b, h); }
inline bool IsEntityAMissionEntity(uintptr_t b, NativeHandle h) { const Ent* e = E(b, h); return e && e->mission; }
inline bool IsPedAPlayer(uintptr_t b, NativeHandle h) { const Ent* e = E(b, h); return e && e->player; }
inline bool IsPedInAnyVehicle(uintptr_t b, NativeHandle h) { const Ent* e = E(b, h); return e && e->in != 0; }
inline NativeHandle GetVehiclePedIsIn(uintptr_t b, NativeHandle h) { const Ent* e = E(b, h); return e ? H(e->in) : NativeHandle{}; }
inline NativeHandle GetVehiclePedIsEntering(uintptr_t, NativeHandle) { return {}; }
inline NativeHandle GetLocalPlayerPed(uintptr_t b) { return H(W(b).player); }
inline NativeHandle GetPedInVehicleSeat(uintptr_t b, NativeHandle v, int32_t seat) {
    const Ent* e = E(b, v);
    if (!e) return {};
    const auto it = e->seats.find(seat);
    return it == e->seats.end() ? NativeHandle{} : H(it->second);
}
inline bool IsVehicleSeatFree(uintptr_t b, NativeHandle v, int32_t seat) { const Ent* e = E(b, v); return e && seat < 3 && e->seats.count(seat) == 0; }
inline int32_t GetVehicleMaxNumberOfPassengers(uintptr_t, NativeHandle) { return 3; }
inline bool GetVehicleTrailerVehicle(uintptr_t b, NativeHandle v, NativeHandle& out) {
    const Ent* e = E(b, v);
    out = e ? H(e->trailer) : NativeHandle{};
    return out.IsValid();
}
inline void AttachVehicleToTrailer(uintptr_t b, NativeHandle v, NativeHandle t, float) { if (Ent* e = E(b, v)) if (E(b, t)) e->trailer = t.lo; }
inline bool HasEntityBeenDamagedByEntity(uintptr_t b, NativeHandle h, NativeHandle by, bool = true, bool = true) { const Ent* e = E(b, h); return e && by.IsValid() && e->hurtBy == by.lo; }
inline void ClearEntityLastDamageEntity(uintptr_t b, NativeHandle h) { if (Ent* e = E(b, h)) e->hurtBy = 0; }
inline float GetVehicleEngineHealth(uintptr_t b, NativeHandle h) { const Ent* e = E(b, h); return e ? e->engine : 0; }
inline float GetVehicleBodyHealth(uintptr_t b, NativeHandle h) { const Ent* e = E(b, h); return e ? e->body : 0; }
inline void SetVehicleEngineHealth(uintptr_t b, NativeHandle h, float v) { if (Ent* e = E(b, h)) e->engine = v; }
inline void SetVehicleBodyHealth(uintptr_t b, NativeHandle h, float v) { if (Ent* e = E(b, h)) e->body = v; }
inline bool IsVehicleTyreBurst(uintptr_t b, NativeHandle h, int32_t w, bool = false) { const Ent* e = E(b, h); return e && (e->tyres >> w & 1) != 0; }
inline void SetVehicleTyreBurst(uintptr_t b, NativeHandle h, int32_t w, bool = true, float = 1000.0f) { if (Ent* e = E(b, h)) e->tyres = static_cast<uint8_t>(e->tyres | 1u << w); }
inline void SmashVehicleWindow(uintptr_t b, NativeHandle h, int32_t w) { if (Ent* e = E(b, h)) e->windows = static_cast<uint8_t>(e->windows | 1u << w); }
inline void ApplyDamageToPed(uintptr_t b, NativeHandle h, int32_t d, NativeHandle, uint32_t) { if (Ent* e = E(b, h)) e->health = (std::max)(0, e->health - d); }
inline void SetEntityHealth(uintptr_t b, NativeHandle h, int32_t v) { if (Ent* e = E(b, h)) { e->health = v; e->dead = v <= 0; } }
inline bool GetIsVehicleEngineRunning(uintptr_t b, NativeHandle h) { const Ent* e = E(b, h); return e && e->engineOn; }
inline bool IsVehicleSirenOn(uintptr_t b, NativeHandle h) { const Ent* e = E(b, h); return e && e->siren; }
inline bool IsPedHuman(uintptr_t, NativeHandle) { return true; }
inline bool IsPedFleeing(uintptr_t, NativeHandle) { return false; }
inline bool IsPedActiveInScenario(uintptr_t, NativeHandle, bool) { return false; }
inline uint32_t GetPedScenarioType(uintptr_t, NativeHandle) { return 0; }
inline uint32_t GetPedRelationshipGroupHash(uintptr_t, NativeHandle) { return 0; }
inline bool GetScreenCoordFromWorldCoord(uintptr_t, float, float, float, float&, float&) { return false; }

inline bool IsModelInCdImage64(uintptr_t, uint64_t m) { return m != 0; }
inline bool IsModelAPed64(uintptr_t, uint64_t m) { return m == kFakePeds[0] || m == kFakePeds[1]; }
inline void RequestModel64(uintptr_t b, uint64_t m) { W(b).models.emplace(m, W(b).now + 0.15); }
inline bool HasModelLoaded64(uintptr_t b, uint64_t m) { const auto it = W(b).models.find(m); return it != W(b).models.end() && W(b).now >= it->second; }
inline uint64_t FakeCreate(uintptr_t b, bool vehicle, uint64_t m, float x, float y, float z, float yaw) {
    World& w = W(b);
    World::Task t;
    t.model = m; t.x = x; t.y = y; t.z = z; t.yaw = yaw; t.vehicle = vehicle;
    t.due = w.now + w.Rand(0.03, 0.15);
    // The slots are used again as soon as they are free, like the real ones.
    uint64_t id = 0x100;
    for (auto it = w.tasks.find(id); it != w.tasks.end() && (it->second.state == 2 || it->second.late || w.now < it->second.due + 0.1); it = w.tasks.find(id)) ++id;
    w.tasks[id] = t;
    return TaskSlots::Global().Taken(reinterpret_cast<uint64_t>(&w) + id * 0x40) ;
}
inline uint64_t FakeSlot(const World& w, uint64_t task) { return (task - reinterpret_cast<uint64_t>(&w)) / 0x40; }
inline uint64_t CreateVehicleAsync(uintptr_t b, uint64_t m, float x, float y, float z, float yaw, int32_t) { return FakeCreate(b, true, m, x, y, z, yaw); }
inline uint64_t CreatePedOutfitAsync(uintptr_t b, uint64_t m, float x, float y, float z, float yaw, int32_t) { return FakeCreate(b, false, m, x, y, z, yaw); }
inline bool ReadCompletedPedTask(uintptr_t b, uint64_t id, NativeHandle& out, uint8_t& state) {
    const auto it = W(b).tasks.find(FakeSlot(W(b), id));
    state = it == W(b).tasks.end() ? 0 : it->second.state;
    out = state == 5 ? H(it->second.ent) : NativeHandle{};
    return state == 5;
}

inline int FakeNear(uintptr_t b, bool vehicle, const Vec3& c, float r, NativeHandle* out, int max) {
    int n = 0;
    for (const auto& kv : W(b).ents) {
        if (kv.second.vehicle != vehicle || n >= max) continue;
        const Vec3 at = GetEntityCoords(b, H(kv.first));
        if (std::hypot(at.x - c.x, at.y - c.y) <= r) out[n++] = H(kv.first);
    }
    return n;
}
inline int EnumNearbyVehicles(uintptr_t b, const Vec3& c, float r, NativeHandle* out, int max) { return FakeNear(b, true, c, r, out, max); }
inline int EnumNearbyPeds(uintptr_t b, const Vec3& c, float r, NativeHandle* out, int max) { return FakeNear(b, false, c, r, out, max); }

inline void SafeDeletePed(uintptr_t b, NativeHandle& h) { W(b).Delete(h.lo); h = {}; }
inline void SafeDeleteVehicle(uintptr_t b, NativeHandle& h) { W(b).Delete(h.lo); h = {}; }
inline void SetEntityAsMissionEntity(uintptr_t b, NativeHandle h, bool, bool) { if (Ent* e = E(b, h)) e->mission = true; }
inline void SetEntityCoordsNoOffset(uintptr_t b, NativeHandle h, float x, float y, float z) { if (Ent* e = E(b, h)) { e->x = x; e->y = y; e->z = z; e->vx = e->vy = e->vz = 0; } }
inline void SetEntityCollision(uintptr_t, NativeHandle, bool, bool = true, bool = false) {}
inline void SetEntityHeading(uintptr_t b, NativeHandle h, float v) { if (Ent* e = E(b, h)) e->yaw = v; }
inline void SetEntityRotation(uintptr_t b, NativeHandle h, float p, float r, float y, int32_t = 2) { if (Ent* e = E(b, h)) { e->pitch = p; e->roll = r; e->yaw = y; } }
inline void SetEntityVelocity(uintptr_t b, NativeHandle h, float x, float y, float z) { if (Ent* e = E(b, h)) if (!e->stubborn) { e->vx = x; e->vy = y; e->vz = z; } }
inline void SetEntityAngularVelocity(uintptr_t b, NativeHandle h, float, float, float z) { if (Ent* e = E(b, h)) e->wz = z; }
inline void SetPedIntoVehicle(uintptr_t b, NativeHandle p, NativeHandle v, int32_t seat) { W(b).Sit(p.lo, v.lo, seat); }
inline void TaskWarpPedIntoVehicle(uintptr_t b, NativeHandle p, NativeHandle v, int32_t seat) { W(b).Sit(p.lo, v.lo, seat); }
inline void ClearPedTasksImmediately(uintptr_t b, NativeHandle p, bool = false, bool = false) { W(b).Leave(p.lo); if (Ent* e = E(b, p)) e->walkSpeed = 0; }
inline void TaskGoStraightToCoord(uintptr_t b, NativeHandle p, float x, float y, float, float blend, int32_t, float, bool = true) {
    if (Ent* e = E(b, p)) { e->walkX = x; e->walkY = y; e->walkSpeed = blend <= 2.0f ? 1.6f + (blend - 1.0f) * 2.9f : 4.5f + (blend - 2.0f) * 2.5f; }
}
inline void TaskFleePed(uintptr_t, NativeHandle, NativeHandle, int32_t = 0, uint64_t = 0) {}
inline void TaskStartScenarioInPlace(uintptr_t, NativeHandle, uint32_t) {}
inline void SetVehicleEngineOn(uintptr_t b, NativeHandle h, bool v, bool = true, bool = false) { if (Ent* e = E(b, h)) e->engineOn = v; }
inline void SetVehicleSiren(uintptr_t b, NativeHandle h, bool v) { if (Ent* e = E(b, h)) e->siren = v; }
inline void SetVehicleForwardSpeed(uintptr_t, NativeHandle, float, bool = false) {}
inline void SetVehicleBrakeLights(uintptr_t, NativeHandle, bool) {}
inline void SetVehicleFullbeam(uintptr_t, NativeHandle, bool) {}
inline void SetVehicleHandbrake(uintptr_t, NativeHandle, bool) {}
inline void SetVehicleLights(uintptr_t, NativeHandle, int32_t) {}
inline void SetVehicleSteerBias(uintptr_t, NativeHandle, float) {}
inline void SetBlockingOfNonTemporaryEvents(uintptr_t, NativeHandle, bool) {}
inline void SetPedFleeAttributes(uintptr_t, NativeHandle, int32_t, bool) {}
inline void SetPedCanRagdoll(uintptr_t, NativeHandle, bool) {}
inline void ApplyVehicleSirenParts(uintptr_t, NativeHandle) {}
inline bool ReadVehicleCustomItemsSeh(uintptr_t b, NativeHandle h, uint32_t* out, size_t max, size_t& n) {
    n = 0;
    if (const Ent* e = E(b, h)) for (uint32_t v : e->look) if (n < max) out[n++] = v;
    return true;
}
inline bool ReadVehiclePresetSeh(uintptr_t, NativeHandle, uint32_t& p) { p = 0; return true; }
inline bool ApplyVehiclePreset(uintptr_t, NativeHandle, uint32_t) { return true; }
inline void SyncVehicleCustomItems(uintptr_t b, NativeHandle h, const uint32_t* v, size_t n) { if (Ent* e = E(b, h)) e->look.assign(v, v + n); }
inline bool CapturePedOutfitItems(uintptr_t, NativeHandle, std::vector<uint64_t>& out) { out = {1, 2, 3}; return true; }
inline bool ApplyPedOutfitItems(uintptr_t, NativeHandle, const std::vector<uint64_t>&) { return true; }

}  // namespace scarlett::abi

namespace scarlett::peers {
constexpr uint32_t kVehFlagEngineOn = 1u << 0, kVehFlagBrake = 1u << 1, kVehFlagHandbrake = 1u << 2, kVehFlagHeadlights = 1u << 3,
                   kVehFlagHighbeams = 1u << 4, kVehFlagSiren = 1u << 5, kVehFlagThrottle = 1u << 6;
}

namespace scarlett::backend {

struct VehicleVisualDamageState {
    int32_t engHp = 1000, bodyHp = 1000;
    uint8_t tyreMask = 0, doorMask = 0, winMask = 0;
    uint8_t deformZones[8]{};
};

class IGameBackend {
public:
    explicit IGameBackend(uintptr_t base) : base_(base) {}
    bool SampleVehicleVisualDamage(abi::NativeHandle h, VehicleVisualDamageState& s) {
        const abi::Ent* e = abi::E(base_, h);
        if (!e) return false;
        s = VehicleVisualDamageState{};
        s.engHp = static_cast<int32_t>(e->engine);
        s.bodyHp = static_cast<int32_t>(e->body);
        s.tyreMask = e->tyres; s.doorMask = e->doors; s.winMask = e->windows;
        return true;
    }
    void ApplyVehicleVisualDamageIncremental(abi::NativeHandle h, const VehicleVisualDamageState& t, VehicleVisualDamageState& applied) {
        abi::Ent* e = abi::E(base_, h);
        if (!e) return;
        e->engine = static_cast<float>(t.engHp);
        e->body = static_cast<float>(t.bodyHp);
        e->tyres = t.tyreMask; e->doors = t.doorMask; e->windows = t.winMask;
        applied = t;
    }

private:
    uintptr_t base_;
};

}  // namespace scarlett::backend
