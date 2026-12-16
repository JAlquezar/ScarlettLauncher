// SPDX-License-Identifier: Apache-2.0
// Clean-room SNET2 binary wire protocol, reliable ordered lane, QPC clock sync,
// adaptive render timeline, and 4-step authenticated encrypted client state machine.
#pragma once

#include "Snet2Crypto.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <deque>
#include <map>
#include <mutex>
#include <string>
#include <vector>

namespace scarlett::net {

constexpr uint8_t kS2Magic0 = 'S';
constexpr uint8_t kS2Magic1 = '2';
constexpr uint16_t kMinProtocol = 1;
constexpr uint16_t kCurrentProtocol = 2;
constexpr size_t kEncryptedHeaderSize = 18;

enum class PacketKind : uint8_t {
    ClientHello = 0x01,
    ServerChallenge = 0x02,
    ClientAuth = 0x03,
    ServerHello = 0x04,
    EncryptedData = 0x10,
};

enum class Tag : uint8_t {
    Ping = 0x01,
    Pong = 0x02,
    ReliableFrame = 0x03,
    ReliableAck = 0x04,
    NodeMovement = 0x10,
    NodeVehicleDamage = 0x11,
    NodeAppearance = 0x12,
    BucketAssign = 0x13,
    VehicleOwnership = 0x14,
    VoiceOpusFrame = 0x15,
    EntitySpawnReq = 0x16,
    SpawnPermit = 0x17,
    EntityCreate = 0x18,
    EntityDespawn = 0x19,
    EntitySnapshot = 0x1A,
    OwnerClaimReq = 0x1B,
    OwnerTransfer = 0x1C,
    LegacyTextTunnel = 0x20,
};

enum Caps : uint32_t {
    kCapEncryptedAead = 1u << 0,
    kCapReliableLanes = 1u << 1,
    kCapQuantizedSync = 1u << 2,
    kCapRoutingBuckets = 1u << 3,
    kCapAreaHostAmbient = 1u << 4,
    kCapVehicleDamageV2 = 1u << 5,
    kCapClockSync = 1u << 6,
    kCapVoiceOpus48k = 1u << 7,
    kCapEntityRegistryV1 = 1u << 8,
    kCapsAllImplemented = kCapEncryptedAead | kCapReliableLanes | kCapQuantizedSync |
                          kCapRoutingBuckets | kCapAreaHostAmbient | kCapVehicleDamageV2 |
                          kCapClockSync | kCapVoiceOpus48k | kCapEntityRegistryV1,
};

struct Tlv {
    uint8_t tag = 0;
    std::vector<uint8_t> payload;
};

struct MovementNode {
    std::string playerId;
    uint32_t sequence = 0;
    double x = 0.0, y = 0.0, z = 0.0;
    double headingRad = 0.0;
    double velX = 0.0, velY = 0.0, velZ = 0.0;
    float quatW = 1.0f, quatX = 0.0f, quatY = 0.0f, quatZ = 0.0f;
    int32_t seat = -1;
    uint32_t vehNetId = 0;
    uint64_t vehModel = 0;
    uint64_t pedModel = 0;
    uint32_t weaponHash = 0;
    int32_t health = 200;
    int32_t armour = 0;
    uint32_t combatFlags = 0;
    float vehSteer = 0.0f;
    float vehFwdSpeed = 0.0f;
    uint32_t vehFlags = 0;
    int32_t bucketId = 0;
    std::string displayName;
    uint8_t wantedLevel = 0;
    bool hasRot3 = false;
    float rotPitch = 0.0f;
    float rotRoll = 0.0f;
    float rotYaw = 0.0f;
    bool hasAimTarget = false;
    float aimX = 0.0f;
    float aimY = 0.0f;
    float aimZ = 0.0f;
};

struct VehicleDamageNode {
    uint32_t vehNetId = 0;
    int16_t engHp = 1000;
    int16_t bodyHp = 1000;
    uint8_t tyreMask = 0;
    uint8_t doorMask = 0;
    uint8_t winMask = 0;
    uint8_t deformZones[8]{};
};

struct BucketAssign {
    int32_t bucketId = 0;
    std::string weather;
    int16_t hour = -1;
    int16_t minute = -1;
};

struct VehicleOwnership {
    uint32_t vehNetId = 0;
    std::string ownerId;
    uint32_t epoch = 1;
};

enum class EntityKind : uint8_t {
    Vehicle = 1,
    Ped = 2,
};

enum class EntityOrigin : uint8_t {
    Ambient = 1,
    Player = 2,
    Script = 3,
};

enum class SpawnPermitResult : uint8_t {
    Granted = 0,
    Quota = 1,
    NotSpawner = 2,
    Model = 3,
    Scope = 4,
    RateLimit = 5,
};

enum class EntityDespawnReason : uint8_t {
    ScopeExit = 1,
    AmbientNoScope = 2,
    Destroyed = 3,
    Script = 4,
};

enum class OwnerClaimReason : uint8_t {
    DriverSeat = 1,
    Interaction = 2,
    Script = 3,
};

enum class OwnerTransferReason : uint8_t {
    Claim = 1,
    OwnerDisconnect = 2,
    OutOfRange = 3,
    Spawn = 4,
    Script = 5,
};

struct EntitySeatOccupant {
    int8_t seat = 0;
    uint8_t occupantKind = 0; // 1 = entity NetId, 2 = peer id
    uint32_t entityNetId = 0;
    std::string peerId;
};

struct EntitySpawnReq {
    uint32_t requestId = 0;
    EntityKind kind = EntityKind::Vehicle;
    EntityOrigin origin = EntityOrigin::Ambient;
    uint16_t flags = 0;
    uint64_t modelHash = 0;
    double x = 0.0, y = 0.0, z = 0.0;
    double headingRad = 0.0;
    int32_t health = 0;
    std::vector<uint8_t> metadata;
};

struct SpawnPermit {
    uint32_t requestId = 0;
    uint32_t netId = 0;
    uint32_t ownerEpoch = 0;
    SpawnPermitResult result = SpawnPermitResult::Granted;
    EntityKind kind = EntityKind::Vehicle;
    EntityOrigin origin = EntityOrigin::Ambient;
};

struct EntityCreate {
    uint32_t netId = 0;
    int32_t bucket = 0;
    uint8_t schemaVersion = 1;
    EntityKind kind = EntityKind::Vehicle;
    EntityOrigin origin = EntityOrigin::Ambient;
    uint64_t modelHash = 0;
    std::string ownerPeerId;
    uint32_t ownerEpoch = 0;
    double x = 0.0, y = 0.0, z = 0.0;
    double yawRad = 0.0, pitchDeg = 0.0, rollDeg = 0.0;
    double velX = 0.0, velY = 0.0, velZ = 0.0;
    int32_t health = 0;
    uint32_t stateFlags = 0;
    uint32_t scenario = 0;
    float steer = 0.0f;
    float fwdSpeed = 0.0f;
    uint32_t linkedNetId = 0;
    std::vector<EntitySeatOccupant> seats;
    std::vector<uint8_t> metadata;
    bool hasDamage = false;
    VehicleDamageNode damage{};
    bool isTrailer = false;
    bool serverOwned = false;
};

struct EntitySnapshot {
    uint32_t netId = 0;
    uint32_t ownerEpoch = 0;
    uint32_t sequence = 0;
    double x = 0.0, y = 0.0, z = 0.0;
    double yawRad = 0.0, pitchDeg = 0.0, rollDeg = 0.0;
    double velX = 0.0, velY = 0.0, velZ = 0.0;
    int32_t health = 0;
    uint32_t stateFlags = 0;
    uint32_t scenario = 0;
    float steer = 0.0f;
    float fwdSpeed = 0.0f;
    uint32_t linkedNetId = 0;
    bool hasSeats = false;
    std::vector<EntitySeatOccupant> seats;
    bool hasMetadata = false;
    std::vector<uint8_t> metadata;
    bool hasDamage = false;
    VehicleDamageNode damage{};
};

struct EntityDespawn {
    uint32_t netId = 0;
    EntityDespawnReason reason = EntityDespawnReason::ScopeExit;
};

struct OwnerClaimReq {
    uint32_t netId = 0;
    uint32_t requestId = 0;
    OwnerClaimReason reason = OwnerClaimReason::DriverSeat;
    int8_t requestedSeat = -1;
};

struct OwnerTransfer {
    uint32_t netId = 0;
    uint32_t ownerEpoch = 0;
    EntityOrigin origin = EntityOrigin::Ambient;
    OwnerTransferReason reason = OwnerTransferReason::Claim;
    uint16_t flags = 0;
    std::string ownerPeerId;
};

struct VoiceFrame {
    std::string senderId;
    uint32_t sequence = 0;
    uint8_t channel = 0;
    uint8_t codec = 1; // 1 = Opus 48 kHz, 0 = ADPCM 16 kHz
    std::vector<uint8_t> payload;
};

namespace wire {

inline void AppendU16LE(std::vector<uint8_t>& b, uint16_t v) {
    b.push_back(uint8_t(v)); b.push_back(uint8_t(v >> 8));
}
inline void AppendI16LE(std::vector<uint8_t>& b, int16_t v) { AppendU16LE(b, uint16_t(v)); }
inline void AppendU32LE(std::vector<uint8_t>& b, uint32_t v) {
    uint8_t t[4]; crypto::Store32LE(t, v); b.insert(b.end(), t, t + 4);
}
inline void AppendI32LE(std::vector<uint8_t>& b, int32_t v) { AppendU32LE(b, uint32_t(v)); }
inline void AppendU64LE(std::vector<uint8_t>& b, uint64_t v) {
    uint8_t t[8]; crypto::Store64LE(t, v); b.insert(b.end(), t, t + 8);
}
inline uint16_t ReadU16LE(const uint8_t* p) noexcept { return uint16_t(p[0]) | (uint16_t(p[1]) << 8); }
inline int16_t ReadI16LE(const uint8_t* p) noexcept { return static_cast<int16_t>(ReadU16LE(p)); }
inline int32_t ReadI32LE(const uint8_t* p) noexcept { return static_cast<int32_t>(crypto::Load32LE(p)); }
inline uint64_t ReadU64LE(const uint8_t* p) noexcept {
    return uint64_t(crypto::Load32LE(p)) | (uint64_t(crypto::Load32LE(p + 4)) << 32);
}

inline void PackQuat40(float w, float x, float y, float z, uint8_t* out5) noexcept {
    constexpr float kInvSqrt2 = 0.7071067811865475f;
    float lenSq = w * w + x * x + y * y + z * z;
    if (!std::isfinite(lenSq) || lenSq < 1e-8f) { w = 1.0f; x = y = z = 0.0f; }
    else { float inv = 1.0f / std::sqrt(lenSq); w *= inv; x *= inv; y *= inv; z *= inv; }

    float c[4] = {w, x, y, z};
    int maxIdx = 0;
    float maxAbs = std::fabs(c[0]);
    for (int i = 1; i < 4; ++i) {
        float a = std::fabs(c[i]);
        if (a > maxAbs) { maxAbs = a; maxIdx = i; }
    }
    float sign = (c[maxIdx] < 0.0f) ? -1.0f : 1.0f;
    uint32_t q[3]{};
    int k = 0;
    for (int i = 0; i < 4; ++i) {
        if (i == maxIdx) continue;
        float norm = (std::max)(0.0f, (std::min)(1.0f, (c[i] * sign + kInvSqrt2) / (2.0f * kInvSqrt2)));
        int vi = static_cast<int>(std::lround(norm * 4095.0f));
        q[k++] = static_cast<uint32_t>((std::max)(0, (std::min)(4095, vi)));
    }
    uint64_t packed = uint64_t(maxIdx) | (uint64_t(q[0]) << 2) | (uint64_t(q[1]) << 14) | (uint64_t(q[2]) << 26);
    for (int i = 0; i < 5; ++i) out5[i] = uint8_t((packed >> (8 * i)) & 0xFFULL);
}

inline void UnpackQuat40(const uint8_t* in5, float& w, float& x, float& y, float& z) noexcept {
    constexpr float kInvSqrt2 = 0.7071067811865475f;
    uint64_t packed = 0;
    for (int i = 0; i < 5; ++i) packed |= uint64_t(in5[i]) << (8 * i);
    int maxIdx = int(packed & 3ULL);
    uint32_t qs[3] = {
        uint32_t((packed >> 2) & 0xFFFULL),
        uint32_t((packed >> 14) & 0xFFFULL),
        uint32_t((packed >> 26) & 0xFFFULL),
    };
    float c[4]{};
    int k = 0;
    float sumSq = 0.0f;
    for (int i = 0; i < 4; ++i) {
        if (i == maxIdx) continue;
        float v = (float(qs[k++]) / 4095.0f) * (2.0f * kInvSqrt2) - kInvSqrt2;
        c[i] = v;
        sumSq += v * v;
    }
    c[maxIdx] = std::sqrt((std::max)(0.0f, 1.0f - sumSq));
    w = c[0]; x = c[1]; y = c[2]; z = c[3];
}

inline int32_t QuantMm(double m) noexcept {
    if (!std::isfinite(m)) return 0;
    double v = std::round(m * 1000.0);
    return static_cast<int32_t>((std::max)(-2000000000.0, (std::min)(2000000000.0, v)));
}
inline int16_t QuantCms(double mps) noexcept {
    if (!std::isfinite(mps)) return 0;
    double v = std::round(mps * 100.0);
    return static_cast<int16_t>((std::max)(-32767.0, (std::min)(32767.0, v)));
}
inline int16_t QuantCdeg(float deg) noexcept {
    if (!std::isfinite(deg)) return 0;
    float v = std::round(deg * 100.0f);
    return static_cast<int16_t>((std::max)(-32767.0f, (std::min)(32767.0f, v)));
}
inline uint16_t QuantHdg(double rad) noexcept {
    if (!std::isfinite(rad)) return 0;
    constexpr double kTwoPi = 6.283185307179586;
    double m = std::fmod(rad, kTwoPi);
    if (m < 0.0) m += kTwoPi;
    int v = static_cast<int>(std::round(m * (65536.0 / kTwoPi)));
    return static_cast<uint16_t>((std::max)(0, (std::min)(65535, v)));
}

inline std::vector<uint8_t> EncodeMovement(const MovementNode& n) {
    std::string pid = n.playerId.size() > 64 ? n.playerId.substr(0, 64) : n.playerId;
    std::vector<uint8_t> b;
    b.reserve(1 + pid.size() + 74);
    b.push_back(uint8_t(pid.size()));
    b.insert(b.end(), pid.begin(), pid.end());
    AppendU32LE(b, n.sequence);
    AppendI32LE(b, QuantMm(n.x));
    AppendI32LE(b, QuantMm(n.y));
    AppendI32LE(b, QuantMm(n.z));
    AppendU16LE(b, QuantHdg(n.headingRad));
    AppendI16LE(b, QuantCms(n.velX));
    AppendI16LE(b, QuantCms(n.velY));
    AppendI16LE(b, QuantCms(n.velZ));
    uint8_t q5[5]{};
    PackQuat40(n.quatW, n.quatX, n.quatY, n.quatZ, q5);
    b.insert(b.end(), q5, q5 + 5);
    AppendI16LE(b, static_cast<int16_t>((std::max)(-128, (std::min)(127, n.seat))));
    AppendU32LE(b, n.vehNetId);
    AppendU64LE(b, n.vehModel);
    AppendU64LE(b, n.pedModel);
    AppendU32LE(b, n.weaponHash);
    AppendI32LE(b, n.health);
    AppendI32LE(b, n.armour);
    AppendU32LE(b, n.combatFlags);
    int st = static_cast<int>(std::lround(n.vehSteer * 32767.0f));
    AppendI16LE(b, static_cast<int16_t>((std::max)(-32767, (std::min)(32767, st))));
    AppendI16LE(b, QuantCms(n.vehFwdSpeed));
    AppendU32LE(b, n.vehFlags);
    AppendI32LE(b, n.bucketId);
    bool hasTail = !n.displayName.empty() || n.wantedLevel != 0 || n.hasRot3 || n.hasAimTarget;
    if (hasTail) {
        std::string nm = n.displayName.size() > 32 ? n.displayName.substr(0, 32) : n.displayName;
        b.push_back(0xA1);
        b.push_back(uint8_t(nm.size()));
        b.insert(b.end(), nm.begin(), nm.end());
        b.push_back(uint8_t((std::min)(uint8_t(5), n.wantedLevel)));
        uint8_t ext = (n.hasRot3 ? 1u : 0u) | (n.hasAimTarget ? 2u : 0u);
        b.push_back(ext);
        if (n.hasRot3) {
            AppendI16LE(b, QuantCdeg(n.rotPitch));
            AppendI16LE(b, QuantCdeg(n.rotRoll));
            AppendI16LE(b, QuantCdeg(n.rotYaw));
        }
        if (n.hasAimTarget) {
            AppendI32LE(b, QuantMm(n.aimX));
            AppendI32LE(b, QuantMm(n.aimY));
            AppendI32LE(b, QuantMm(n.aimZ));
        }
    }
    return b;
}

inline bool TryDecodeMovement(const uint8_t* b, size_t len, MovementNode& out) {
    if (len < 1) return false;
    size_t p = 0;
    size_t pidLen = b[p++];
    if (len < 1 + pidLen + 70) return false;
    out = MovementNode{};
    out.playerId.assign(reinterpret_cast<const char*>(b + p), pidLen); p += pidLen;
    out.sequence = crypto::Load32LE(b + p); p += 4;
    out.x = ReadI32LE(b + p) / 1000.0; p += 4;
    out.y = ReadI32LE(b + p) / 1000.0; p += 4;
    out.z = ReadI32LE(b + p) / 1000.0; p += 4;
    out.headingRad = ReadU16LE(b + p) * (6.283185307179586 / 65536.0); p += 2;
    out.velX = ReadI16LE(b + p) / 100.0; p += 2;
    out.velY = ReadI16LE(b + p) / 100.0; p += 2;
    out.velZ = ReadI16LE(b + p) / 100.0; p += 2;
    UnpackQuat40(b + p, out.quatW, out.quatX, out.quatY, out.quatZ); p += 5;
    out.seat = ReadI16LE(b + p); p += 2;
    out.vehNetId = crypto::Load32LE(b + p); p += 4;
    out.vehModel = ReadU64LE(b + p); p += 8;
    out.pedModel = ReadU64LE(b + p); p += 8;
    out.weaponHash = crypto::Load32LE(b + p); p += 4;
    out.health = ReadI32LE(b + p); p += 4;
    out.armour = ReadI32LE(b + p); p += 4;
    out.combatFlags = crypto::Load32LE(b + p); p += 4;
    out.vehSteer = ReadI16LE(b + p) / 32767.0f; p += 2;
    out.vehFwdSpeed = ReadI16LE(b + p) / 100.0f; p += 2;
    out.vehFlags = crypto::Load32LE(b + p); p += 4;
    if (p + 4 <= len) {
        out.bucketId = ReadI32LE(b + p);
        p += 4;
    }
    if (p + 4 <= len && b[p] == 0xA1) {
        size_t nl = b[p + 1];
        if (nl <= 32 && p + 4 + nl <= len) {
            p += 2;
            if (nl > 0) out.displayName.assign(reinterpret_cast<const char*>(b + p), nl);
            p += nl;
            out.wantedLevel = (std::min)(uint8_t(5), b[p++]);
            uint8_t ext = b[p++];
            if ((ext & 1u) != 0 && p + 6 <= len) {
                out.rotPitch = ReadI16LE(b + p) / 100.0f; p += 2;
                out.rotRoll = ReadI16LE(b + p) / 100.0f; p += 2;
                out.rotYaw = ReadI16LE(b + p) / 100.0f; p += 2;
                out.hasRot3 = true;
            }
            if ((ext & 2u) != 0 && p + 12 <= len) {
                out.aimX = ReadI32LE(b + p) / 1000.0f; p += 4;
                out.aimY = ReadI32LE(b + p) / 1000.0f; p += 4;
                out.aimZ = ReadI32LE(b + p) / 1000.0f;
                out.hasAimTarget = true;
            }
        }
    }
    return true;
}

inline std::vector<uint8_t> EncodeVehicleDamage(const VehicleDamageNode& n) {
    std::vector<uint8_t> b;
    b.reserve(19);
    AppendU32LE(b, n.vehNetId);
    AppendI16LE(b, n.engHp);
    AppendI16LE(b, n.bodyHp);
    b.push_back(n.tyreMask);
    b.push_back(n.doorMask);
    b.push_back(n.winMask);
    b.insert(b.end(), n.deformZones, n.deformZones + 8);
    return b;
}

inline bool TryDecodeVehicleDamage(const uint8_t* b, size_t len, VehicleDamageNode& out) {
    if (len < 11) return false;
    out = VehicleDamageNode{};
    out.vehNetId = crypto::Load32LE(b);
    out.engHp = ReadI16LE(b + 4);
    out.bodyHp = ReadI16LE(b + 6);
    out.tyreMask = b[8];
    out.doorMask = b[9];
    out.winMask = b[10];
    if (len >= 19) std::memcpy(out.deformZones, b + 11, 8);
    return true;
}

inline std::vector<uint8_t> EncodeAppearance(const std::string& pid, uint64_t pedModel, const std::vector<uint32_t>& items) {
    std::string p = pid.size() > 64 ? pid.substr(0, 64) : pid;
    uint8_t cnt = static_cast<uint8_t>((std::min)(size_t(32), items.size()));
    std::vector<uint8_t> b;
    b.reserve(1 + p.size() + 9 + cnt * 4);
    b.push_back(uint8_t(p.size()));
    b.insert(b.end(), p.begin(), p.end());
    AppendU64LE(b, pedModel);
    b.push_back(cnt);
    for (uint8_t i = 0; i < cnt; ++i) AppendU32LE(b, items[i]);
    return b;
}

inline bool TryDecodeAppearance(const uint8_t* b, size_t len, std::string& outPid, uint64_t& outPedModel, std::vector<uint32_t>& outItems) {
    outItems.clear();
    if (len < 10) return false;
    size_t pos = 0;
    size_t pl = b[pos++];
    if (len < 1 + pl + 9) return false;
    outPid.assign(reinterpret_cast<const char*>(b + pos), pl); pos += pl;
    outPedModel = ReadU64LE(b + pos); pos += 8;
    uint8_t cnt = b[pos++];
    if (len < pos + size_t(cnt) * 4) return false;
    for (uint8_t i = 0; i < cnt; ++i) {
        outItems.push_back(crypto::Load32LE(b + pos));
        pos += 4;
    }
    return true;
}

inline std::vector<uint8_t> EncodeBucketAssign(const BucketAssign& a) {
    std::string w = a.weather.size() > 16 ? a.weather.substr(0, 16) : a.weather;
    std::vector<uint8_t> b;
    b.reserve(9 + w.size());
    AppendI32LE(b, a.bucketId);
    b.push_back(uint8_t(w.size()));
    b.insert(b.end(), w.begin(), w.end());
    AppendI16LE(b, a.hour);
    AppendI16LE(b, a.minute);
    return b;
}

inline bool TryDecodeBucketAssign(const uint8_t* b, size_t len, BucketAssign& out) {
    if (len < 5) return false;
    out = BucketAssign{};
    out.bucketId = ReadI32LE(b);
    size_t wl = b[4];
    if (5 + wl <= len) out.weather.assign(reinterpret_cast<const char*>(b + 5), wl);
    if (5 + wl + 4 <= len) {
        out.hour = ReadI16LE(b + 5 + wl);
        out.minute = ReadI16LE(b + 7 + wl);
    }
    return true;
}

inline void AppendPeerId(std::vector<uint8_t>& b, const std::string& value) {
    size_t n = (std::min)(size_t(64), value.size());
    b.push_back(uint8_t(n));
    b.insert(b.end(), value.begin(), value.begin() + ptrdiff_t(n));
}

inline void AppendMetadata(std::vector<uint8_t>& b, const std::vector<uint8_t>& metadata) {
    size_t n = (std::min)(size_t(4096), metadata.size());
    AppendU16LE(b, uint16_t(n));
    b.insert(b.end(), metadata.begin(), metadata.begin() + ptrdiff_t(n));
}

inline void AppendDamageBlock(std::vector<uint8_t>& b, const VehicleDamageNode& d) {
    AppendI16LE(b, d.engHp);
    AppendI16LE(b, d.bodyHp);
    b.push_back(d.tyreMask);
    b.push_back(d.doorMask);
    b.push_back(d.winMask);
    for (int i = 0; i < 8; ++i) b.push_back(d.deformZones[i]);
}

struct ByteReader {
    const uint8_t* p = nullptr;
    size_t len = 0;
    size_t pos = 0;

