// SPDX-License-Identifier: Apache-2.0
// Development tool: a small invented world with the same functions that GameAbi.h offers, so that EntitySync runs without the game.
// "base" points to a World, so one program can hold several players. It never becomes part of the plugin.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <map>
#include <random>
#include <set>
#include <string>
#include <vector>

#include "BoneTags.h"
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
constexpr uint64_t kFakeTrain = 0x7A14000000000001ULL, kFakeDog = 0xD06000000000D06EULL;

struct Ent {
    bool vehicle = false, mission = false, player = false, dead = false, engineOn = false, siren = false;
    bool native = false;        // the game drives it
    bool stubborn = false;      // ignores the speed that it is given
    float cruise = 0;           // its driver was told to go on at this speed
    uint64_t model = 0;
    float x = 0, y = 0, z = 0, yaw = 0, pitch = 0, roll = 0, vx = 0, vy = 0, vz = 0, wz = 0;
    int health = 200;
    float engine = 1, body = 1, tank = 1;  // like in the game: 1 is whole and 0 is ruined
    int records = 0;                       // times that its health was written: each one costs memory
    bool deaf = false;                     // nothing mends its body
    uint8_t tyres = 0, doors = 0;
    uint16_t windows = 0;
    std::map<int, uint64_t> seats;
    uint64_t in = 0, trailer = 0, hurtBy = 0;
    uint64_t doorTo = 0;        // the vehicle that it is getting into, two seconds from the order to the seat
    int doorSeat = 0;
    double doorAt = 0, outAt = 0;
    float walkX = 0, walkY = 0, walkSpeed = 0;
    std::vector<uint32_t> look;
    int painted = 0;                              // times that a vehicle was given its paint and parts
    double kitAt = 0;                             // until then it has no parts, and the ones that it is given are lost
    std::vector<uint32_t> factory;                // and the ones that it has then
    uint32_t refused = 0;                         // a part that it does not take
    uint32_t outfit = 0, pieces = 0;              // the one of the game that it wears, and the one that somebody tried to copy piece by piece
    bool object = false, broken = false, shooting = false, ragdoll = false;
    int hitBone = -1;
    int armour = 0, proofs = 0, lights = 0;
    int lightSwitch = 0;                          // 0: the game decides by itself all the time, and undoes what anybody else lit
    uint32_t weapon = 0, blow = 0, nextBlow = 0;  // the one it gives, and the one it was told to give
    uint32_t blowSet = 0, lentSet = 0;            // animations of the first one, and those lent for the second
    bool blowTaken = false;                       // the first one is how it takes a blow
    double blowFrom = 0;
    uint32_t drawing = 0;                         // the weapon that it is taking out, and when it has it
    double drawnAt = 0;
    double leapAt = 0, warmFrom = -1;             // when it leaves the ground, and since when it was made to walk
    float leapSpeed = 0;                          // with which it will
    int leaps = 0;                                // times that it really left the ground in a jump
    bool leaping = false, strides = false;        // in a jump of its own, and made to walk: it goes on until it is told to stop
    double gunUntil = 0;                          // until then it aims
    std::set<uint32_t> weapons, marks;
    std::map<std::string, uint64_t> says;         // answers of the game about this entity
    std::map<std::string, double> until;          // yes until that moment
    std::map<int32_t, int32_t> boneOf;            // the place in its skeleton of the bones with a number
    float door[6]{};
    std::vector<std::array<float, 3>> bent;       // points of its body, when something bent it
    std::vector<uint32_t> loose;                  // parts that came off
    uint64_t on = 0;                              // what it is attached to, or stands on
    float onX = 0, onY = 0, onZ = 0;
    float wheel = 0, gas = 0, stop = 0;           // of the one that drives it
    bool hand = false, noPedals = false;          // the second one: it does not listen to them
    uint8_t ride = 0;                             // which kind of vehicle
    int rolled = 0, pattern = 0;                  // windows that are down, and how its siren turns
    float fuel = 1;                               // of 50 litres. Below zero it has no tank
    std::array<char, 8> plate{};
    int plates = 0, lock = 0;                     // times that somebody gave it another plate, and how its doors are shut
    bool keys = false, owned = false, stolen = false;
    float water = -1e6f;                          // the one that holds it, with small waves
    bool anchored = false;                        // and then no speed moves it
    int gear = 0;
    uint32_t station = 0;                         // what its radio plays, or zero when it is off
    bool noRadio = false;
    float deck = -1;                              // a floor over the ground: it holds whoever is above it
    uintptr_t skeleton = 0;                       // only the ones of selfcheck_body.cpp
};

class World {
public:
    explicit World(uint32_t seed) : rng(seed) { player = Add(false, kFakePeds[0], 0, 0, 0); ents[player].player = true; }

    struct Task { uint64_t model = 0, ent = 0; float x = 0, y = 0, z = 0, yaw = 0; bool vehicle = false; double due = 0; uint8_t state = 2; bool late = false, object = false; };

    std::mt19937 rng;
    std::map<uint64_t, Ent> ents;
    std::map<uint64_t, Task> tasks;
    std::map<uint64_t, double> models;
    uint64_t entering = 0;  // the vehicle that the player is getting into
    uint64_t player = 0, next = 0x1000;
    double now = 0, lastSpawn = 0;
    double kitTakes = 0;                   // what a new vehicle takes to have its parts, the ones of the factory
    std::vector<uint32_t> factory;
    uint32_t refused = 0;                  // and the one that it does not take
    std::map<uint32_t, double> outfits;           // the clothes that were asked for, and when they are loaded
    bool noOutfits = false;                       // the game does not take that request
    int wantedCars = 0, wantedPeds = 0;
    uint8_t rideOfNew = 0;  // which kind of vehicle the next ones are
    double failRate = 0.0, stubbornRate = 0.0;
    double physicsMeters = 1e9;  // beyond it, what a script made keeps its speed and does not move
    double lateRate = 0.0;      // the task is recycled before it finishes, and what it made appears later
    int deleted = 0, created = 0;
    double workMs = 0;            // what the functions of the game would have taken. Invented: only to compare one way with another
    int burst = 0;               // vehicles that exploded because they were left without tank

