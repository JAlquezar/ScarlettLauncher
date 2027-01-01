// SPDX-License-Identifier: Apache-2.0
// Messages of the entity registry. Same bytes as Snet2EntityCodecs in ScarlettServer.
// Free of Windows and of the game, so selfcheck_entities.cpp can run it.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace scarlett::ent {

using Bytes = std::vector<uint8_t>;

enum class Msg : uint8_t {
    SpawnReq = 0x16, SpawnPermit = 0x17, Create = 0x18, Despawn = 0x19, Snapshot = 0x1A,
    ClaimReq = 0x1B, Transfer = 0x1C, Rules = 0x1D, State = 0x1E, Damage = 0x1F,
};
inline bool IsEntityTag(uint8_t tag) { return tag >= 0x16 && tag <= 0x1F; }

enum class Kind : uint8_t { Vehicle = 1, Ped = 2 };
enum class Origin : uint8_t { Ambient = 1, Player = 2, Script = 3 };
enum class Permit : uint8_t { Granted = 0, Quota = 1, NotSpawner = 2, Model = 3, Scope = 4, RateLimit = 5 };
enum class ClaimReason : uint8_t { DriverSeat = 1, Interaction = 2, Script = 3, Impact = 4, Steal = 5 };
enum class TransferReason : uint8_t {
    Claim = 1, OwnerDisconnect = 2, OutOfRange = 3, Spawn = 4, Script = 5, Denied = 6, Adopted = 7, OwnerSilent = 8, Stolen = 9,
};
enum class Mode : uint8_t { Off = 0, Vehicles = 1, Traffic = 2, All = 3 };
enum class StateKind : uint8_t { Ready = 1, Failed = 2, Gone = 3 };
/// Wreck: this game saw it blow up because of its player. Its owner decides, and then it blows up for everybody.
enum class DamageKind : uint8_t { Health = 1, Body = 2, Engine = 3, Tyre = 4, Window = 5, Wreck = 6 };

constexpr uint16_t kSpawnTrailer = 1;
constexpr uint16_t kSpawnSeated = 2, kSpawnPursuit = 4;
constexpr uint8_t kRulesShareAmbient = 1;
constexpr size_t kMaxPeerId = 64;
constexpr size_t kMaxSeats = 8;
constexpr size_t kMaxMetadata = 1024;
constexpr size_t kMaxCells = 64;
constexpr size_t kMaxStates = 60;

struct Pose {
    double x = 0.0, y = 0.0, z = 0.0;
    double yaw = 0.0;                 // radians
    double pitch = 0.0, roll = 0.0;   // degrees
    double vx = 0.0, vy = 0.0, vz = 0.0;
    float steer = 0.0f, forward = 0.0f;

    double Speed() const { return std::sqrt(vx * vx + vy * vy + vz * vz); }
    bool Moving() const { return Speed() > 0.1; }
};

struct Seat {
    int8_t seat = 0;                  // 0 is the driver
    uint8_t occupant = 1;             // 1 is an entity, 2 is a player
    uint32_t netId = 0;
    std::string peer;
};

struct VehicleDamage {
    int16_t engine = 1000, body = 1000;
    uint8_t tyres = 0, doors = 0, windows = 0;
    uint8_t zones[8]{};
};

struct SpawnReq {
    uint32_t requestId = 0;
    Kind kind = Kind::Vehicle;
    Origin origin = Origin::Player;
    uint16_t flags = 0;
    uint64_t model = 0;
    double x = 0.0, y = 0.0, z = 0.0, heading = 0.0;
    int32_t health = 0;
    Bytes metadata;
};

struct SpawnPermit {
    uint32_t requestId = 0, netId = 0, epoch = 0;
    Permit result = Permit::Quota;
    Kind kind = Kind::Vehicle;
    Origin origin = Origin::Player;
};

struct Create {
    uint32_t netId = 0;
    int32_t bucket = 0;
    Kind kind = Kind::Vehicle;
    Origin origin = Origin::Player;
    uint64_t model = 0;
    std::string owner;
    uint32_t epoch = 0;
    Pose pose;
    int32_t health = 0;
    uint32_t stateFlags = 0, scenario = 0, linked = 0;
    std::vector<Seat> seats;
    Bytes metadata;
    bool hasDamage = false, trailer = false, serverOwned = false;
    VehicleDamage damage;
};

struct Snapshot {
    uint32_t netId = 0, epoch = 0, sequence = 0;
    uint16_t sentMs = 0;
    Pose pose;
    int32_t health = 0;
    uint32_t stateFlags = 0, scenario = 0, linked = 0;
    bool hasSeats = false, hasMetadata = false, hasDamage = false;
    std::vector<Seat> seats;
    Bytes metadata;
    VehicleDamage damage;
};