    bool U8(uint8_t& v) {
        if (pos + 1 > len) return false;
        v = p[pos++];
        return true;
    }
    bool I8(int8_t& v) {
        uint8_t u = 0;
        if (!U8(u)) return false;
        v = static_cast<int8_t>(u);
        return true;
    }
    bool U16(uint16_t& v) {
        if (pos + 2 > len) return false;
        v = ReadU16LE(p + pos);
        pos += 2;
        return true;
    }
    bool I16(int16_t& v) {
        uint16_t u = 0;
        if (!U16(u)) return false;
        v = static_cast<int16_t>(u);
        return true;
    }
    bool U32(uint32_t& v) {
        if (pos + 4 > len) return false;
        v = crypto::Load32LE(p + pos);
        pos += 4;
        return true;
    }
    bool I32(int32_t& v) {
        uint32_t u = 0;
        if (!U32(u)) return false;
        v = static_cast<int32_t>(u);
        return true;
    }
    bool U64(uint64_t& v) {
        if (pos + 8 > len) return false;
        v = uint64_t(crypto::Load32LE(p + pos)) | (uint64_t(crypto::Load32LE(p + pos + 4)) << 32);
        pos += 8;
        return true;
    }
    bool Bytes(size_t n, std::vector<uint8_t>& out) {
        out.clear();
        if (pos + n > len) return false;
        out.assign(p + pos, p + pos + n);
        pos += n;
        return true;
    }
    bool Skip(size_t n) {
        if (pos + n > len) return false;
        pos += n;
        return true;
    }
    bool PeerId(std::string& out) {
        out.clear();
        uint8_t n = 0;
        if (!U8(n) || n > 64) return false;
        if (n == 0) return true;
        if (pos + n > len) return false;
        out.assign(reinterpret_cast<const char*>(p + pos), n);
        pos += n;
        return true;
    }
};

inline bool ReadSeats(ByteReader& r, std::vector<EntitySeatOccupant>& seats) {
    seats.clear();
    uint8_t count = 0;
    if (!r.U8(count) || count > 8) return false;
    seats.reserve(count);
    for (uint8_t i = 0; i < count; ++i) {
        EntitySeatOccupant s{};
        if (!r.I8(s.seat) || !r.U8(s.occupantKind)) return false;
        if (s.occupantKind == 1) {
            if (!r.U32(s.entityNetId)) return false;
        } else if (s.occupantKind == 2) {
            if (!r.PeerId(s.peerId)) return false;
        } else {
            return false;
        }
        seats.push_back(std::move(s));
    }
    return true;
}

inline bool ReadMetadata(ByteReader& r, std::vector<uint8_t>& metadata) {
    uint16_t n = 0;
    if (!r.U16(n) || n > 4096) return false;
    return r.Bytes(n, metadata);
}

inline bool ReadDamageBlock(ByteReader& r, VehicleDamageNode& d) {
    d = VehicleDamageNode{};
    d.vehNetId = 0;
    if (!r.I16(d.engHp) || !r.I16(d.bodyHp) ||
        !r.U8(d.tyreMask) || !r.U8(d.doorMask) || !r.U8(d.winMask)) return false;
    for (int i = 0; i < 8; ++i) {
        if (!r.U8(d.deformZones[i])) return false;
    }
    return true;
}

inline int16_t QuantSteer(float v) {
    if (!std::isfinite(v)) return 0;
    long x = std::lround(double(v) * 32767.0);
    return static_cast<int16_t>((std::max)(-32767L, (std::min)(32767L, x)));
}

inline std::vector<uint8_t> EncodeEntitySpawnReq(const EntitySpawnReq& n) {
    std::vector<uint8_t> b;
    AppendU32LE(b, n.requestId);
    b.push_back(uint8_t(n.kind));
    b.push_back(uint8_t(n.origin));
    AppendU16LE(b, n.flags);
    AppendU64LE(b, n.modelHash);
    AppendI32LE(b, QuantMm(n.x));
    AppendI32LE(b, QuantMm(n.y));
    AppendI32LE(b, QuantMm(n.z));
    AppendU16LE(b, QuantHdg(n.headingRad));
    AppendU16LE(b, 0);
    AppendI32LE(b, n.health);
    AppendMetadata(b, n.metadata);
    return b;
}

inline bool TryDecodeEntitySpawnReq(const uint8_t* b, size_t len, EntitySpawnReq& out) {
    out = EntitySpawnReq{};
    ByteReader r{b, len, 0};
    uint8_t kind = 0, origin = 0;
    uint16_t heading = 0;
    int32_t x = 0, y = 0, z = 0;
    if (!r.U32(out.requestId) || !r.U8(kind) || !r.U8(origin) || !r.U16(out.flags) ||
        !r.U64(out.modelHash) || !r.I32(x) || !r.I32(y) || !r.I32(z) ||
        !r.U16(heading) || !r.Skip(2) || !r.I32(out.health) ||
        !ReadMetadata(r, out.metadata)) {
        return false;
    }
    out.kind = static_cast<EntityKind>(kind);
    out.origin = static_cast<EntityOrigin>(origin);
    out.x = x / 1000.0; out.y = y / 1000.0; out.z = z / 1000.0;
    out.headingRad = heading * (6.283185307179586 / 65536.0);
    return true;
}

inline std::vector<uint8_t> EncodeSpawnPermit(const SpawnPermit& n) {
    std::vector<uint8_t> b;
    AppendU32LE(b, n.requestId);
    AppendU32LE(b, n.netId);
    AppendU32LE(b, n.ownerEpoch);
    b.push_back(uint8_t(n.result));
    b.push_back(uint8_t(n.kind));
    b.push_back(uint8_t(n.origin));
    b.push_back(0);
    return b;
}

inline bool TryDecodeSpawnPermit(const uint8_t* b, size_t len, SpawnPermit& out) {
    out = SpawnPermit{};
    ByteReader r{b, len, 0};
    uint8_t result = 0, kind = 0, origin = 0;
    if (!r.U32(out.requestId) || !r.U32(out.netId) || !r.U32(out.ownerEpoch) ||
        !r.U8(result) || !r.U8(kind) || !r.U8(origin) || !r.Skip(1)) return false;
    out.result = static_cast<SpawnPermitResult>(result);
    out.kind = static_cast<EntityKind>(kind);
    out.origin = static_cast<EntityOrigin>(origin);
    return true;
}

inline std::vector<uint8_t> EncodeEntityCreate(const EntityCreate& n) {
    uint8_t flags = uint8_t((n.hasDamage ? 1 : 0) | (n.isTrailer ? 2 : 0) | (n.serverOwned ? 4 : 0));
    std::vector<uint8_t> b;
    AppendU32LE(b, n.netId);
    AppendI32LE(b, n.bucket);
    b.push_back(n.schemaVersion);
    b.push_back(uint8_t(n.kind));
    b.push_back(uint8_t(n.origin));
    b.push_back(flags);
    AppendU64LE(b, n.modelHash);
    AppendPeerId(b, n.ownerPeerId);
    AppendU32LE(b, n.ownerEpoch);
    AppendI32LE(b, QuantMm(n.x));
    AppendI32LE(b, QuantMm(n.y));
    AppendI32LE(b, QuantMm(n.z));
    AppendU16LE(b, QuantHdg(n.yawRad));
    AppendI16LE(b, QuantCdeg(static_cast<float>(n.pitchDeg)));
    AppendI16LE(b, QuantCdeg(static_cast<float>(n.rollDeg)));
    AppendI16LE(b, QuantCms(n.velX));
    AppendI16LE(b, QuantCms(n.velY));
    AppendI16LE(b, QuantCms(n.velZ));
    AppendI32LE(b, n.health);
    AppendU32LE(b, n.stateFlags);
    AppendU32LE(b, n.scenario);
    AppendI16LE(b, QuantSteer(n.steer));
    AppendI16LE(b, QuantCms(n.fwdSpeed));
    AppendU32LE(b, n.linkedNetId);
    uint8_t seatCount = uint8_t((std::min)(size_t(8), n.seats.size()));
    b.push_back(seatCount);
    for (uint8_t i = 0; i < seatCount; ++i) {
        const EntitySeatOccupant& s = n.seats[i];
        b.push_back(uint8_t(int8_t(s.seat)));
        b.push_back(s.occupantKind);
        if (s.occupantKind == 2) AppendPeerId(b, s.peerId);
        else AppendU32LE(b, s.entityNetId);
    }
    AppendMetadata(b, n.metadata);
    if (n.hasDamage) AppendDamageBlock(b, n.damage);
    return b;
}

inline bool TryDecodeEntityCreate(const uint8_t* b, size_t len, EntityCreate& out) {
    out = EntityCreate{};
    ByteReader r{b, len, 0};
    uint8_t kind = 0, origin = 0, flags = 0;
    uint16_t yaw = 0;
    int32_t x = 0, y = 0, z = 0;
    int16_t pitch = 0, roll = 0, vx = 0, vy = 0, vz = 0, steer = 0, fwd = 0;
    if (!r.U32(out.netId) || !r.I32(out.bucket) || !r.U8(out.schemaVersion) ||
        !r.U8(kind) || !r.U8(origin) || !r.U8(flags) || !r.U64(out.modelHash) ||
        !r.PeerId(out.ownerPeerId) || !r.U32(out.ownerEpoch) ||
        !r.I32(x) || !r.I32(y) || !r.I32(z) || !r.U16(yaw) ||
        !r.I16(pitch) || !r.I16(roll) || !r.I16(vx) || !r.I16(vy) || !r.I16(vz) ||
        !r.I32(out.health) || !r.U32(out.stateFlags) || !r.U32(out.scenario) ||
        !r.I16(steer) || !r.I16(fwd) || !r.U32(out.linkedNetId) ||
        !ReadSeats(r, out.seats) || !ReadMetadata(r, out.metadata)) {
        return false;
    }
    out.kind = static_cast<EntityKind>(kind);
    out.origin = static_cast<EntityOrigin>(origin);
    out.x = x / 1000.0; out.y = y / 1000.0; out.z = z / 1000.0;
    out.yawRad = yaw * (6.283185307179586 / 65536.0);
    out.pitchDeg = pitch / 100.0; out.rollDeg = roll / 100.0;
    out.velX = vx / 100.0; out.velY = vy / 100.0; out.velZ = vz / 100.0;
    out.steer = steer / 32767.0f; out.fwdSpeed = fwd / 100.0f;
    out.isTrailer = (flags & 2) != 0;
    out.serverOwned = (flags & 4) != 0;
    out.hasDamage = (flags & 1) != 0;
    if (out.hasDamage && !ReadDamageBlock(r, out.damage)) return false;
    return true;
}

inline std::vector<uint8_t> EncodeEntitySnapshot(const EntitySnapshot& n) {
    uint16_t flags = 0;
    if (n.hasSeats) flags |= 1;
    if (n.hasMetadata) flags |= 2;
    if (n.hasDamage) flags |= 4;
    std::vector<uint8_t> b;
    AppendU32LE(b, n.netId);
    AppendU32LE(b, n.ownerEpoch);
    AppendU32LE(b, n.sequence);
    AppendU16LE(b, flags);
    AppendU16LE(b, 0);
    AppendI32LE(b, QuantMm(n.x));
    AppendI32LE(b, QuantMm(n.y));
    AppendI32LE(b, QuantMm(n.z));
    AppendU16LE(b, QuantHdg(n.yawRad));
    AppendI16LE(b, QuantCdeg(static_cast<float>(n.pitchDeg)));
    AppendI16LE(b, QuantCdeg(static_cast<float>(n.rollDeg)));
    AppendI16LE(b, QuantCms(n.velX));
    AppendI16LE(b, QuantCms(n.velY));
    AppendI16LE(b, QuantCms(n.velZ));
    AppendI32LE(b, n.health);
    AppendU32LE(b, n.stateFlags);
    AppendU32LE(b, n.scenario);
    AppendI16LE(b, QuantSteer(n.steer));
    AppendI16LE(b, QuantCms(n.fwdSpeed));
    AppendU32LE(b, n.linkedNetId);
    if (n.hasSeats) {
        uint8_t count = uint8_t((std::min)(size_t(8), n.seats.size()));
        b.push_back(count);
        for (uint8_t i = 0; i < count; ++i) {
            const EntitySeatOccupant& s = n.seats[i];
            b.push_back(uint8_t(int8_t(s.seat)));
            b.push_back(s.occupantKind);
            if (s.occupantKind == 2) AppendPeerId(b, s.peerId);
            else AppendU32LE(b, s.entityNetId);
        }
    }
    if (n.hasMetadata) AppendMetadata(b, n.metadata);
    if (n.hasDamage) AppendDamageBlock(b, n.damage);
    return b;
}

inline bool TryDecodeEntitySnapshot(const uint8_t* b, size_t len, EntitySnapshot& out) {
    out = EntitySnapshot{};
    ByteReader r{b, len, 0};
    uint16_t flags = 0, yaw = 0;
    int32_t x = 0, y = 0, z = 0;
    int16_t pitch = 0, roll = 0, vx = 0, vy = 0, vz = 0, steer = 0, fwd = 0;
    if (!r.U32(out.netId) || !r.U32(out.ownerEpoch) || !r.U32(out.sequence) ||
        !r.U16(flags) || !r.Skip(2) ||
        !r.I32(x) || !r.I32(y) || !r.I32(z) || !r.U16(yaw) ||
        !r.I16(pitch) || !r.I16(roll) || !r.I16(vx) || !r.I16(vy) || !r.I16(vz) ||
        !r.I32(out.health) || !r.U32(out.stateFlags) || !r.U32(out.scenario) ||
        !r.I16(steer) || !r.I16(fwd) || !r.U32(out.linkedNetId)) {
        return false;
    }
    out.x = x / 1000.0; out.y = y / 1000.0; out.z = z / 1000.0;
    out.yawRad = yaw * (6.283185307179586 / 65536.0);
    out.pitchDeg = pitch / 100.0; out.rollDeg = roll / 100.0;
    out.velX = vx / 100.0; out.velY = vy / 100.0; out.velZ = vz / 100.0;
    out.steer = steer / 32767.0f; out.fwdSpeed = fwd / 100.0f;
    out.hasSeats = (flags & 1) != 0;
    out.hasMetadata = (flags & 2) != 0;
    out.hasDamage = (flags & 4) != 0;
    if (out.hasSeats && !ReadSeats(r, out.seats)) return false;
    if (out.hasMetadata && !ReadMetadata(r, out.metadata)) return false;
    if (out.hasDamage && !ReadDamageBlock(r, out.damage)) return false;
    return true;
}

inline std::vector<uint8_t> EncodeEntityDespawn(const EntityDespawn& n) {
    std::vector<uint8_t> b;
    AppendU32LE(b, n.netId);
    b.push_back(uint8_t(n.reason));
    b.push_back(0); b.push_back(0); b.push_back(0);
    return b;
}

inline bool TryDecodeEntityDespawn(const uint8_t* b, size_t len, EntityDespawn& out) {
    out = EntityDespawn{};
    ByteReader r{b, len, 0};
    uint8_t reason = 0;
    if (!r.U32(out.netId) || !r.U8(reason) || !r.Skip(3)) return false;
    out.reason = static_cast<EntityDespawnReason>(reason);
    return true;
}

inline std::vector<uint8_t> EncodeOwnerClaimReq(const OwnerClaimReq& n) {
    std::vector<uint8_t> b;
    AppendU32LE(b, n.netId);
    AppendU32LE(b, n.requestId);
    b.push_back(uint8_t(n.reason));
    b.push_back(uint8_t(int8_t(n.requestedSeat)));
    AppendU16LE(b, 0);
    return b;
}

inline bool TryDecodeOwnerClaimReq(const uint8_t* b, size_t len, OwnerClaimReq& out) {
    out = OwnerClaimReq{};
    ByteReader r{b, len, 0};
    uint8_t reason = 0;
    if (!r.U32(out.netId) || !r.U32(out.requestId) || !r.U8(reason) ||
        !r.I8(out.requestedSeat) || !r.Skip(2)) return false;
    out.reason = static_cast<OwnerClaimReason>(reason);
    return true;
}

inline std::vector<uint8_t> EncodeOwnerTransfer(const OwnerTransfer& n) {
    std::vector<uint8_t> b;
    AppendU32LE(b, n.netId);
    AppendU32LE(b, n.ownerEpoch);
    b.push_back(uint8_t(n.origin));
    b.push_back(uint8_t(n.reason));
    AppendU16LE(b, n.flags);
    AppendPeerId(b, n.ownerPeerId);
    return b;
}

inline bool TryDecodeOwnerTransfer(const uint8_t* b, size_t len, OwnerTransfer& out) {
    out = OwnerTransfer{};
    ByteReader r{b, len, 0};
    uint8_t origin = 0, reason = 0;
    if (!r.U32(out.netId) || !r.U32(out.ownerEpoch) || !r.U8(origin) ||
        !r.U8(reason) || !r.U16(out.flags) || !r.PeerId(out.ownerPeerId)) return false;
    out.origin = static_cast<EntityOrigin>(origin);
    out.reason = static_cast<OwnerTransferReason>(reason);
    return true;
}

inline std::vector<uint8_t> EncodeVoiceFrame(const VoiceFrame& vf) {
    std::string sid = vf.senderId.size() > 64 ? vf.senderId.substr(0, 64) : vf.senderId;
    size_t plen = (std::min)(vf.payload.size(), size_t(512));
    std::vector<uint8_t> b;
    b.reserve(9 + sid.size() + plen);
    b.push_back(vf.codec);
    b.push_back(vf.channel);
    AppendU32LE(b, vf.sequence);
    b.push_back(uint8_t(sid.size()));
    b.insert(b.end(), sid.begin(), sid.end());
    AppendU16LE(b, uint16_t(plen));
    if (plen > 0) b.insert(b.end(), vf.payload.begin(), vf.payload.begin() + ptrdiff_t(plen));
    return b;
}

inline bool TryDecodeVoiceFrame(const uint8_t* b, size_t len, VoiceFrame& out) {
    if (!b || len < 9) return false;
    out = VoiceFrame{};
    size_t p = 0;
    out.codec = b[p++];
    out.channel = b[p++];
    out.sequence = crypto::Load32LE(b + p); p += 4;
    size_t sl = b[p++];
    if (sl > 64 || len < p + sl + 2) return false;
    out.senderId.assign(reinterpret_cast<const char*>(b + p), sl);
    p += sl;
    uint16_t plen = ReadU16LE(b + p); p += 2;
    if (plen > 512 || len < p + plen) return false;
    if (plen > 0) out.payload.assign(b + p, b + p + plen);
    return true;
}

inline std::vector<uint8_t> BuildClientHello(uint16_t minP, uint16_t maxP, const uint8_t* nonce16, const std::string& tag) {
    std::string t = tag.size() > 32 ? tag.substr(0, 32) : tag;
    std::vector<uint8_t> b{kS2Magic0, kS2Magic1, uint8_t(PacketKind::ClientHello), uint8_t(kCurrentProtocol)};
    AppendU16LE(b, minP);
    AppendU16LE(b, maxP);
    b.insert(b.end(), nonce16, nonce16 + 16);
    b.push_back(uint8_t(t.size()));
    b.insert(b.end(), t.begin(), t.end());
    return b;
}

inline std::vector<uint8_t> BuildClientAuth(
    uint16_t chosenProto, const uint8_t* nonce16, const uint8_t* cookie32,
    const uint8_t* xPub32, const uint8_t* edPub32, uint32_t caps,
    const uint8_t* edSeed32, const std::string& pid, const std::string& tok) {
    std::vector<uint8_t> b{kS2Magic0, kS2Magic1, uint8_t(PacketKind::ClientAuth), uint8_t(chosenProto)};
    AppendU16LE(b, chosenProto);
    b.insert(b.end(), nonce16, nonce16 + 16);
    b.insert(b.end(), cookie32, cookie32 + 32);
    b.insert(b.end(), xPub32, xPub32 + 32);
    b.insert(b.end(), edPub32, edPub32 + 32);
    AppendU32LE(b, caps);
    std::string cp = pid.size() > 64 ? pid.substr(0, 64) : pid;
    std::string ct = tok.size() > 128 ? tok.substr(0, 128) : tok;
    b.push_back(uint8_t(cp.size())); b.insert(b.end(), cp.begin(), cp.end());
    b.push_back(uint8_t(ct.size())); b.insert(b.end(), ct.begin(), ct.end());
    auto sig = crypto::Ed25519Sign(edSeed32, b.data(), b.size());
    b.insert(b.end(), sig.begin(), sig.end());
    return b;
}

inline std::vector<Tlv> ParseTlvs(const uint8_t* inner, size_t len) {
    std::vector<Tlv> out;
    size_t pos = 0;
    while (pos + 3 <= len) {
        uint8_t tag = inner[pos++];
        uint16_t l = ReadU16LE(inner + pos); pos += 2;
        if (pos + l > len) break;
        Tlv t{};
        t.tag = tag;
        t.payload.assign(inner + pos, inner + pos + l);
        out.push_back(std::move(t));
        pos += l;
    }
    return out;
}

}  // namespace wire

// ---------- Reliable ordered lane + QPC adaptive timeline + Client Session ----------
class ReliableLane {
public:
    explicit ReliableLane(uint8_t laneId = 0) : laneId_(laneId) {}

