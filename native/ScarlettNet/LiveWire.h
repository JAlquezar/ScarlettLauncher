// SPDX-License-Identifier: Apache-2.0
// Messages of the full synchronization: what each player does, the fights of the characters, the extra state of the vehicles
// and what happens in the world. Same bytes as Snet2LiveWire.cs in ScarlettServer; both sides share test vectors.
#pragma once

#include "EntityWire.h"

namespace scarlett::live {

using ent::Bytes;

enum class Tag : uint8_t { Hello = 0x23, PlayerAct = 0x24, WorldEvent = 0x25, NpcAct = 0x26, NpcHit = 0x27, VehicleAct = 0x28 };
inline bool IsLiveTag(uint8_t tag) { return tag >= 0x23 && tag <= 0x28; }
constexpr uint8_t kVersion = 1;

/// Offer of the server, and the answer of the client. Without the answer nothing else is sent.
struct Hello { uint8_t version = kVersion; bool on = false; uint32_t generation = 0; };

/// What the body does. Only one at a time, and it decides who moves the copy.
enum class Move : uint8_t { Normal = 0, Jump = 1, Climb = 2, Ladder = 3, Fall = 4, Ragdoll = 5, Swim = 6, Dive = 7, FreeFall = 8, Parachute = 9, Cover = 10, Last = 10 };

constexpr uint16_t kActCrouch = 1, kActReload = 2, kActDriveBy = 4, kActStrike = 8, kActHorn = 16, kActFiring = 32;

struct PlayerAct {
    std::string player;                // written by the server
    uint32_t seq = 0;
    Move move = Move::Normal;
    uint16_t flags = 0;
    uint8_t jumps = 0, climbs = 0, reloads = 0, strikes = 0;  // each one adds one: a lost message does not lose the action
    double x = 0, y = 0, z = 0, heading = 0;                  // where the movement began
    uint32_t strike = 0;                                      // the blow, with the number that the game gives it
    std::string targetPlayer;
    uint32_t targetNet = 0;
    uint32_t scenario = 0;
    double aimX = 0, aimY = 0, aimZ = 0;                      // where it looks, or shoots from a vehicle
};

enum class Event : uint8_t { Blast = 1, Thrown = 2, ObjectBroken = 3, Last = 3 };

struct WorldEvent {
    std::string player;                // written by the server
    uint32_t id = 0;
    Event kind = Event::Blast;
    uint32_t what = 0;                 // type of the explosion, or weapon
    uint64_t model = 0;                // of the object
    double x = 0, y = 0, z = 0;
    double vx = 0, vy = 0, vz = 0;
};

constexpr uint16_t kNpcAiming = 1, kNpcFiring = 2, kNpcStrike = 4, kNpcReload = 8, kNpcCover = 16;

struct NpcAct {
    uint32_t netId = 0, seq = 0;
    uint16_t flags = 0;
    uint8_t shots = 0, strikes = 0;
    uint32_t weapon = 0, strike = 0;
    std::string targetPlayer;
    uint32_t targetNet = 0;
    double aimX = 0, aimY = 0, aimZ = 0;
};

/// A character that this computer simulates hurt another player.
struct NpcHit { uint32_t netId = 0; std::string victim; uint32_t weapon = 0; uint16_t amount = 0; };

constexpr uint32_t kCarLeft = 1, kCarRight = 2, kCarLights = 4, kCarHighBeam = 8, kCarSirenAudio = 32, kCarRoofDown = 64,
                   kCarFire = 128, kCarWreck = 256;
constexpr int kDoors = 6, kWindows = 12;

struct VehicleAct {
    uint32_t netId = 0, seq = 0, flags = 0;
    uint8_t doors[kDoors]{};           // how open, 0 to 255
    uint16_t windows = 0;              // one bit for each one that is gone
    uint8_t dirt = 0, tank = 255;
};

namespace detail {
using ent::detail::Reader;
using ent::detail::Writer;
inline void Place(Writer& w, double x, double y, double z) { w.Mm(x); w.Mm(y); w.Mm(z); }
inline void Place(Reader& r, double& x, double& y, double& z) { x = r.I32() * 0.001; y = r.I32() * 0.001; z = r.I32() * 0.001; }
}  // namespace detail

inline Bytes Encode(const Hello& m) {
    detail::Writer w;
    w.U8(m.version); w.U8(m.on ? 1 : 0); w.U32(m.generation);
    return std::move(w.b);
}
inline Bytes Encode(const PlayerAct& m) {
    detail::Writer w;
    w.Peer(m.player); w.U32(m.seq); w.U8(static_cast<uint8_t>(m.move)); w.U16(m.flags);
    w.U8(m.jumps); w.U8(m.climbs); w.U8(m.reloads); w.U8(m.strikes);
    detail::Place(w, m.x, m.y, m.z); w.Heading(m.heading);
    w.U32(m.strike); w.Peer(m.targetPlayer); w.U32(m.targetNet); w.U32(m.scenario);
    detail::Place(w, m.aimX, m.aimY, m.aimZ);
    return std::move(w.b);
}
inline Bytes Encode(const WorldEvent& m) {
    detail::Writer w;
    w.Peer(m.player); w.U32(m.id); w.U8(static_cast<uint8_t>(m.kind)); w.U32(m.what); w.U64(m.model);
    detail::Place(w, m.x, m.y, m.z);
    w.Centi(m.vx); w.Centi(m.vy); w.Centi(m.vz);
    return std::move(w.b);
}
inline Bytes Encode(const NpcAct& m) {
    detail::Writer w;
    w.U32(m.netId); w.U32(m.seq); w.U16(m.flags); w.U8(m.shots); w.U8(m.strikes); w.U32(m.weapon); w.U32(m.strike);
    w.Peer(m.targetPlayer); w.U32(m.targetNet);
    detail::Place(w, m.aimX, m.aimY, m.aimZ);
    return std::move(w.b);
}
inline Bytes Encode(const NpcHit& m) {
    detail::Writer w;
    w.U32(m.netId); w.Peer(m.victim); w.U32(m.weapon); w.U16(m.amount);
    return std::move(w.b);
}
inline Bytes Encode(const VehicleAct& m) {
    detail::Writer w;
    w.U32(m.netId); w.U32(m.seq); w.U32(m.flags);
    for (uint8_t d : m.doors) w.U8(d);
    w.U16(m.windows); w.U8(m.dirt); w.U8(m.tank);
    return std::move(w.b);
}

inline bool Decode(const Bytes& b, Hello& m) {
    detail::Reader r(b.data(), b.size());
    m.version = r.U8(); m.on = r.U8() == 1; m.generation = r.U32();
    return r.Ok() && m.version != 0;
}
inline bool Decode(const Bytes& b, PlayerAct& m) {
    detail::Reader r(b.data(), b.size());
    m.player = r.Peer(); m.seq = r.U32();
    const uint8_t move = r.U8();
    m.move = static_cast<Move>(move); m.flags = r.U16();
    m.jumps = r.U8(); m.climbs = r.U8(); m.reloads = r.U8(); m.strikes = r.U8();
    detail::Place(r, m.x, m.y, m.z); m.heading = r.U16() * (ent::detail::kTwoPi / 65536.0);
    m.strike = r.U32(); m.targetPlayer = r.Peer(); m.targetNet = r.U32(); m.scenario = r.U32();
    detail::Place(r, m.aimX, m.aimY, m.aimZ);
    return r.Ok() && move <= static_cast<uint8_t>(Move::Last);
}
inline bool Decode(const Bytes& b, WorldEvent& m) {
    detail::Reader r(b.data(), b.size());
    m.player = r.Peer(); m.id = r.U32();
    const uint8_t kind = r.U8();
    m.kind = static_cast<Event>(kind); m.what = r.U32(); m.model = r.U64();
    detail::Place(r, m.x, m.y, m.z);
    m.vx = r.I16() * 0.01; m.vy = r.I16() * 0.01; m.vz = r.I16() * 0.01;
    return r.Ok() && kind >= 1 && kind <= static_cast<uint8_t>(Event::Last);
}
inline bool Decode(const Bytes& b, NpcAct& m) {
    detail::Reader r(b.data(), b.size());
    m.netId = r.U32(); m.seq = r.U32(); m.flags = r.U16(); m.shots = r.U8(); m.strikes = r.U8(); m.weapon = r.U32(); m.strike = r.U32();
    m.targetPlayer = r.Peer(); m.targetNet = r.U32();
    detail::Place(r, m.aimX, m.aimY, m.aimZ);
    return r.Ok();
}
inline bool Decode(const Bytes& b, NpcHit& m) {
    detail::Reader r(b.data(), b.size());
    m.netId = r.U32(); m.victim = r.Peer(); m.weapon = r.U32(); m.amount = r.U16();
    return r.Ok();
}
inline bool Decode(const Bytes& b, VehicleAct& m) {
    detail::Reader r(b.data(), b.size());
    m.netId = r.U32(); m.seq = r.U32(); m.flags = r.U32();
    for (uint8_t& d : m.doors) d = r.U8();
    m.windows = r.U16(); m.dirt = r.U8(); m.tank = r.U8();
    return r.Ok();
}

}  // namespace scarlett::live