struct Transfer {
    uint32_t netId = 0, epoch = 0;
    Origin origin = Origin::Player;
    TransferReason reason = TransferReason::Claim;
    uint16_t flags = 0;
    std::string owner;
};

struct Cell {
    int16_t x = 0, y = 0;
    bool operator==(const Cell& o) const { return x == o.x && y == o.y; }
};

/// Times per second that a game tells how it goes. Zeros when the server did not say it.
struct Rates {
    int foot = 0, cars = 0, traffic = 0;
    bool operator==(const Rates& o) const { return foot == o.foot && cars == o.cars && traffic == o.traffic; }
};

struct Rules {
    Mode mode = Mode::Off;
    uint8_t flags = 0;
    uint16_t cellSize = 0;
    uint32_t generation = 0;
    std::vector<Cell> cells;
    Rates rates;
};

struct StateItem {
    uint32_t netId = 0, epoch = 0;
    StateKind state = StateKind::Ready;
};

struct Damage {
    uint32_t netId = 0, weapon = 0;
    uint16_t amount = 0;
    DamageKind kind = DamageKind::Health;
    uint8_t component = 0;
    std::string attacker;             // written by the server
};

namespace detail {

constexpr double kTwoPi = 6.283185307179586476925;

class Writer {
public:
    void U8(uint8_t v) { b.push_back(v); }
    void U16(uint16_t v) { U8(static_cast<uint8_t>(v)); U8(static_cast<uint8_t>(v >> 8)); }
    void I16(int16_t v) { U16(static_cast<uint16_t>(v)); }
    void U32(uint32_t v) { U16(static_cast<uint16_t>(v)); U16(static_cast<uint16_t>(v >> 16)); }
    void I32(int32_t v) { U32(static_cast<uint32_t>(v)); }
    void U64(uint64_t v) { U32(static_cast<uint32_t>(v)); U32(static_cast<uint32_t>(v >> 32)); }
    void Peer(const std::string& s) {
        const size_t n = (std::min)(kMaxPeerId, s.size());
        U8(static_cast<uint8_t>(n));
        b.insert(b.end(), s.begin(), s.begin() + static_cast<std::ptrdiff_t>(n));
    }
    void Mm(double v) { I32(static_cast<int32_t>(Round(v * 1000.0, 2.0e9))); }
    void Centi(double v) { I16(static_cast<int16_t>(Round(v * 100.0, 32767.0))); }
    void Unit(float v) { I16(static_cast<int16_t>(Round(static_cast<double>(v) * 32767.0, 32767.0))); }
    void Heading(double rad) {
        double m = std::isfinite(rad) ? std::fmod(rad, kTwoPi) : 0.0;
        if (m < 0.0) m += kTwoPi;
        U16(static_cast<uint16_t>((std::min)(65535.0, std::nearbyint(m * (65536.0 / kTwoPi)))));
    }
    void Meta(const Bytes& m) {
        const size_t n = (std::min)(kMaxMetadata, m.size());
        U16(static_cast<uint16_t>(n));
        b.insert(b.end(), m.begin(), m.begin() + static_cast<std::ptrdiff_t>(n));
    }
    void PoseBlock(const Pose& p) {
        Mm(p.x); Mm(p.y); Mm(p.z);
        Heading(p.yaw);
        Centi(p.pitch); Centi(p.roll);
        Centi(p.vx); Centi(p.vy); Centi(p.vz);
    }
    void Seats(const std::vector<Seat>& seats) {
        const size_t n = (std::min)(kMaxSeats, seats.size());
        U8(static_cast<uint8_t>(n));
        for (size_t i = 0; i < n; ++i) {
            U8(static_cast<uint8_t>(seats[i].seat));
            U8(seats[i].occupant);
            if (seats[i].occupant == 2) Peer(seats[i].peer);
            else U32(seats[i].netId);
        }
    }
    void DamageBlock(const VehicleDamage& d) {
        I16(d.engine); I16(d.body);
        U8(d.tyres); U8(d.doors); U8(d.windows);
        for (uint8_t z : d.zones) U8(z);
    }
    Bytes b;

private:
    // Half to even, like Math.Round in the server.
    static double Round(double v, double limit) {
        return std::isfinite(v) ? (std::max)(-limit, (std::min)(limit, std::nearbyint(v))) : 0.0;
    }
};

/// Reads past the end give zeros and leave Ok() false.
class Reader {
public:
    Reader(const uint8_t* data, size_t size) : p_(data), left_(size) {}
    bool Ok() const { return ok_; }
    void Fail() { ok_ = false; }
    size_t Left() const { return left_; }
    uint8_t U8() {
        if (left_ == 0) { ok_ = false; return 0; }
        --left_;
        return *p_++;
    }
    uint16_t U16() { const uint16_t lo = U8(); return static_cast<uint16_t>(lo | (static_cast<uint16_t>(U8()) << 8)); }
    int16_t I16() { return static_cast<int16_t>(U16()); }
    uint32_t U32() { const uint32_t lo = U16(); return lo | (static_cast<uint32_t>(U16()) << 16); }
    int32_t I32() { return static_cast<int32_t>(U32()); }
    uint64_t U64() { const uint64_t lo = U32(); return lo | (static_cast<uint64_t>(U32()) << 32); }
    Bytes Raw(size_t n) {
        if (n > left_) { ok_ = false; return {}; }
        Bytes out(p_, p_ + n);
        p_ += n;
        left_ -= n;
        return out;
    }
    std::string Peer() {
        const size_t n = U8();
        if (n > kMaxPeerId) { ok_ = false; return {}; }
        const Bytes raw = Raw(n);
        return std::string(raw.begin(), raw.end());
    }
    Bytes Meta() {
        const size_t n = U16();
        if (n > kMaxMetadata) { ok_ = false; return {}; }
        return Raw(n);
    }
    double Mm() { return I32() / 1000.0; }
    double Centi() { return I16() / 100.0; }
    double Heading() { return U16() * (kTwoPi / 65536.0); }
    void PoseBlock(Pose& p) {
        p.x = Mm(); p.y = Mm(); p.z = Mm();
        p.yaw = Heading();
        p.pitch = Centi(); p.roll = Centi();
        p.vx = Centi(); p.vy = Centi(); p.vz = Centi();
    }
    std::vector<Seat> Seats() {
        std::vector<Seat> out;
        const size_t n = U8();
        if (n > kMaxSeats) { ok_ = false; return out; }
        for (size_t i = 0; i < n && ok_; ++i) {
            Seat s;
            s.seat = static_cast<int8_t>(U8());
            s.occupant = U8();
            if (s.occupant == 1) s.netId = U32();
            else if (s.occupant == 2) s.peer = Peer();
            else ok_ = false;
            out.push_back(std::move(s));
        }
        return out;
    }
    void DamageBlock(VehicleDamage& d) {
        d.engine = I16(); d.body = I16();
        d.tyres = U8(); d.doors = U8(); d.windows = U8();
        for (uint8_t& z : d.zones) z = U8();
    }

private:
    const uint8_t* p_;
    size_t left_;
    bool ok_ = true;
};

}  // namespace detail