    void Enqueue(uint8_t tag, std::vector<uint8_t> payload) {
        std::lock_guard<std::mutex> lk(mu_);
        pending_.push_back(OutItem{nextSeq_++, tag, std::move(payload), 0, 0, 0});
    }

    std::vector<Tlv> PollOutgoing(ULONGLONG nowMs, int maxFrames = 12) {
        std::vector<Tlv> out;
        std::lock_guard<std::mutex> lk(mu_);
        uint64_t rto = ComputeRtoUnlocked();
        for (auto& kv : inflight_) {
            if (int(out.size()) >= maxFrames) break;
            if (nowMs >= kv.second.nextRetryMs) {
                kv.second.retries++;
                kv.second.nextRetryMs = nowMs + (std::min)(1500ULL, rto * static_cast<uint64_t>((std::min)(4, kv.second.retries + 1)));
                out.push_back(Wrap(kv.second));
            }
        }
        while (inflight_.size() < 64 && !pending_.empty() && int(out.size()) < maxFrames) {
            OutItem item = std::move(pending_.front());
            pending_.pop_front();
            item.sentAtMs = nowMs;
            item.nextRetryMs = nowMs + rto;
            uint32_t s = item.seq;
            out.push_back(Wrap(item));
            inflight_[s] = std::move(item);
        }
        return out;
    }