    /// An order that the game received, for the tests.
    struct Order { std::string name; uint64_t ent = 0; double at = 0; std::vector<uint64_t> cells; };
    struct RadioStation { uint32_t list = 1, song = 0; double began = 0; float length = 200; int starts = 0, skips = 0; bool shut = false; };
    std::map<uint32_t, RadioStation> stations;    // one of each, whatever the number of vehicles that play it
    bool StartSong(uint32_t station, uint32_t list, uint32_t song, float second) {
        const auto it = stations.find(station);
        if (it == stations.end()) return false;
        ++it->second.starts;
        if (it->second.shut) return false;
        it->second.list = list; it->second.song = song; it->second.began = now - second;
        return true;
    }
    struct Blast { uint32_t type = 0; float x = 0, y = 0, z = 0; double at = 0; };
    std::vector<Order> orders;
    std::vector<Blast> blasts;
    float camX = 0, camY = 0, camZ = 1, camPitch = 0, camYaw = 0;
    int wantedLevel = 0;
    bool outOfReach = false;     // no blow begins
    bool deafDrivers = false;    // told to drive, they do nothing
    double knees = 0.12;         // seconds from the order to jump until a body leaves the ground
    float spring = 4.0f;         // speed with which a body leaves the ground
    // Measured with players: a body that is made to walk for its jump leaves the ground faster and going forward, and the game
    // does not say that it is in the air.
    float strideSpring = 5.6f, stride = 1.6f;
    double drawTakes = 0.6;      // seconds to take a weapon out. Below zero this game does nothing when it is asked to show it
    bool handsStay = false;      // a hand cannot be emptied by asking for no weapon
    int slowDraws = 0;           // weapons that were taken out in sight of everybody
    double warm = 0;             // seconds that it has to be walking before a jump from rest
    bool ownJump = false;        // whether the order that the game gives itself makes a copy jump
    bool stillSpoils = true;     // whether being told to stand ends the jump that was just ordered
    bool gunsDoNotHit = false;   // whoever has a gun in the hand does not give a blow
    bool setsMissing = false;    // like in the game: the blow of a copy is not seen until it is lent the animations
    float roomFrom = 1e9f;       // to the right of it everything is inside a building

    int Count(const char* name, uint64_t ent) const {
        int n = 0;
        for (const Order& o : orders) n += o.name == name && o.ent == ent ? 1 : 0;
        return n;
    }
    std::set<uint64_t> clips;  // sets of animations in memory
    void Note(const char* name, uint64_t ent, std::vector<uint64_t> cells = {}) { orders.push_back(Order{name, ent, now, std::move(cells)}); if (orders.size() > 20000) orders.erase(orders.begin(), orders.begin() + 10000); }

    static float Num(uint64_t cell) { const uint32_t b = static_cast<uint32_t>(cell); float v = 0; std::memcpy(&v, &b, 4); return v; }
    static uint64_t Bits(float v) { uint32_t b = 0; std::memcpy(&b, &v, 4); return b; }

    /// The bullets of a copy are real in the game too: whoever is where it aims gets hurt.
    void Shot(uint64_t from, float x, float y) {
        for (auto& kv : ents)
            if (!kv.second.vehicle && !kv.second.object && kv.first != from && kv.second.in == 0 && std::hypot(kv.second.x - x, kv.second.y - y) < 1.0f) { kv.second.health = (std::max)(0, kv.second.health - 20); kv.second.hurtBy = from; }
    }

    void Explode(uint32_t type, float x, float y, float z) {
        blasts.push_back(Blast{type, x, y, z, now});
        for (auto& kv : ents) {
            Ent& e = kv.second;
            if ((e.proofs & 4) != 0 || e.in != 0 || std::hypot(e.x - x, e.y - y) > 6.0f) continue;
            e.health = (std::max)(0, e.health - 120);
        }
    }
    bool BlastIn(int32_t type, float x0, float y0, float z0, float x1, float y1, float z1) const {
        for (const Blast& b : blasts)
            if (now - b.at < 1.0 && (type < 0 || static_cast<uint32_t>(type) == b.type) && b.x >= x0 && b.x <= x1 && b.y >= y0 && b.y <= y1 && b.z >= z0 && b.z <= z1) return true;
        return false;
    }