inline Bytes Encode(const SpawnReq& n) {
    detail::Writer w;
    w.U32(n.requestId);
    w.U8(static_cast<uint8_t>(n.kind)); w.U8(static_cast<uint8_t>(n.origin));
    w.U16(n.flags);
    w.U64(n.model);
    w.Mm(n.x); w.Mm(n.y); w.Mm(n.z);
    w.Heading(n.heading);
    w.U16(0);
    w.I32(n.health);
    w.Meta(n.metadata);
    return std::move(w.b);
}

inline Bytes EncodeClaim(uint32_t netId, uint32_t requestId, ClaimReason reason, int8_t seat) {
    detail::Writer w;
    w.U32(netId); w.U32(requestId);
    w.U8(static_cast<uint8_t>(reason)); w.U8(static_cast<uint8_t>(seat));
    w.U16(0);
    return std::move(w.b);
}

inline Bytes Encode(const Snapshot& n) {
    detail::Writer w;
    w.U32(n.netId); w.U32(n.epoch); w.U32(n.sequence);
    w.U16(static_cast<uint16_t>((n.hasSeats ? 1 : 0) | (n.hasMetadata ? 2 : 0) | (n.hasDamage ? 4 : 0)));
    w.U16(n.sentMs);
    w.PoseBlock(n.pose);
    w.I32(n.health);
    w.U32(n.stateFlags); w.U32(n.scenario);
    w.Unit(n.pose.steer); w.Centi(n.pose.forward);
    w.U32(n.linked);
    if (n.hasSeats) w.Seats(n.seats);
    if (n.hasMetadata) w.Meta(n.metadata);
    if (n.hasDamage) w.DamageBlock(n.damage);
    return std::move(w.b);
}

inline Bytes Encode(const std::vector<StateItem>& items, size_t from = 0) {
    detail::Writer w;
    const size_t n = (std::min)(kMaxStates, items.size() - from);
    w.U8(static_cast<uint8_t>(n));
    for (size_t i = from; i < from + n; ++i) {
        w.U32(items[i].netId); w.U32(items[i].epoch);
        w.U8(static_cast<uint8_t>(items[i].state));
    }
    return std::move(w.b);
}