    void OnIncomingAck(const uint8_t* b, size_t len, ULONGLONG nowMs) {
        if (len < 9 || b[0] != laneId_) return;
        uint32_t ackSeq = crypto::Load32LE(b + 1);
        uint32_t ackBits = crypto::Load32LE(b + 5);
        if (ackSeq == 0) return;
        std::lock_guard<std::mutex> lk(mu_);
        for (auto it = inflight_.begin(); it != inflight_.end();) {
            uint32_t s = it->first;
            if (s <= ackSeq) {
                uint32_t diff = ackSeq - s;
                if (diff == 0 || (diff < 32 && (ackBits & (1u << diff)) != 0)) {
                    if (it->second.retries == 0 && nowMs >= it->second.sentAtMs) {
                        UpdateRttUnlocked(double(nowMs - it->second.sentAtMs));
                    }
                    it = inflight_.erase(it);
                    continue;
                }
            }
            ++it;
        }
    }

    std::vector<Tlv> OnIncomingFrame(const uint8_t* b, size_t len, Tlv& outAck) {
        std::vector<Tlv> delivered;
        if (len >= 8 && b[0] == laneId_) {
            uint32_t seq = crypto::Load32LE(b + 1);
            uint8_t tag = b[5];
            uint16_t ilen = wire::ReadU16LE(b + 6);
            if (8 + ilen <= len) {
                std::lock_guard<std::mutex> lk(mu_);
                if (seq >= expectedRecv_ && reorder_.count(seq) == 0) {
                    reorder_[seq] = Tlv{tag, std::vector<uint8_t>(b + 8, b + 8 + ilen)};
                }
                RecordRecvUnlocked(seq);
                while (true) {
                    auto it = reorder_.find(expectedRecv_);
                    if (it == reorder_.end()) break;
                    delivered.push_back(std::move(it->second));
                    reorder_.erase(it);
                    expectedRecv_++;
                }
            }
        }
        std::lock_guard<std::mutex> lk(mu_);
        outAck.tag = uint8_t(Tag::ReliableAck);
        outAck.payload.resize(9);
        outAck.payload[0] = laneId_;
        crypto::Store32LE(outAck.payload.data() + 1, highestRecv_);
        crypto::Store32LE(outAck.payload.data() + 5, recvBits_);
        return delivered;
    }