    /// Every function of PluginNatives.gen.h ends here. Questions are answered with what the test wrote or with what the world
    /// knows; orders are written down, and the ones that matter do something simple.
    void Answer(const char* name, const uint64_t* c, int count, uint64_t* ret) {
        const std::string n(name);
        if (n == "IsExplosionInSphere") {
            const float x = Num(c[1]), y = Num(c[1] >> 32), z = Num(c[2]), r = Num(c[3]);
            for (const Blast& b : blasts)
                if (now - b.at < 1.0 && (static_cast<int32_t>(c[0]) < 0 || static_cast<uint32_t>(c[0]) == b.type) && std::sqrt((b.x - x) * (b.x - x) + (b.y - y) * (b.y - y) + (b.z - z) * (b.z - z)) <= r) ret[0] = 1;
            return;
        }
        if (n == "IsExplosionInArea") { ret[0] = BlastIn(static_cast<int32_t>(c[0]), Num(c[1]), Num(c[1] >> 32), Num(c[2]), Num(c[3]), Num(c[3] >> 32), Num(c[4])) ? 1 : 0; return; }
        if (n == "IsWeaponAGun") { ret[0] = c[0] < 100 ? 1 : 0; return; }        // in this world the first hundred are guns
        if (n == "IsWeaponThrowable") { ret[0] = c[0] >= 200 && c[0] < 300 ? 1 : 0; return; }
        if (n == "AddExplosion") { Note(name, 0, std::vector<uint64_t>(c, c + count)); Explode(static_cast<uint32_t>(c[2]), Num(c[0]), Num(c[0] >> 32), Num(c[1])); return; }
        if (n == "DeleteObject") { uint64_t h[2]; std::memcpy(h, reinterpret_cast<const void*>(c[0]), 16); Note(name, h[0]); Delete(h[0]); return; }

        if (n == "GetPedBoneIndex") {
            const Ent* const who = Get(c[0]);
            const auto at = who != nullptr ? who->boneOf.find(static_cast<int32_t>(c[2])) : std::map<int32_t, int32_t>::const_iterator{};
            ret[0] = static_cast<uint64_t>(static_cast<int64_t>(who != nullptr && at != who->boneOf.end() ? at->second : -1));
            return;
        }
        if (n == "GetInteriorAtCoords") { ret[0] = Num(c[0]) > roomFrom ? 9 : 0; return; }
        if (n == "RequestAnimDict") { Note(name, 0, {c[0]}); clips.insert(c[0]); return; }
        if (n == "HasAnimDictLoaded") { ret[0] = clips.count(c[0]); return; }
        if (n == "IsValidInterior" || n == "IsInteriorReady") { ret[0] = c[0] == 9 ? 1 : 0; return; }
        if (n == "TaskPutPedIntoMelee") {
            uint64_t who[4];
            uint32_t move = 0;
            std::memcpy(who, reinterpret_cast<const void*>(c[0]), sizeof(who));
            std::memcpy(&move, reinterpret_cast<const char*>(c[0]) + 0x24, 4);
            Note(name, who[0], {who[2], move});
            if (Ent* p = Get(who[0]); p && (p->weapon == 0 || p->weapon >= 100 || !gunsDoNotHit)) { p->nextBlow = move; p->lentSet = 0; p->blowFrom = now + 0.03; }
            return;
        }

        if (n == "IsThisModelATrain") { ret[0] = c[0] == kFakeTrain ? 1 : 0; return; }
        if (n == "IsPositionOccupied") {
            for (const auto& kv : ents)
                if (kv.second.vehicle && kv.first != c[8] && std::hypot(std::hypot(kv.second.x - Num(c[0]), kv.second.y - Num(c[0] >> 32)), kv.second.z - Num(c[1])) < Num(c[2]) + 1.0f) ret[0] = 1;
            return;
        }

        if (n == "GetRadioSong" || n == "GetRadioSongTime" || n == "GetRadioSongLength" || n == "SkipRadioToTime") {
            const auto it = stations.find(static_cast<uint32_t>(c[0]));
            if (it == stations.end()) return;
            RadioStation& s = it->second;
            if (n == "GetRadioSong") ret[0] = s.song;
            else if (n == "GetRadioSongTime") ret[0] = Bits(static_cast<float>(now - s.began));
            else if (n == "GetRadioSongLength") ret[0] = Bits(s.length);
            else { ++s.skips; s.began = now - Num(c[1]); ret[0] = 1; }
            return;
        }
        const uint64_t id = count >= 2 && c[1] == 7 ? c[0] : 0;
        Ent* e = Get(id);
        if (e == nullptr) return;
        if (n == "IsPedHuman") { ret[0] = e->model != kFakeDog ? 1 : 0; return; }
        const auto yes = e->until.find(n);
        if (yes != e->until.end() && now < yes->second) { ret[0] = 1; return; }
        const auto said = e->says.find(n);
        if (said != e->says.end()) { ret[0] = said->second; ret[1] = 7; return; }
        if (n == "IsPedOnVehicle") { ret[0] = e->on != 0 ? 1 : 0; return; }
        if (n == "IsPedOnSpecificVehicle" || n == "IsAttachedToEntity") { ret[0] = e->on != 0 && e->on == c[2] ? 1 : 0; return; }
        if (n == "GetOffsetFromEntity") {
            const float dx = Num(c[2]) - e->x, dy = Num(c[2] >> 32) - e->y, s = std::sin(e->yaw), k = std::cos(e->yaw);
            ret[0] = Bits(dx * k + dy * s) | Bits(-dx * s + dy * k) << 32;
            ret[1] = Bits(Num(c[3]) - e->z);
            return;
        }
        if (n == "IsPedGettingIntoAVehicle") { ret[0] = e->doorTo != 0 ? 1 : 0; return; }
        if (n == "IsPedSittingInAnyVehicle") { ret[0] = e->in != 0 && e->outAt == 0 ? 1 : 0; return; }
        if (n == "TaskLeaveVehicle") { Note(name, id, {c[2]}); if (e->in == c[2]) e->outAt = now + 1.5; return; }
        if (n == "IsPedJumping") { ret[0] = e->leapAt != 0 || (e->on == 0 && e->z > 0.05f) ? 1 : 0; return; }
        if (n == "IsEntityInAir") { ret[0] = e->on == 0 && e->z > 0.05f && !e->leaping ? 1 : 0; return; }
        if (n == "GetEntityProofs") { ret[0] = static_cast<uint64_t>(e->proofs); return; }
        if (n == "GetIsTaskActive" && c[2] == 437) { ret[0] = e->leapAt != 0 || e->leaping ? 1 : 0; return; }
        if (n == "GetIsTaskActive" && c[2] == 0x152) { ret[0] = now < e->gunUntil ? 1 : 0; return; }
        if (n == "HasObjectBeenBroken") { ret[0] = e->broken ? 1 : 0; return; }
        if (n == "IsEntityTouchingEntity") { const Ent* o = Get(c[2]); ret[0] = o != nullptr && std::hypot(std::hypot(o->x - e->x, o->y - e->y), o->z - e->z) < 4.3f ? 1 : 0; return; }
        if (n == "GetVehicleDoorAngle") { ret[0] = Bits(e->door[c[2] % 6]); return; }
        if (n == "GetPetrolTankHealth") { ret[0] = Bits(e->tank); return; }
        if (n == "GetVehicleTank") {
            const float most = e->fuel < 0 ? 0.0f : 50.0f, now_ = (std::max)(0.0f, e->fuel) * 50.0f;
            std::memcpy(reinterpret_cast<void*>(c[2]), &most, 4); std::memcpy(reinterpret_cast<void*>(c[3]), &now_, 4);
            return;
        }
        if (n == "GetVehicleDoorLockStatus") { ret[0] = static_cast<uint64_t>(e->lock); return; }
        if (n == "IsVehicleKeyLocked") { ret[0] = e->keys ? 1 : 0; return; }
        if (n == "IsVehicleStolen") { ret[0] = e->stolen ? 1 : 0; return; }
        if (n == "IsEntityInWater") { ret[0] = e->z < Surface(*e) + 0.6f ? 1 : 0; return; }
        if (n == "IsBoatAnchored") { ret[0] = e->anchored ? 1 : 0; return; }
        if (n == "IsVehicleRadioOn") { ret[0] = e->station != 0 ? 1 : 0; return; }
        if (n == "GetVehicleRadioStation") { ret[0] = e->station; return; }
        if (n == "GetLandingGearState") { ret[0] = static_cast<uint64_t>(e->gear); return; }
        if (n == "IsPedPerformingMelee") { ret[0] = !outOfReach && e->nextBlow != 0 && static_cast<uint32_t>(c[3]) == e->nextBlow && now >= e->blowFrom && now < e->blowFrom + 0.5 ? 1 : 0; return; }
        if (n.compare(0, 2, "Is") == 0 || n.compare(0, 3, "Get") == 0) return;

        Note(name, id, std::vector<uint64_t>(c, c + count));
        if (n == "TaskShootWithWeapon") {
            uint32_t mode = 0;
            std::memcpy(&mode, reinterpret_cast<const void*>(c[2]), 4);
            Note(mode == 0 ? "Aim" : "Shoot", id);
            e->gunUntil = 1e18;
            e->walkSpeed = 0;
        }
        else if (n == "TaskGoWhileAimingAt") {
            Note("AimMove", id);
            e->walkX = Num(c[2]); e->walkY = Num(c[2] >> 32); e->walkSpeed = 1.6f;
            e->gunUntil = 1e18;
            if ((c[9] & 0x40) != 0) Shot(id, Num(c[4]), Num(c[4] >> 32));
        }
        else if (n == "SetEntityProofs") e->proofs = static_cast<int>(c[2]);
        else if (n == "AttachEntityToEntity") { e->on = c[2]; e->onX = Num(c[5]); e->onY = Num(c[5] >> 32); e->onZ = Num(c[6]); }
        else if (n == "DetachEntity") e->on = 0;
        else if (n == "SetPedWetness") e->says["GetPedWetness"] = c[2];
        else if (n == "ClearPedWetness") e->says["GetPedWetness"] = 0;
        else if (n == "ApplyPedDamagePack") e->says["IsPedBloody"] = 1;
        else if (n == "ClearPedBloodDamage") e->says["IsPedBloody"] = 0;
        else if (n == "SetWeaponFlashlight") e->says["IsWeaponFlashlightOn"] = c[2];
        else if (n == "ForceRoomForEntity") e->says["GetInteriorFromEntity"] = c[2];
        else if (n == "ClearRoomForEntity") e->says["GetInteriorFromEntity"] = 0;
        else if (n == "SetVehicleAlarm" && c[2] == 0) e->says["IsVehicleAlarmActivated"] = 0;
        else if (n == "StartVehicleAlarm") e->says["IsVehicleAlarmActivated"] = 1;
        else if (n == "SetVehicleDirt") e->says["GetVehicleDirt"] = c[2];
        else if (n == "SetPetrolTankHealth") e->tank = (std::min)(1.0f, Num(c[2]));
        else if (n == "SetVehicleTank") e->fuel = e->fuel < 0 ? e->fuel : Num(c[2]);
        else if (n == "SetVehicleDoorsLocked") e->lock = static_cast<int>(c[2]);
        else if (n == "SetVehicleNeedsKeys") e->keys = c[2] != 0;
        else if (n == "SetBoatAnchor") e->anchored = c[2] != 0;
        else if (n == "SetVehicleRadioStation") {
            const uint64_t* order = reinterpret_cast<const uint64_t*>(c[2]);
            if (!e->noRadio) e->station = order[3] >> 32 == 1 ? static_cast<uint32_t>(order[1] >> 32) : 0;
        }
        else if (n == "ControlLandingGear") e->gear = (c[2] & 1) != 0 ? 3 : 0;
        else if (n == "SetVehicleHasBeenOwnedByPlayer") e->owned = c[2] != 0;
        else if (n == "SetVehicleIsStolen") e->stolen = c[2] != 0;
        else if (n == "LowerRoof") e->says["GetRoofState"] = 2;
        else if (n == "RaiseRoof") e->says["GetRoofState"] = 0;
        else if (n == "StartEntityFire") e->says["IsEntityOnFire"] = 1;
        else if (n == "StopEntityFire") e->says["IsEntityOnFire"] = 0;
        else if (n == "SetVehicleLightSwitch") e->lights = e->lightSwitch = static_cast<int>(c[2]);
        else if (n == "RollDownWindow") e->rolled |= 1 << c[2];
        else if (n == "RollUpWindow") e->rolled &= ~(1 << c[2]);
        else if (n == "SetVehicleInteriorlight") { if (c[2] != 0) e->marks.insert(0xBD3F844Bu); else e->marks.erase(0xBD3F844Bu); }
        else if (n == "SetVehicleSearchlight") e->says["IsVehicleSearchlightOn"] = c[2];
        else if (n == "SetVehicleSirenPattern") { e->pattern = static_cast<int>(c[2]); e->siren = c[2] != 0; }
        else if (n == "SetSirenMuted") e->says["IsSirenAudioOn"] = c[2] != 0 ? 0 : 1;
        else if (n == "SetVehicleDoorShut") e->door[c[2] % 6] = 0;
        else if (n == "RemoveVehicleWindow") e->windows = static_cast<uint16_t>(e->windows | 1u << c[2]);
        else if (n == "ExplodeVehicle") {
            if ((e->proofs & 4) != 0) return;  // nobody knows whether the real one respects them: the worst case
            e->health = 0;
            e->engine = e->body = 0;
            e->dead = true;
            if (c[3] == 0) { const int keep = e->proofs; Explode(7, e->x, e->y, e->z); e->proofs = keep; }
        }
        else if (n == "DamageObjectPart" || n == "BreakWholeObject") e->broken = true;
        else if (n == "TaskReloadWeapon") e->until["IsPedReloading"] = now + 1.5;
        else if (n == "TaskClimb") e->until["IsPedClimbing"] = now + 0.8;
        else if (n == "ForcePedMotionState") { e->strides = c[2] == 0xD827C3DBu; e->warmFrom = e->strides ? now : -1; }
        else if (n == "TaskJump") { if (std::hypot(e->vx, e->vy) >= 2.5f) { e->leapAt = now + knees; e->leapSpeed = spring; } }  // seen in the game: below a run nothing happens
        else if (n == "HidePedWeapons") { if (c[3] != 0) e->weapon = 0; }
        else if (n == "TaskJumpOwn") { if (ownJump) { e->leapAt = now + knees; e->leapSpeed = 1.85f; e->strides = false; } }
        else if (n == "SetPedDesiredMoveBlendRatio") { if (Num(c[2]) <= 0) { e->strides = false; if (stillSpoils) e->leapAt = 0; } }
        else if (n == "TaskJumpTo") { if (e->warmFrom >= 0 && now - e->warmFrom >= warm) { e->leapAt = now + knees; e->leapSpeed = strideSpring; } }
        else if (n == "TaskVehicleDriveWander") { if (Ent* v = Get(c[2])) if (!deafDrivers) v->cruise = Num(c[4]); }
        else if (n == "TaskWanderStandard") { e->walkSpeed = 1.4f; e->walkX = e->x - std::sin(e->yaw) * 900; e->walkY = e->y + std::cos(e->yaw) * 900; }
        else if (n == "SetPedMeleeAction") e->nextBlow = static_cast<uint32_t>(c[2]);
        else if (n == "TaskCombatPed") e->blowFrom = now + 0.1;
    }