inline Bytes Encode(const Damage& n) {
    detail::Writer w;
    w.U32(n.netId); w.U32(n.weapon);
    w.U16(n.amount);
    w.U8(static_cast<uint8_t>(n.kind)); w.U8(n.component);
    w.Peer(n.attacker);
    return std::move(w.b);
}

inline bool Decode(const uint8_t* data, size_t size, SpawnPermit& n) {
    detail::Reader r(data, size);
    n.requestId = r.U32(); n.netId = r.U32(); n.epoch = r.U32();
    n.result = static_cast<Permit>(r.U8());
    n.kind = static_cast<Kind>(r.U8()); n.origin = static_cast<Origin>(r.U8());
    r.U8();
    return r.Ok();
}

inline bool Decode(const uint8_t* data, size_t size, Create& n) {
    detail::Reader r(data, size);
    n.netId = r.U32();
    n.bucket = r.I32();
    r.U8();  // schema
    n.kind = static_cast<Kind>(r.U8()); n.origin = static_cast<Origin>(r.U8());
    const uint8_t flags = r.U8();
    n.model = r.U64();
    n.owner = r.Peer();
    n.epoch = r.U32();
    r.PoseBlock(n.pose);
    n.health = r.I32();
    n.stateFlags = r.U32(); n.scenario = r.U32();
    n.pose.steer = static_cast<float>(r.I16()) / 32767.0f;
    n.pose.forward = static_cast<float>(r.Centi());
    n.linked = r.U32();
    n.seats = r.Seats();
    n.metadata = r.Meta();
    n.hasDamage = (flags & 1) != 0; n.trailer = (flags & 2) != 0; n.serverOwned = (flags & 4) != 0;
    if (n.hasDamage) r.DamageBlock(n.damage);
    return r.Ok() && (n.kind == Kind::Vehicle || n.kind == Kind::Ped);
}

inline bool Decode(const uint8_t* data, size_t size, Snapshot& n) {
    detail::Reader r(data, size);
    n.netId = r.U32(); n.epoch = r.U32(); n.sequence = r.U32();
    const uint16_t flags = r.U16();
    n.sentMs = r.U16();
    r.PoseBlock(n.pose);
    n.health = r.I32();
    n.stateFlags = r.U32(); n.scenario = r.U32();
    n.pose.steer = static_cast<float>(r.I16()) / 32767.0f;
    n.pose.forward = static_cast<float>(r.Centi());
    n.linked = r.U32();
    n.hasSeats = (flags & 1) != 0; n.hasMetadata = (flags & 2) != 0; n.hasDamage = (flags & 4) != 0;
    if (n.hasSeats) n.seats = r.Seats();
    if (n.hasMetadata) n.metadata = r.Meta();
    if (n.hasDamage) r.DamageBlock(n.damage);
    return r.Ok();
}

inline bool DecodeDespawn(const uint8_t* data, size_t size, uint32_t& netId, uint8_t& reason) {
    detail::Reader r(data, size);
    netId = r.U32();
    reason = r.U8();
    r.U8(); r.U8(); r.U8();
    return r.Ok();
}

inline bool Decode(const uint8_t* data, size_t size, Transfer& n) {
    detail::Reader r(data, size);
    n.netId = r.U32(); n.epoch = r.U32();
    n.origin = static_cast<Origin>(r.U8()); n.reason = static_cast<TransferReason>(r.U8());
    n.flags = r.U16();
    n.owner = r.Peer();
    return r.Ok();
}

inline bool Decode(const uint8_t* data, size_t size, Rules& n) {
    detail::Reader r(data, size);
    const uint8_t mode = r.U8();
    n.flags = r.U8();
    n.cellSize = r.U16();
    n.generation = r.U32();
    const size_t count = r.U8();
    if (mode > static_cast<uint8_t>(Mode::All) || count > kMaxCells) return false;
    n.mode = static_cast<Mode>(mode);
    n.cells.clear();
    for (size_t i = 0; i < count; ++i) {
        Cell c;
        c.x = r.I16();
        c.y = r.I16();
        n.cells.push_back(c);
    }
    n.rates = Rates{};
    // They go at the end since Server v2.6.2. An older one ends here.
    if (r.Ok() && size > 9 + count * 4) {
        n.rates.foot = r.U8();
        n.rates.cars = r.U8();
        n.rates.traffic = r.U8();
    }
    return r.Ok();
}

inline bool Decode(const uint8_t* data, size_t size, Damage& n) {
    detail::Reader r(data, size);
    n.netId = r.U32(); n.weapon = r.U32();
    n.amount = r.U16();
    const uint8_t kind = r.U8();
    n.component = r.U8();
    n.attacker = r.Peer();
    if (kind < 1 || kind > static_cast<uint8_t>(DamageKind::Wreck)) return false;
    n.kind = static_cast<DamageKind>(kind);
    return r.Ok();
}

}  // namespace scarlett::ent