    void Reset() {
        std::lock_guard<std::mutex> lk(mu_);
        pending_.clear(); inflight_.clear(); reorder_.clear();
        nextSeq_ = expectedRecv_ = 1; highestRecv_ = recvBits_ = 0;
        srtt_ = 120.0; rttvar_ = 60.0; hasRtt_ = false;
    }

    double GetSrttMs() const {
        std::lock_guard<std::mutex> lk(mu_);
        return srtt_;
    }

private:
    struct OutItem { uint32_t seq; uint8_t tag; std::vector<uint8_t> payload; ULONGLONG sentAtMs; ULONGLONG nextRetryMs; int retries; };

    Tlv Wrap(const OutItem& item) const {
        Tlv t{};
        t.tag = uint8_t(Tag::ReliableFrame);
        t.payload.reserve(8 + item.payload.size());
        t.payload.push_back(laneId_);
        wire::AppendU32LE(t.payload, item.seq);
        t.payload.push_back(item.tag);
        wire::AppendU16LE(t.payload, static_cast<uint16_t>(item.payload.size()));
        t.payload.insert(t.payload.end(), item.payload.begin(), item.payload.end());
        return t;
    }

    void RecordRecvUnlocked(uint32_t seq) {
        if (highestRecv_ == 0) { highestRecv_ = seq; recvBits_ = 1u; return; }
        if (seq > highestRecv_) {
            uint32_t sh = seq - highestRecv_;
            recvBits_ = (sh >= 32) ? 1u : ((recvBits_ << sh) | 1u);
            highestRecv_ = seq;
        } else {
            uint32_t d = highestRecv_ - seq;
            if (d < 32) recvBits_ |= (1u << d);
        }
    }