    double Rand(double a, double b) { return std::uniform_real_distribution<double>(a, b)(rng); }

    uint64_t Add(bool vehicle, uint64_t model, double x, double y, double yaw) {
        const uint64_t id = ++next;
        Ent& e = ents[id];
        e.vehicle = vehicle;
        e.model = model;
        e.health = vehicle ? 1000 : 200;
        if (vehicle && kitTakes > 0) { e.kitAt = now + kitTakes; e.factory = factory; e.refused = refused; }
        e.x = static_cast<float>(x); e.y = static_cast<float>(y); e.yaw = static_cast<float>(yaw);
        if (!vehicle) e.outfit = 1 + static_cast<uint32_t>(id * 2654435761u % 1000u);  // each game dresses them as it likes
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
            if (e.doorTo != 0 && now >= e.doorAt) { const uint64_t car = e.doorTo; e.doorTo = 0; Sit(kv.first, car, e.doorSeat); }
            if (e.outAt != 0 && now >= e.outAt) { e.outAt = 0; Leave(kv.first); }
            if (const Ent* under = e.on != 0 && kv.first != player ? Get(e.on) : nullptr) {
                const float s = std::sin(under->yaw), q = std::cos(under->yaw);
                e.x = under->x + e.onX * q - e.onY * s; e.y = under->y + e.onX * s + e.onY * q; e.z = under->z + e.onZ;
                e.vx = under->vx; e.vy = under->vy;
                continue;
            }
            if (kv.first == player || e.in != 0 || e.object) continue;
            const double d = std::hypot(e.x - me.x, e.y - me.y);
            if (e.native && !e.mission) {
                if (d > 230) { tooFar.push_back(kv.first); continue; }
                ++(e.vehicle ? cars : peds);
            }
            if (e.vehicle && e.lightSwitch == 0) e.lights = 0;  // it is always day here
            if (e.leapAt != 0 && now >= e.leapAt) { e.leapAt = 0; e.vz = e.leapSpeed; e.leaping = true; ++e.leaps; }
            if (e.drawing != 0 && now >= e.drawnAt) { e.weapon = e.drawing == 0xA2719263u ? 0 : e.drawing; e.drawing = 0; ++slowDraws; }
            if (!e.mission || d < physicsMeters) Move(e, k);
        }
        // Seen in the game, with players: a vehicle without tank explodes at once, whoever took it away.
        std::vector<uint64_t> ruined;
        for (const auto& kv : ents) if (kv.second.vehicle && !kv.second.dead && kv.second.tank <= 0.0f) ruined.push_back(kv.first);
        for (uint64_t id : ruined) { Ent& e = ents[id]; e.dead = true; e.health = 0; e.engine = e.body = 0; ++burst; Explode(7, e.x, e.y, e.z); }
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
        ents[t.ent].object = t.object;
        ents[t.ent].z = t.z;
        ents[t.ent].mission = true;  // like everything that a script creates
        if (t.late) { t.late = false; t.due = 1e18; ++created; return; }
        ents[t.ent].stubborn = t.vehicle && Rand(0, 1) < stubbornRate;
        if (t.vehicle) ents[t.ent].ride = rideOfNew;
        t.state = 5;
        ++created;
    }

    float Surface(const Ent& e) const { return e.water + 0.2f * static_cast<float>(std::sin(now * 1.5)); }

    void Move(Ent& e, float dt) {
        const bool driven = e.vehicle && e.seats.count(0 - 1) != 0;
        if (e.vehicle && driven && (e.native || (e.cruise > 0 && e.engineOn))) {
            // Straight on, with a gentle turn: enough to be somewhere else all the time.
            const float want = e.cruise > 0 ? e.cruise : 11.0f;
            const float speed = std::hypot(e.vx, e.vy) + (want - std::hypot(e.vx, e.vy)) * (std::min)(1.0f, dt);
            e.yaw += 0.05f * dt;
            e.vx = -std::sin(e.yaw) * speed;
            e.vy = std::cos(e.yaw) * speed;
        } else if (e.leaping) {
            // Nothing holds it in the air: it goes as it left the ground, or as it is pushed.
        } else if (!e.vehicle && e.strides && e.walkSpeed <= 0) {
            e.vx = -std::sin(e.yaw) * stride;
            e.vy = std::cos(e.yaw) * stride;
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
        if (e.anchored) { e.vx = e.vy = e.vz = e.wz = 0; return; }
        if (e.water > -1e5f) e.vz += (9.8f + (Surface(e) - e.z) * 15.0f - e.vz * 4.0f) * dt;
        const bool above = e.deck > 0 && e.z >= e.deck;
        e.vz -= 9.8f * dt;
        e.x += e.vx * dt; e.y += e.vy * dt; e.z += e.vz * dt;
        if (e.z < 0) { e.z = 0; e.vz = 0; }
        if (above && e.z < e.deck) { e.z = e.deck; e.vz = 0; }
        if (e.z <= 0 && e.vz <= 0) e.leaping = false;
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

inline World& W(uintptr_t base) { World& w = *reinterpret_cast<World*>(base); w.workMs += 0.002; return w; }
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
    if (e && e->in != 0) return Vec3{};  // nobody knows what the real one says of whoever sits: the worst case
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
inline NativeHandle GetVehiclePedIsEntering(uintptr_t b, NativeHandle h) { const Ent* e = E(b, h); return e && e->doorTo != 0 ? H(e->doorTo) : h.lo == W(b).player ? H(W(b).entering) : NativeHandle{}; }
inline int32_t GetSeatPedIsTryingToEnter(uintptr_t b, NativeHandle h) { const Ent* e = E(b, h); return e && e->doorTo != 0 ? e->doorSeat : -3; }
inline int32_t GetSeatPedIsUsing(uintptr_t b, NativeHandle h) { const Ent* e = E(b, h); if (e) if (const Ent* v = W(b).Get(e->in)) for (const auto& s : v->seats) if (s.second == h.lo) return s.first; return -3; }
inline void TaskEnterVehicle(uintptr_t b, NativeHandle h, NativeHandle v, int32_t, int32_t seat, float, int32_t) { if (Ent* e = E(b, h)) { e->doorTo = v.lo; e->doorSeat = seat; e->doorAt = W(b).now + 2.0; W(b).Note("TaskEnterVehicle", h.lo, {v.lo, static_cast<uint64_t>(seat)}); } }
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
inline float GetVehicleEngineHealth(uintptr_t b, NativeHandle h) { const Ent* e = E(b, h); return e ? e->engine : 1; }
inline float GetVehicleBodyHealth(uintptr_t b, NativeHandle h) { const Ent* e = E(b, h); return e ? e->body : 1; }
inline void SetVehicleEngineHealth(uintptr_t b, NativeHandle h, float v) { if (Ent* e = E(b, h)) { ++e->records; e->engine = (std::max)(0.0f, (std::min)(1.0f, v)); } }
// The real one is read back like this (0x01A9C9C0).
inline void SetVehicleBodyHealth(uintptr_t b, NativeHandle h, float v) { if (Ent* e = E(b, h)) { ++e->records; if (!e->deaf) e->body = 0.2f + 0.8f * (std::max)(0.0f, (std::min)(1.0f, v)); } }
inline bool IsVehicleTyreBurst(uintptr_t b, NativeHandle h, int32_t w, bool = false) { const Ent* e = E(b, h); return e && (e->tyres >> w & 1) != 0; }
inline void SetVehicleTyreBurst(uintptr_t b, NativeHandle h, int32_t w, bool = true, float = 1000.0f) { if (Ent* e = E(b, h)) e->tyres = static_cast<uint8_t>(e->tyres | 1u << w); }
inline void SmashVehicleWindow(uintptr_t b, NativeHandle h, int32_t w) { if (Ent* e = E(b, h)) e->windows = static_cast<uint16_t>(e->windows | 1u << w); }
inline void ApplyDamageToPed(uintptr_t b, NativeHandle h, int32_t d, NativeHandle by, uint32_t, int32_t bone = -1) { if (Ent* e = E(b, h)) { e->health = (std::max)(0, e->health - d); e->hitBone = bone; if (by.IsValid()) e->hurtBy = by.lo; } }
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
inline bool IsModelAPed64(uintptr_t, uint64_t m) { return m == kFakePeds[0] || m == kFakePeds[1] || m == kFakeDog; }
inline void RequestModel64(uintptr_t b, uint64_t m) { W(b).models.emplace(m, W(b).now + 0.15); }
inline bool HasModelLoaded64(uintptr_t b, uint64_t m) { const auto it = W(b).models.find(m); return it != W(b).models.end() && W(b).now >= it->second; }
inline uint64_t FakeCreate(uintptr_t b, bool vehicle, uint64_t m, float x, float y, float z, float yaw) {
    World& w = W(b);
    w.workMs += 2;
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
inline uint64_t CreateObjectAsync(uintptr_t b, uint64_t m, float x, float y, float z, int32_t) {
    const uint64_t task = FakeCreate(b, false, m, x, y, z, 0);
    W(b).tasks[FakeSlot(W(b), task)].object = true;
    return task;
}
inline bool ReadCompletedPedTask(uintptr_t b, uint64_t id, NativeHandle& out, uint8_t& state) {
    const auto it = W(b).tasks.find(FakeSlot(W(b), id));
    state = it == W(b).tasks.end() ? 0 : it->second.state;
    out = state == 5 ? H(it->second.ent) : NativeHandle{};
    return state == 5;
}

inline int FakeNear(uintptr_t b, bool vehicle, const Vec3& c, float r, NativeHandle* out, int max) {
    int n = 0;
    for (const auto& kv : W(b).ents) {
        if (kv.second.vehicle != vehicle || kv.second.object || n >= max) continue;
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
inline void SetEntityCoordsNoOffset(uintptr_t b, NativeHandle h, float x, float y, float z) { if (Ent* e = E(b, h)) { e->x = x; e->y = y; e->z = z; e->vx = e->vy = e->vz = 0; e->leapAt = 0; e->in = 0; } }  // whoever sits may come out: the worst case
inline void SetEntityCollision(uintptr_t, NativeHandle, bool, bool = true, bool = false) {}
inline void SetEntityHeading(uintptr_t b, NativeHandle h, float v) { if (Ent* e = E(b, h)) e->yaw = v; }
inline void SetEntityRotation(uintptr_t b, NativeHandle h, float p, float r, float y, int32_t = 2) { if (Ent* e = E(b, h)) { e->pitch = p; e->roll = r; e->yaw = y; } }
inline void SetEntityVelocity(uintptr_t b, NativeHandle h, float x, float y, float z) { if (Ent* e = E(b, h)) if (!e->stubborn) { e->vx = x; e->vy = y; e->vz = z; } }
inline void SetEntityAngularVelocity(uintptr_t b, NativeHandle h, float, float, float z) { if (Ent* e = E(b, h)) e->wz = z; }
inline void SetPedIntoVehicle(uintptr_t b, NativeHandle p, NativeHandle v, int32_t seat) { W(b).Sit(p.lo, v.lo, seat); }
inline void TaskWarpPedIntoVehicle(uintptr_t b, NativeHandle p, NativeHandle v, int32_t seat) { W(b).Sit(p.lo, v.lo, seat); }
inline void ClearPedTasksImmediately(uintptr_t b, NativeHandle p, bool = false, bool = false) { W(b).Leave(p.lo); if (Ent* e = E(b, p)) { e->walkSpeed = 0; e->leapAt = 0; e->gunUntil = 0; } }
inline void TaskGoStraightToCoord(uintptr_t b, NativeHandle p, float x, float y, float, float blend, int32_t, float, bool = true) {
    if (Ent* e = E(b, p)) { e->gunUntil = 0; e->walkX = x; e->walkY = y; e->walkSpeed = blend <= 2.0f ? 1.6f + (blend - 1.0f) * 2.9f : 4.5f + (blend - 2.0f) * 2.5f; }
}
inline void TaskFleePed(uintptr_t, NativeHandle, NativeHandle, int32_t = 0, uint64_t = 0) {}
inline void TaskStartScenarioInPlace(uintptr_t, NativeHandle, uint32_t) {}
inline void SetVehicleEngineOn(uintptr_t b, NativeHandle h, bool v, bool = true, bool = false) { if (Ent* e = E(b, h)) e->engineOn = v; }
inline void SetVehicleSiren(uintptr_t b, NativeHandle h, bool v) { if (Ent* e = E(b, h)) { e->siren = v; e->pattern = v ? 1 : 0; } }
inline void SetVehicleForwardSpeed(uintptr_t, NativeHandle, float, bool = false) {}
inline void SetVehicleBrakeLights(uintptr_t, NativeHandle, bool) {}
inline void SetVehicleFullbeam(uintptr_t b, NativeHandle h, bool v) { if (Ent* e = E(b, h)) { if (v) e->marks.insert(0xE3A0BAC9u); else e->marks.erase(0xE3A0BAC9u); } }
inline void SetVehicleHandbrake(uintptr_t, NativeHandle, bool) {}
inline void SetVehicleLights(uintptr_t b, NativeHandle h, int32_t mode) { if (Ent* e = E(b, h)) { if (mode == 1 || mode == 2) e->lights = mode; W(b).Note("Lights", h.lo, {static_cast<uint64_t>(mode)}); } }
inline void SetVehicleSteerBias(uintptr_t, NativeHandle, float) {}
inline void SetBlockingOfNonTemporaryEvents(uintptr_t, NativeHandle, bool) {}
inline void SetPedFleeAttributes(uintptr_t, NativeHandle, int32_t, bool) {}
inline void SetPedCanRagdoll(uintptr_t, NativeHandle, bool) {}
constexpr int32_t kBoneHead = bones::kHead, kNoBone = -1;
inline int32_t GetPedLastDamageBone(uintptr_t b, NativeHandle h) { const Ent* e = E(b, h); return e ? e->hitBone : kNoBone; }
inline Vec3 GetPedBoneCoords(uintptr_t b, NativeHandle h, int32_t, float, float, float) {
    const Ent* e = E(b, h);
    if (!e) return {};
    const auto low = e->says.find("HeadAbove");
    return {e->x, e->y, e->z + (low == e->says.end() ? 0.65f : World::Num(low->second)), 0};
}
inline Vec3 GetGameplayCamCoord(uintptr_t b) { return {W(b).camX, W(b).camY, W(b).camZ, 0}; }
inline Vec3 GetGameplayCamRot(uintptr_t b, int32_t = 2) { return {W(b).camPitch, 0, W(b).camYaw, 0}; }
inline int32_t GetPlayerWantedLevel(uintptr_t b, NativeHandle) { return W(b).wantedLevel; }
inline bool IsPedShooting(uintptr_t b, NativeHandle h) { const Ent* e = E(b, h); return e && e->shooting; }
inline bool IsPedRagdoll(uintptr_t b, NativeHandle h) { const Ent* e = E(b, h); return e && e->ragdoll; }
inline int32_t GetPedArmour(uintptr_t b, NativeHandle h, int32_t = 0) { const Ent* e = E(b, h); return e ? e->armour : 0; }
inline void SetPedArmour(uintptr_t b, NativeHandle h, float v) { if (Ent* e = E(b, h)) e->armour = static_cast<int>(v); }
inline void ResurrectPed(uintptr_t b, NativeHandle h) { if (Ent* e = E(b, h)) { e->dead = false; e->health = 200; } }
inline void SetEntityInvincible(uintptr_t, NativeHandle, bool) {}
inline bool IsWeaponValid(uintptr_t, uint32_t w) { return w != 0; }
inline uint32_t GetCurrentPedWeapon(uintptr_t b, NativeHandle h) { const Ent* e = E(b, h); return e ? e->weapon : 0; }
inline bool HasPedGotWeapon(uintptr_t b, NativeHandle h, uint32_t w) { const Ent* e = E(b, h); return e && e->weapons.count(w) != 0; }
inline void SetCurrentPedWeapon(uintptr_t b, NativeHandle h, uint32_t w, bool now = true) {
    Ent* e = E(b, h);
    const bool none = w == 0xA2719263u;
    if (!e || (none ? W(b).handsStay : e->weapons.count(w) == 0)) return;
    if (now) { e->drawing = 0; e->weapon = none ? 0 : w; }
    else if (W(b).drawTakes >= 0) { e->drawing = w; e->drawnAt = W(b).now + W(b).drawTakes; }
}
inline uint64_t GiveWeaponToPedAsync(uintptr_t b, NativeHandle h, uint32_t w, int32_t, int32_t, bool toHand = true) { if (Ent* e = E(b, h)) { e->weapons.insert(w); if (toHand) e->weapon = w; W(b).Note("GiveWeapon", h.lo, {w}); } return 1; }
inline void ClearPedTasks(uintptr_t b, NativeHandle h, bool = false) { if (Ent* e = E(b, h)) { e->gunUntil = 0; e->walkSpeed = 0; e->leapAt = 0; e->doorTo = 0; if (Ent* v = W(b).Get(e->in)) v->cruise = 0; W(b).Note("ClearPedTasks", h.lo); } }
/// Like in the game: it changes the task of whoever is already aiming, and nobody else hears it.
inline void TaskForceShootAtCoord(uintptr_t b, NativeHandle h, const Vec3& at, int32_t ms = 350, uint32_t = 0, bool = true) {
    Ent* e = E(b, h);
    if (e == nullptr || W(b).now >= e->gunUntil) { W(b).Note("ShootInVain", h.lo); return; }
    W(b).Note("Shoot", h.lo, {World::Bits(at.x), World::Bits(at.y)});
    if (ms > 0) e->gunUntil = W(b).now + ms / 1000.0;
    W(b).Shot(h.lo, at.x, at.y);
}
inline bool IsVehicleWindowIntact(uintptr_t b, NativeHandle h, int32_t w) { const Ent* e = E(b, h); return e && (e->windows >> w & 1) == 0; }
inline bool IsVehicleDoorBroken(uintptr_t b, NativeHandle h, int32_t d) { const Ent* e = E(b, h); return e != nullptr && (e->doors >> d & 1) != 0; }
/// Like in the game: with a piece, it breaks the whole car in parts.
inline void SetVehicleDoorBroken(uintptr_t b, NativeHandle h, int32_t d, bool deleteDoor = false) {
    if (Ent* e = E(b, h)) { e->doors = static_cast<uint8_t>(e->doors | 1u << d); W(b).Note(deleteDoor ? "DoorGone" : "DoorInPieces", h.lo); }
}
inline void SetVehicleDoorOpen(uintptr_t b, NativeHandle h, int32_t d, bool = false, bool = false) { if (Ent* e = E(b, h)) { e->door[d % 6] = 1; W(b).Note("DoorOpen", h.lo); } }
inline void SetVehicleIndicatorLights(uintptr_t b, NativeHandle h, bool left, bool on) {
    const uint32_t mark = left ? 0xE91D4563u : 0xF9C8D7FCu;
    if (Ent* e = E(b, h)) { if (on) e->marks.insert(mark); else e->marks.erase(mark); }
}
inline void SetVehicleFixed(uintptr_t b, NativeHandle h) { if (Ent* e = E(b, h)) { e->health = 1000; e->dead = false; e->windows = 0; e->bent.clear(); e->loose.clear(); W(b).Note("Fixed", h.lo); } }
inline void ApplyVehicleSirenParts(uintptr_t, NativeHandle) {}
inline bool ReadVehicleCustomItemsSeh(uintptr_t b, NativeHandle h, uint32_t* out, size_t max, size_t& n) {
    n = 0;
    if (Ent* e = E(b, h)) {
        if (e->kitAt != 0 && W(b).now >= e->kitAt) { e->kitAt = 0; e->look = e->factory; }
        for (uint32_t v : e->look) if (n < max) out[n++] = v;
    }
    return true;
}
inline bool ReadVehiclePresetSeh(uintptr_t, NativeHandle, uint32_t& p) { p = 0; return true; }
inline bool ApplyVehiclePreset(uintptr_t, NativeHandle, uint32_t) { return true; }
inline void SyncVehicleCustomItems(uintptr_t b, NativeHandle h, const uint32_t* v, size_t n) { if (Ent* e = E(b, h)) {
    W(b).workMs += 2;
    ++e->painted;
    if (e->kitAt != 0) { if (W(b).now < e->kitAt) return; e->kitAt = 0; }
    e->look.clear();
    for (size_t i = 0; i < n; ++i) if (v[i] != e->refused || v[i] == 0) e->look.push_back(v[i]);
} }
struct OutfitAsset {
    uint32_t w[3]{};
    bool Plausible() const { return w[0] != 0 && (w[2] >> 24) == 0xFFu && (w[2] & 0xFu) == 4u; }
    bool operator==(const OutfitAsset& o) const { return w[0] == o.w[0] && w[1] == o.w[1] && w[2] == o.w[2]; }
};
inline bool CapturePedOutfitItems(uintptr_t b, NativeHandle h, std::vector<uint64_t>& out, std::vector<OutfitAsset>* assets = nullptr) {
    const Ent* e = E(b, h);
    if (e == nullptr) return false;
    // Piece by piece only half of them turn out right.
    out = {e->outfit * 10ull + 1, e->outfit * 10ull + 2, (e->pieces != 0 ? e->pieces : e->outfit) * 10ull + 3, (e->pieces != 0 ? e->pieces : e->outfit) * 10ull + 4};
    if (assets != nullptr) *assets = {OutfitAsset{{e->outfit, 7, 0xFF000004u}}};
    return true;
}
inline bool ApplyPedOutfitItems(uintptr_t b, NativeHandle h, const std::vector<uint64_t>& v) { if (Ent* e = E(b, h); e != nullptr && !v.empty()) { e->pieces = static_cast<uint32_t>(v[0] / 10); return true; } return false; }
/// They take a moment to load.
inline bool StreamOutfitAsset(uintptr_t b, const OutfitAsset& a) { World& w = W(b); if (w.noOutfits) return false; w.outfits.emplace(a.w[0], w.now + 0.3); return true; }
inline bool IsOutfitAssetLoaded(uintptr_t b, const OutfitAsset& a) { const auto it = W(b).outfits.find(a.w[0]); return it != W(b).outfits.end() && W(b).now >= it->second; }
inline bool WearOutfitAsset(uintptr_t b, NativeHandle h, const OutfitAsset& a) { Ent* e = E(b, h); if (e == nullptr || !IsOutfitAssetLoaded(b, a)) return false; e->outfit = a.w[0]; e->pieces = 0; return true; }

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
        s.engHp = static_cast<int32_t>(std::lround(e->engine * 1000.0f));
        s.bodyHp = static_cast<int32_t>(std::lround(e->body * 1000.0f));
        s.tyreMask = e->tyres; s.doorMask = e->doors; s.winMask = static_cast<uint8_t>(e->windows);
        return true;
    }
    void ApplyVehicleVisualDamageIncremental(abi::NativeHandle h, const VehicleVisualDamageState& t, VehicleVisualDamageState& applied) {
        abi::Ent* e = abi::E(base_, h);
        if (!e) return;
        e->engine = static_cast<float>(t.engHp) / 1000.0f;
        e->body = static_cast<float>(t.bodyHp) / 1000.0f;
        e->tyres = t.tyreMask; e->doors = t.doorMask; e->windows = static_cast<uint16_t>((e->windows & 0xFF00u) | t.winMask);
        applied = t;
    }

private:
    uintptr_t base_;
};

}  // namespace scarlett::backend
