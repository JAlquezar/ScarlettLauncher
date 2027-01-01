// SPDX-License-Identifier: Apache-2.0
// Messages of the full synchronization: what each player does, the fights of the characters, the extra state of the vehicles
// and what happens in the world. Same bytes as Snet2LiveWire.cs in ScarlettServer; both sides share test vectors.
#pragma once

#include "EntityWire.h"

#include <cstring>

namespace scarlett::live {

using ent::Bytes;

enum class Tag : uint8_t { Hello = 0x23, PlayerAct = 0x24, WorldEvent = 0x25, NpcAct = 0x26, NpcHit = 0x27, VehicleAct = 0x28, VehicleShape = 0x29, ObjectMove = 0x2A,
                          Posture = 0x2C, PlayerCard = 0x2E, NpcPosture = 0x30 };
inline bool IsLiveTag(uint8_t tag) { return (tag >= 0x23 && tag <= 0x2A) || tag == 0x2C || tag == 0x2E || tag == 0x30; }
constexpr uint8_t kVersion = 3;

/// Parts that the server can switch off one by one.
constexpr uint32_t kPartDents = 1, kPartBlows = 2, kPartObjects = 4, kPartRiding = 8, kPartMarks = 16, kPartRooms = 32, kPartCrashes = 64, kPartGlass = 128, kPartRunning = 256, kPartPosture = 512, kPartFaces = 1024, kPartBoarding = 2048,
                   kPartContact = 4096, kPartCabin = 8192, kPartFuel = 16384, kPartPapers = 32768, kPartCraft = 65536, kPartShare = 131072, kPartGuards = 262144, kPartLights = 524288,
                   kPartPolice = 1048576, kPartShops = 2097152, kPartStory = 4194304, kPartDoors = 8388608,
                   kPartSky = 16777216, kPartPopulation = 67108864, kPartPlaced = 134217728, kPartTies = 268435456, kPartArms = 536870912,  // the one between the first two is only of the server
                   kPartTasks = 1073741824u, kPartRadio = 2147483648u;
constexpr uint64_t kPartPeople = 1ull << 32, kPartCrashcam = 1ull << 33;

/// Offer of the server, and the answer of the client. Without the answer nothing else is sent.
struct Hello { uint8_t version = kVersion; bool on = false; uint32_t generation = 0; uint64_t off = 0; };

/// The short number with which the server names a player in what it says many times each second. What comes after it in the
/// message is for later versions, and it is not looked at.
struct PlayerCard { uint16_t slot = 0; std::string player; };

/// What the body does. Only one at a time, and it decides who moves the copy.
enum class Move : uint8_t { Normal = 0, Jump = 1, Climb = 2, Ladder = 3, Fall = 4, Ragdoll = 5, Swim = 6, Dive = 7, FreeFall = 8, Parachute = 9, Cover = 10, Last = 10 };

constexpr uint16_t kActCrouch = 1, kActReload = 2, kActDriveBy = 4, kActStrike = 8, kActHorn = 16, kActFiring = 32, kActBurning = 64, kActBloody = 128,
                   kActTorch = 256, kActIndoors = 512;

/// At the door of a vehicle.
enum class Board : uint8_t { None = 0, In = 1, Out = 2, Last = 2 };
constexpr int32_t kMostSeats = 16;

struct PlayerAct {
    std::string player;                // written by the server
    uint32_t seq = 0;
    Move move = Move::Normal;
    uint16_t flags = 0;
    uint8_t jumps = 0, climbs = 0, reloads = 0, strikes = 0;  // each one adds one: a lost message does not lose the action
    double x = 0, y = 0, z = 0, heading = 0;                  // where the movement began
    uint32_t strike = 0;                                      // the blow, with the number that the game gives it
    uint32_t strikeSet = 0;                                   // the animations it comes from: 0 until its own game chose them
    std::string targetPlayer;
    uint32_t targetNet = 0;
    uint32_t scenario = 0;
    double aimX = 0, aimY = 0, aimZ = 0;                      // where it looks, or shoots from a vehicle
    uint8_t wet = 0;
    uint32_t ride = 0;                                        // vehicle it stands on, and where on it
    double rideX = 0, rideY = 0, rideZ = 0, rideTurn = 0;
    Board board = Board::None;                                // behind the rest: who does not know it does not read it
    uint32_t boardCar = 0;
    uint8_t boardSeat = 0;                                    // 0 is the driver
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
    uint32_t weapon = 0, strike = 0, strikeSet = 0;
    std::string targetPlayer;
    uint32_t targetNet = 0;
    double aimX = 0, aimY = 0, aimZ = 0;
};

/// A character that this computer simulates hurt another player.
struct NpcHit { uint32_t netId = 0; std::string victim; uint32_t weapon = 0; uint16_t amount = 0; };

constexpr uint32_t kCarLeft = 1, kCarRight = 2, kCarLights = 4, kCarHighBeam = 8, kCarSirenAudio = 32, kCarRoofDown = 64,
                   kCarFire = 128, kCarWreck = 256, kCarAlarm = 512,
                   kCarCabin = 1024, kCarSearchlight = 2048,
                   kCarPattern = 7u << 12,    // how the lights of its siren turn, 0 to 5
                   kCarRolled = 15u << 16,    // one bit for each window that is down
                   kCarLock = 15u << 20,      // the number that the game has for how its doors are shut
                   kCarGearUp = 1u << 24,     // the wheels of an aircraft, when they are inside
                   kCarExtras = kCarCabin | kCarSearchlight | kCarPattern | kCarRolled;
constexpr int kDoors = 6, kWindows = 12;

/// The radio of a vehicle. The songs go with the clock of the server, so nobody has to say again and again where one is.
struct Radio {
    uint32_t station = 0;              // its name, or the one of having it turned off. Zero: it is not known, and it is nobody's business
    uint32_t list = 0, song = 0;       // both zero while somebody speaks, and when the clock is not known
    uint32_t began = 0;                // when it was at the beginning: the last 32 bits of the milliseconds of the server
};

struct VehicleAct {
    uint32_t netId = 0, seq = 0, flags = 0;
    uint8_t doors[kDoors]{};           // how open, 0 to 255
    uint16_t windows = 0;              // one bit for each one that is gone
    uint8_t dirt = 0, tank = 255;
    uint8_t fuel = 255;                // from 0 to 254, and 255 when it has none. Behind the rest, as what follows: who does not know it does not read it
    char plate[8]{};                   // as the game shows it, or all zeros
    Radio radio;
};

/// An object of the map that somebody pushed. Its model and its first place say which one it is.
struct ObjectMove {
    std::string player;                // written by the server
    uint32_t seq = 0;
    bool rest = false;                 // it does not move any more
    uint64_t model = 0;
    double homeX = 0, homeY = 0, homeZ = 0, x = 0, y = 0, z = 0;
    double pitch = 0, roll = 0, yaw = 0;  // degrees
};

namespace detail {
using ent::detail::Reader;
using ent::detail::Writer;
inline void Place(Writer& w, double x, double y, double z) { w.Mm(x); w.Mm(y); w.Mm(z); }
inline void Place(Reader& r, double& x, double& y, double& z) { x = r.I32() * 0.001; y = r.I32() * 0.001; z = r.I32() * 0.001; }
}  // namespace detail

inline Bytes Encode(const Hello& m) {
    detail::Writer w;
    w.U8(m.version); w.U8(m.on ? 1 : 0); w.U32(m.generation); w.U32(static_cast<uint32_t>(m.off));
    if (m.off >> 32 != 0) w.U32(static_cast<uint32_t>(m.off >> 32));  // whoever does not know these parts does not read them
    return std::move(w.b);
}
inline Bytes Encode(const PlayerAct& m) {
    detail::Writer w;
    w.Peer(m.player); w.U32(m.seq); w.U8(static_cast<uint8_t>(m.move)); w.U16(m.flags);
    w.U8(m.jumps); w.U8(m.climbs); w.U8(m.reloads); w.U8(m.strikes);
    detail::Place(w, m.x, m.y, m.z); w.Heading(m.heading);
    w.U32(m.strike); w.U32(m.strikeSet); w.Peer(m.targetPlayer); w.U32(m.targetNet); w.U32(m.scenario);
    detail::Place(w, m.aimX, m.aimY, m.aimZ);
    w.U8(m.wet); w.U32(m.ride);
    if (m.ride != 0) { w.Centi(m.rideX); w.Centi(m.rideY); w.Centi(m.rideZ); w.Heading(m.rideTurn); }
    if (m.board != Board::None) { w.U8(static_cast<uint8_t>(m.board)); w.U32(m.boardCar); w.U8(m.boardSeat); }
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
    w.U32(m.netId); w.U32(m.seq); w.U16(m.flags); w.U8(m.shots); w.U8(m.strikes); w.U32(m.weapon); w.U32(m.strike); w.U32(m.strikeSet);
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
    w.U8(m.fuel);
    for (const char c : m.plate) w.U8(static_cast<uint8_t>(c));
    if (m.radio.station != 0) w.U32(m.radio.station);
    if (m.radio.station != 0 && m.radio.song != 0) { w.U32(m.radio.list); w.U32(m.radio.song); w.U32(m.radio.began); }
    return std::move(w.b);
}
inline Bytes Encode(const ObjectMove& m) {
    detail::Writer w;
    w.Peer(m.player); w.U32(m.seq); w.U8(m.rest ? 1 : 0); w.U64(m.model);
    detail::Place(w, m.homeX, m.homeY, m.homeZ);
    detail::Place(w, m.x, m.y, m.z);
    w.Centi(m.pitch); w.Centi(m.roll); w.Centi(m.yaw);
    return std::move(w.b);
}

inline Bytes Encode(const PlayerCard& m) {
    detail::Writer w;
    w.U16(m.slot); w.Peer(m.player);
    return std::move(w.b);
}
inline bool Decode(const Bytes& b, PlayerCard& m) {
    detail::Reader r(b.data(), b.size());
    m.slot = r.U16(); m.player = r.Peer();
    return r.Ok() && m.slot != 0 && !m.player.empty();
}

inline bool Decode(const Bytes& b, Hello& m) {
    detail::Reader r(b.data(), b.size());
    m.version = r.U8(); m.on = r.U8() == 1; m.generation = r.U32();
    if (m.version >= 2) m.off = r.U32();
    if (b.size() >= 14) m.off |= static_cast<uint64_t>(r.U32()) << 32;
    return r.Ok() && m.version != 0;
}
inline bool Decode(const Bytes& b, PlayerAct& m) {
    detail::Reader r(b.data(), b.size());
    m.player = r.Peer(); m.seq = r.U32();
    const uint8_t move = r.U8();
    m.move = static_cast<Move>(move); m.flags = r.U16();
    m.jumps = r.U8(); m.climbs = r.U8(); m.reloads = r.U8(); m.strikes = r.U8();
    detail::Place(r, m.x, m.y, m.z); m.heading = r.U16() * (ent::detail::kTwoPi / 65536.0);
    m.strike = r.U32(); m.strikeSet = r.U32(); m.targetPlayer = r.Peer(); m.targetNet = r.U32(); m.scenario = r.U32();
    detail::Place(r, m.aimX, m.aimY, m.aimZ);
    m.wet = r.U8(); m.ride = r.U32();
    if (m.ride != 0) { m.rideX = r.I16() * 0.01; m.rideY = r.I16() * 0.01; m.rideZ = r.I16() * 0.01; m.rideTurn = r.U16() * (ent::detail::kTwoPi / 65536.0); }
    m.board = Board::None;
    if (r.Ok() && r.Left() >= 6) {
        const uint8_t way = r.U8();
        m.boardCar = r.U32(); m.boardSeat = r.U8();
        if (way <= static_cast<uint8_t>(Board::Last) && m.boardSeat < kMostSeats) m.board = static_cast<Board>(way);
    }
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
    m.netId = r.U32(); m.seq = r.U32(); m.flags = r.U16(); m.shots = r.U8(); m.strikes = r.U8(); m.weapon = r.U32(); m.strike = r.U32(); m.strikeSet = r.U32();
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
    m.fuel = 255;
    std::memset(m.plate, 0, sizeof(m.plate));
    m.radio = Radio{};
    if (!r.Ok()) return false;
    if (r.Left() < 1 + sizeof(m.plate)) return true;
    m.fuel = r.U8();
    bool good = true;
    for (char& c : m.plate) {
        c = static_cast<char>(r.U8());
        good = good && (c == ' ' || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'));
    }
    if (!good) std::memset(m.plate, 0, sizeof(m.plate));
    if (r.Left() >= 4) m.radio.station = r.U32();
    if (r.Left() >= 12) { m.radio.list = r.U32(); m.radio.song = r.U32(); m.radio.began = r.U32(); }
    return true;
}
inline bool Decode(const Bytes& b, ObjectMove& m) {
    detail::Reader r(b.data(), b.size());
    m.player = r.Peer(); m.seq = r.U32(); m.rest = r.U8() == 1; m.model = r.U64();
    detail::Place(r, m.homeX, m.homeY, m.homeZ);
    detail::Place(r, m.x, m.y, m.z);
    m.pitch = r.I16() * 0.01; m.roll = r.I16() * 0.01; m.yaw = r.I16() * 0.01;
    return r.Ok() && m.model != 0;
}

}  // namespace scarlett::live