    uint64_t ComputeRtoUnlocked() const {
        double v = std::round(srtt_ + (std::max)(15.0, 4.0 * rttvar_));
        return static_cast<uint64_t>((std::max)(80.0, (std::min)(1500.0, v)));
    }

    void UpdateRttUnlocked(double ms) {
        if (!hasRtt_) { hasRtt_ = true; srtt_ = ms; rttvar_ = ms * 0.5; return; }
        rttvar_ = 0.75 * rttvar_ + 0.25 * std::fabs(srtt_ - ms);
        srtt_ = 0.875 * srtt_ + 0.125 * ms;
    }

    mutable std::mutex mu_;
    uint8_t laneId_;
    std::deque<OutItem> pending_;
    std::map<uint32_t, OutItem> inflight_;
    std::map<uint32_t, Tlv> reorder_;
    uint32_t nextSeq_ = 1;
    uint32_t expectedRecv_ = 1;
    uint32_t highestRecv_ = 0;
    uint32_t recvBits_ = 0;
    double srtt_ = 120.0;
    double rttvar_ = 60.0;
    bool hasRtt_ = false;
};

enum class SessionState { Idle, SentHello, SentAuth, Connected, LegacyFallback };

struct Snet2InboundResults {
    std::vector<MovementNode> movements;
    std::vector<VehicleDamageNode> vehDamages;
    std::vector<BucketAssign> bucketAssigns;
    std::vector<SpawnPermit> spawnPermits;
    std::vector<EntityCreate> entityCreates;
    std::vector<EntityDespawn> entityDespawns;
    std::vector<EntitySnapshot> entitySnapshots;
    std::vector<OwnerTransfer> ownerTransfers;
    struct AppItem { std::string pid; uint64_t pedModel; std::vector<uint32_t> items; };
    std::vector<AppItem> appearances;
    std::vector<VoiceFrame> voiceFrames;
    std::vector<std::string> textDatagrams;
    std::string warningLog;
    bool handshakeCompletedNow = false;
    bool tofuMismatch = false;
};

class Snet2ClientSession {
public:
    void Configure(const std::wstring& modDir, const std::string& endpoint, const std::string& pid, const std::string& token) {
        std::lock_guard<std::mutex> lk(mu_);
        if (endpoint_ != endpoint || playerId_ != pid || token_ != token) {
            ResetLocked();
            modDir_ = modDir;
            endpoint_ = endpoint;
            playerId_ = pid;
            token_ = token;
            crypto::LoadOrCreateIdentityKey(modDir_, edSeed_, edPub_);
        }
    }

    void Reset() {
        std::lock_guard<std::mutex> lk(mu_);
        ResetLocked();
    }

    bool IsConnected() const {
        std::lock_guard<std::mutex> lk(mu_);
        return state_ == SessionState::Connected;
    }

    bool IsLegacyFallback() const {
        std::lock_guard<std::mutex> lk(mu_);
        return state_ == SessionState::LegacyFallback;
    }

    bool HasCap(uint32_t cap) const {
        std::lock_guard<std::mutex> lk(mu_);
        return state_ == SessionState::Connected && (negotiatedCaps_ & cap) != 0;
    }

    double GetAdaptiveRenderDelayMs() const {
        std::lock_guard<std::mutex> lk(mu_);
        return adaptiveDelayMs_;
    }

    double GetSrttMs() const {
        std::lock_guard<std::mutex> lk(mu_);
        return lane0_.GetSrttMs();
    }

    std::vector<std::vector<uint8_t>> StepHandshakeAndMaintenance(ULONGLONG nowMs) {
        std::vector<std::vector<uint8_t>> out;
        std::lock_guard<std::mutex> lk(mu_);
        if (playerId_.empty() || token_.empty()) return out;

        if (state_ == SessionState::Idle) {
            StartHandshakeLocked(nowMs);
            out.push_back(wire::BuildClientHello(kMinProtocol, kCurrentProtocol, clientNonce_.data(), "v2.24.0"));
            return out;
        }
        if ((state_ == SessionState::SentHello || state_ == SessionState::SentAuth)) {
            if (handshakeStartMs_ != 0 && nowMs > handshakeStartMs_ && (nowMs - handshakeStartMs_) > 1800ULL) {
                state_ = SessionState::LegacyFallback;
                fallbackAtMs_ = nowMs;
            } else if (nowMs >= lastHandshakeTxMs_ && (nowMs - lastHandshakeTxMs_) >= 450ULL) {
                lastHandshakeTxMs_ = nowMs;
                out.push_back(wire::BuildClientHello(kMinProtocol, kCurrentProtocol, clientNonce_.data(), "v2.24.0"));
            }
            return out;
        }
        if (state_ == SessionState::Connected) {
            while (!pendingUnreliablePackets_.empty() && out.size() < 12) {
                out.push_back(std::move(pendingUnreliablePackets_.front()));
                pendingUnreliablePackets_.pop_front();
            }
            std::vector<Tlv> frame = lane0_.PollOutgoing(nowMs, 10);
            if (nowMs >= lastPingMs_ && (nowMs - lastPingMs_) >= 2000ULL) {
                lastPingMs_ = nowMs;
                LARGE_INTEGER qpc{};
                QueryPerformanceCounter(&qpc);
                Tlv ping{uint8_t(Tag::Ping), {}};
                ping.payload.resize(8);
                crypto::Store64LE(ping.payload.data(), static_cast<uint64_t>(qpc.QuadPart));
                frame.push_back(std::move(ping));
            }
            if (!frame.empty()) out.push_back(SealPacketLocked(frame));
        }
        return out;
    }

    std::vector<uint8_t> SealMovementPacket(const MovementNode& mv) {
        std::lock_guard<std::mutex> lk(mu_);
        if (state_ != SessionState::Connected) return {};
        return SealPacketLocked({Tlv{uint8_t(Tag::NodeMovement), wire::EncodeMovement(mv)}});
    }

    std::vector<uint8_t> SealVehicleDamagePacket(const VehicleDamageNode& vd) {
        std::lock_guard<std::mutex> lk(mu_);
        if (state_ != SessionState::Connected) return {};
        return SealPacketLocked({Tlv{uint8_t(Tag::NodeVehicleDamage), wire::EncodeVehicleDamage(vd)}});
    }

    std::vector<uint8_t> SealVoiceFramePacket(const VoiceFrame& vf) {
        std::lock_guard<std::mutex> lk(mu_);
        if (state_ != SessionState::Connected) return {};
        return SealPacketLocked({Tlv{uint8_t(Tag::VoiceOpusFrame), wire::EncodeVoiceFrame(vf)}});
    }

    void SendReliableEntitySpawnReq(const EntitySpawnReq& req) {
        std::lock_guard<std::mutex> lk(mu_);
        if (state_ != SessionState::Connected) return;
        lane0_.Enqueue(uint8_t(Tag::EntitySpawnReq), wire::EncodeEntitySpawnReq(req));
    }

    void SendReliableOwnerClaimReq(const OwnerClaimReq& req) {
        std::lock_guard<std::mutex> lk(mu_);
        if (state_ != SessionState::Connected) return;
        lane0_.Enqueue(uint8_t(Tag::OwnerClaimReq), wire::EncodeOwnerClaimReq(req));
    }

    std::vector<uint8_t> SealEntitySnapshotPacket(const EntitySnapshot& snapshot) {
        std::lock_guard<std::mutex> lk(mu_);
        if (state_ != SessionState::Connected) return {};
        return SealPacketLocked({Tlv{uint8_t(Tag::EntitySnapshot), wire::EncodeEntitySnapshot(snapshot)}});
    }

    // Unreliable owner snapshots are sealed now and flushed by the network thread
    // on the next maintenance pass. This keeps RAGE/main-thread code out of socket I/O.
    void SendEntitySnapshot(const EntitySnapshot& snapshot) {
        std::lock_guard<std::mutex> lk(mu_);
        if (state_ != SessionState::Connected) return;
        if (pendingUnreliablePackets_.size() >= 64) pendingUnreliablePackets_.pop_front();
        pendingUnreliablePackets_.push_back(
            SealPacketLocked({Tlv{uint8_t(Tag::EntitySnapshot), wire::EncodeEntitySnapshot(snapshot)}}));
    }

    std::vector<uint8_t> SealLegacyTextTunnel(const std::string& text) {
        std::lock_guard<std::mutex> lk(mu_);
        if (state_ != SessionState::Connected) return {};
        return SealPacketLocked({Tlv{uint8_t(Tag::LegacyTextTunnel), std::vector<uint8_t>(text.begin(), text.end())}});
    }

    void SendReliableBucket(int32_t bucketId) {
        std::lock_guard<std::mutex> lk(mu_);
        if (state_ != SessionState::Connected) return;
        lane0_.Enqueue(uint8_t(Tag::BucketAssign), wire::EncodeBucketAssign(BucketAssign{bucketId, "", -1, -1}));
    }

    void SendReliableAppearance(const std::string& pid, uint64_t pedModel, const std::vector<uint32_t>& items) {
        std::lock_guard<std::mutex> lk(mu_);
        if (state_ != SessionState::Connected) return;
        lane0_.Enqueue(uint8_t(Tag::NodeAppearance), wire::EncodeAppearance(pid, pedModel, items));
    }

    bool OnReceiveDatagram(const uint8_t* raw, size_t len, ULONGLONG nowMs, Snet2InboundResults& res, std::vector<std::vector<uint8_t>>& outReplies) {
        if (len < 4 || raw[0] != kS2Magic0 || raw[1] != kS2Magic1) return false;
        PacketKind kind = static_cast<PacketKind>(raw[2]);
        std::lock_guard<std::mutex> lk(mu_);

        if (kind == PacketKind::ServerChallenge && len >= 54 && (state_ == SessionState::SentHello || state_ == SessionState::SentAuth)) {
            if (!crypto::SecureEquals(raw + 6, clientNonce_.data(), 16)) return true;
            uint16_t chosen = wire::ReadU16LE(raw + 4);
            std::vector<uint8_t> auth = wire::BuildClientAuth(
                chosen, clientNonce_.data(), raw + 22, xPub_.data(), edPub_.data(),
                kCapsAllImplemented, edSeed_.data(), playerId_, token_);
            lastAuthHash_ = crypto::Sha256(auth.data(), auth.size());
            state_ = SessionState::SentAuth;
            lastHandshakeTxMs_ = nowMs;
            outReplies.push_back(std::move(auth));
            return true;
        }

        if (kind == PacketKind::ServerHello && len >= 190 && state_ == SessionState::SentAuth) {
            if (!crypto::SecureEquals(raw + 14, clientNonce_.data(), 16) ||
                !crypto::SecureEquals(raw + 94, lastAuthHash_.data(), 32)) {
                return true;
            }
            const uint8_t* srvEdPub = raw + 62;
            if (!crypto::Ed25519Verify(srvEdPub, raw, 126, raw + 126)) {
                res.warningLog = "SNET2 rejected ServerHello with invalid Ed25519 signature";
                return true;
            }
            crypto::TofuStatus tofu = crypto::VerifyOrPinServerTofu(modDir_, endpoint_, srvEdPub);
            if (tofu == crypto::TofuStatus::Mismatch) {
                res.tofuMismatch = true;
                res.warningLog = "SECURITY WARNING: Server Ed25519 identity key changed (TOFU mismatch)!";
                return true;
            }
            sessionId_ = crypto::Load32LE(raw + 6);
            negotiatedCaps_ = crypto::Load32LE(raw + 10);
            auto shared = crypto::X25519ScalarMult(xPriv_.data(), raw + 30);
            auto fullHash = crypto::Sha256(raw, 126);
            keys_ = crypto::DeriveSessionKeys(shared.data(), fullHash.data());
            crypto::SecureZero(shared.data(), shared.size());
            replay_.Reset();
            lane0_.Reset();
            nextSendSeq_ = 0;
            state_ = SessionState::Connected;
            res.handshakeCompletedNow = true;
            if (tofu == crypto::TofuStatus::PinnedNew) {
                res.warningLog = "SNET2 pinned new server Ed25519 identity key (TOFU)";
            }
            return true;
        }

        if (kind == PacketKind::EncryptedData && state_ == SessionState::Connected && len >= kEncryptedHeaderSize + 16) {
            uint64_t seq = wire::ReadU64LE(raw + 8);
            if (!replay_.CanAccept(seq)) return true;
            uint8_t nonce[12]{};
            std::memcpy(nonce, keys_.s2cIv.data(), 4);
            crypto::Store64LE(nonce + 4, seq);
            std::vector<uint8_t> plain;
            if (!crypto::AeadOpen(keys_.s2cKey.data(), nonce, raw, kEncryptedHeaderSize, raw + kEncryptedHeaderSize, len - kEncryptedHeaderSize, plain)) {
                return true;
            }
            replay_.RecordAccepted(seq);

            std::vector<Tlv> acksToSend;
            for (const Tlv& tlv : wire::ParseTlvs(plain.data(), plain.size())) {
                switch (static_cast<Tag>(tlv.tag)) {
                    case Tag::Pong:
                        if (tlv.payload.size() >= 8) UpdateQpcRttLocked(wire::ReadU64LE(tlv.payload.data()));
                        break;
                    case Tag::ReliableAck:
                        lane0_.OnIncomingAck(tlv.payload.data(), tlv.payload.size(), nowMs);
                        break;
                    case Tag::ReliableFrame: {
                        Tlv ack{};
                        auto items = lane0_.OnIncomingFrame(tlv.payload.data(), tlv.payload.size(), ack);
                        acksToSend.push_back(std::move(ack));
                        for (const Tlv& it : items) DispatchInnerTlv(it, res);
                        break;
                    }
                    default:
                        DispatchInnerTlv(tlv, res);
                        break;
                }
            }
            if (!acksToSend.empty()) outReplies.push_back(SealPacketLocked(acksToSend));
            return true;
        }
        return true;
    }

private:
    void StartHandshakeLocked(ULONGLONG nowMs) {
        crypto::RandomBytes(clientNonce_.data(), 16);
        crypto::RandomBytes(xPriv_.data(), 32);
        xPub_ = crypto::X25519PublicKey(xPriv_.data());
        handshakeStartMs_ = nowMs;
        lastHandshakeTxMs_ = nowMs;
        state_ = SessionState::SentHello;
    }

    void ResetLocked() {
        state_ = SessionState::Idle;
        sessionId_ = 0; negotiatedCaps_ = 0; nextSendSeq_ = 0;
        handshakeStartMs_ = lastHandshakeTxMs_ = lastPingMs_ = fallbackAtMs_ = 0;
        replay_.Reset(); lane0_.Reset(); pendingUnreliablePackets_.clear();
    }

    std::vector<uint8_t> SealPacketLocked(const std::vector<Tlv>& tlvs) {
        std::vector<uint8_t> plain;
        for (const Tlv& t : tlvs) {
            plain.push_back(t.tag);
            wire::AppendU16LE(plain, static_cast<uint16_t>(t.payload.size()));
            plain.insert(plain.end(), t.payload.begin(), t.payload.end());
        }
        uint64_t seq = ++nextSendSeq_;
        std::vector<uint8_t> hdr{kS2Magic0, kS2Magic1, uint8_t(PacketKind::EncryptedData), uint8_t(kCurrentProtocol)};
        wire::AppendU32LE(hdr, sessionId_);
        wire::AppendU64LE(hdr, seq);
        wire::AppendU16LE(hdr, kCurrentProtocol);
        uint8_t nonce[12]{};
        std::memcpy(nonce, keys_.c2sIv.data(), 4);
        crypto::Store64LE(nonce + 4, seq);
        std::vector<uint8_t> sealed = crypto::AeadSeal(
            keys_.c2sKey.data(), nonce, hdr.data(), hdr.size(), plain.data(), plain.size());
        hdr.insert(hdr.end(), sealed.begin(), sealed.end());
        return hdr;
    }

    void UpdateQpcRttLocked(uint64_t sentQpc) {
        LARGE_INTEGER now{}, freq{};
        QueryPerformanceCounter(&now);
        QueryPerformanceFrequency(&freq);
        if (freq.QuadPart <= 0 || static_cast<uint64_t>(now.QuadPart) < sentQpc) return;
        double rttMs = double(uint64_t(now.QuadPart) - sentQpc) * 1000.0 / double(freq.QuadPart);
        rttMs = (std::max)(1.0, (std::min)(1000.0, rttMs));
        if (!hasQpcRtt_) {
            hasQpcRtt_ = true; qpcRttMs_ = rttMs; qpcJitterMs_ = 5.0;
        } else {
            qpcJitterMs_ = 0.75 * qpcJitterMs_ + 0.25 * std::fabs(rttMs - qpcRttMs_);
            qpcRttMs_ = 0.875 * qpcRttMs_ + 0.125 * rttMs;
        }
        adaptiveDelayMs_ = (std::max)(45.0, (std::min)(180.0, qpcRttMs_ * 0.5 + 2.0 * qpcJitterMs_));
    }

    static void DispatchInnerTlv(const Tlv& t, Snet2InboundResults& res) {
        switch (static_cast<Tag>(t.tag)) {
            case Tag::NodeMovement: {
                MovementNode mv{};
                if (wire::TryDecodeMovement(t.payload.data(), t.payload.size(), mv))
                    res.movements.push_back(std::move(mv));
                break;
            }
            case Tag::NodeVehicleDamage: {
                VehicleDamageNode vd{};
                if (wire::TryDecodeVehicleDamage(t.payload.data(), t.payload.size(), vd))
                    res.vehDamages.push_back(vd);
                break;
            }
            case Tag::NodeAppearance: {
                Snet2InboundResults::AppItem ap{};
                if (wire::TryDecodeAppearance(t.payload.data(), t.payload.size(), ap.pid, ap.pedModel, ap.items))
                    res.appearances.push_back(std::move(ap));
                break;
            }
            case Tag::BucketAssign: {
                BucketAssign ba{};
                if (wire::TryDecodeBucketAssign(t.payload.data(), t.payload.size(), ba))
                    res.bucketAssigns.push_back(std::move(ba));
                break;
            }
            case Tag::SpawnPermit: {
                SpawnPermit sp{};
                if (wire::TryDecodeSpawnPermit(t.payload.data(), t.payload.size(), sp))
                    res.spawnPermits.push_back(std::move(sp));
                break;
            }
            case Tag::EntityCreate: {
                EntityCreate ec{};
                if (wire::TryDecodeEntityCreate(t.payload.data(), t.payload.size(), ec))
                    res.entityCreates.push_back(std::move(ec));
                break;
            }
            case Tag::EntityDespawn: {
                EntityDespawn ed{};
                if (wire::TryDecodeEntityDespawn(t.payload.data(), t.payload.size(), ed))
                    res.entityDespawns.push_back(std::move(ed));
                break;
            }
            case Tag::EntitySnapshot: {
                EntitySnapshot es{};
                if (wire::TryDecodeEntitySnapshot(t.payload.data(), t.payload.size(), es))
                    res.entitySnapshots.push_back(std::move(es));
                break;
            }
            case Tag::OwnerTransfer: {
                OwnerTransfer ot{};
                if (wire::TryDecodeOwnerTransfer(t.payload.data(), t.payload.size(), ot))
                    res.ownerTransfers.push_back(std::move(ot));
                break;
            }
            case Tag::VoiceOpusFrame: {
                VoiceFrame vf{};
                if (wire::TryDecodeVoiceFrame(t.payload.data(), t.payload.size(), vf))
                    res.voiceFrames.push_back(std::move(vf));
                break;
            }
            case Tag::LegacyTextTunnel:
                res.textDatagrams.emplace_back(t.payload.begin(), t.payload.end());
                break;
            default:
                break;
        }
    }

    mutable std::mutex mu_;
    std::wstring modDir_;
    std::string endpoint_;
    std::string playerId_;
    std::string token_;
    SessionState state_ = SessionState::Idle;
    std::array<uint8_t, 32> edSeed_{};
    std::array<uint8_t, 32> edPub_{};
    std::array<uint8_t, 32> xPriv_{};
    std::array<uint8_t, 32> xPub_{};
    std::array<uint8_t, 16> clientNonce_{};
    std::array<uint8_t, 32> lastAuthHash_{};
    uint32_t sessionId_ = 0;
    uint32_t negotiatedCaps_ = 0;
    uint64_t nextSendSeq_ = 0;
    crypto::Snet2SessionKeys keys_{};
    crypto::AntiReplayWindow256 replay_;
    ReliableLane lane0_{0};
    std::deque<std::vector<uint8_t>> pendingUnreliablePackets_;
    ULONGLONG handshakeStartMs_ = 0;
    ULONGLONG lastHandshakeTxMs_ = 0;
    ULONGLONG lastPingMs_ = 0;
    ULONGLONG fallbackAtMs_ = 0;
    bool hasQpcRtt_ = false;
    double qpcRttMs_ = 40.0;
    double qpcJitterMs_ = 8.0;
    double adaptiveDelayMs_ = 75.0;
};

inline bool SelfCheckSnet2Wire(std::string& outDetail) {
    uint8_t nonce[16]{};
    for (int i = 0; i < 16; ++i) nonce[i] = uint8_t(i);
    auto hello = wire::BuildClientHello(kMinProtocol, kCurrentProtocol, nonce, "v2");
    if (crypto::ToHex(hello.data(), hello.size()) != "5332010201000200000102030405060708090a0b0c0d0e0f027632") {
        outDetail = "ClientHello golden vector mismatch";
        return false;
    }

    uint8_t q5[5]{};
    wire::PackQuat40(0.70710678f, 0.0f, 0.5f, 0.5f, q5);
    float w, x, y, z;
    wire::UnpackQuat40(q5, w, x, y, z);
    if (std::fabs(w - 0.70710678f) > 0.002f || std::fabs(y - 0.5f) > 0.002f) {
        outDetail = "PackQuat40 roundtrip mismatch";
        return false;
    }

    MovementNode mv{};
    mv.playerId = "pA"; mv.sequence = 42; mv.x = -822.125; mv.y = -676.250; mv.z = 82.5;
    mv.headingRad = 1.5; mv.velX = 10.5; mv.velY = -2.25; mv.velZ = 0.5;
    mv.seat = 0; mv.vehNetId = 0x5EED0001u; mv.vehModel = 0x1122334455667788ULL; mv.pedModel = 0x072B3FF4ULL;
    mv.weaponHash = 0x1B06D571u; mv.health = 200; mv.armour = 50; mv.combatFlags = 3u;
    mv.vehSteer = -0.25f; mv.vehFwdSpeed = 12.34f; mv.vehFlags = 5u; mv.bucketId = 2;
    auto enc = wire::EncodeMovement(mv);
    enc.push_back(0xDE); enc.push_back(0xAD);
    MovementNode dec{};
    if (!wire::TryDecodeMovement(enc.data(), enc.size(), dec) ||
        dec.playerId != "pA" || dec.sequence != 42 || dec.vehNetId != 0x5EED0001u || dec.bucketId != 2) {
        outDetail = "NodeMovement tolerant decode fail";
        return false;
    }

    MovementNode rich = mv;
    rich.displayName = "Jorge";
    rich.wantedLevel = 3;
    rich.hasRot3 = true; rich.rotPitch = 4.5f; rich.rotRoll = -2.25f; rich.rotYaw = 71.5f;
    rich.hasAimTarget = true; rich.aimX = 42.5f; rich.aimY = -18.5f; rich.aimZ = 5.5f;
    auto richEnc = wire::EncodeMovement(rich);
    richEnc.push_back(0xFF); richEnc.push_back(0xEE);
    MovementNode richDec{};
    if (!wire::TryDecodeMovement(richEnc.data(), richEnc.size(), richDec) ||
        richDec.displayName != "Jorge" || richDec.wantedLevel != 3 ||
        !richDec.hasRot3 || std::fabs(richDec.rotPitch - 4.5f) > 0.02f ||
        !richDec.hasAimTarget || std::fabs(richDec.aimX - 42.5f) > 0.01f) {
        outDetail = "NodeMovement rich tail decode fail";
        return false;
    }

    outDetail = "SNET2 wire golden self-check OK";
    return true;
}

}  // namespace scarlett::net
