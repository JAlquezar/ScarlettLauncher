// SPDX-License-Identifier: Apache-2.0
// Clean-room SNET2 binary wire protocol, reliable ordered lane, QPC clock sync,
// adaptive render timeline, and 4-step authenticated encrypted client state machine.
#pragma once

#include "EntityWire.h"
#include "LiveWire.h"
#include "ScriptWire.h"
#include "ServerClock.h"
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
constexpr uint16_t kMinProtocol = 3;
constexpr uint16_t kCurrentProtocol = 3;
constexpr size_t kEncryptedHeaderSize = 18;

enum class PacketKind : uint8_t {
    ClientHello = 0x01,
    ServerChallenge = 0x02,
    ClientAuth = 0x03,
    ServerHello = 0x04,
    EncryptedData = 0x10,
    EncryptedDataAes = 0x11,  // same header and content, closed with AES-256-GCM
};

enum class Tag : uint8_t {
    Ping = 0x01,
    Pong = 0x02,
    ReliableFrame = 0x03,
    ReliableAck = 0x04,
    Goodbye = 0x05,  // the player leaves now: the server does not have to wait until it misses them
    NodeMovement = 0x10,
    NodeVehicleDamage = 0x11,
    NodeAppearance = 0x12,
    BucketAssign = 0x13,
    VehicleOwnership = 0x14,
    VoiceOpusFrame = 0x15,
    LegacyTextTunnel = 0x20,
    NodeMotion = 0x2D,  // a movement in a third of the bytes; only from the server
    PlayerCard = 0x2E,
    LinkReport = 0x2F,  // how the line of this player is; only from here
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
    // Bit 8 belonged to the builds of 2026-12-16 and has other rules.
    // Bit 9 is only announced by v2.29.0 and v2.29.1. Now the client answers the offer of the server.
    kCapAesGcm = 1u << 10,  // on its own: a Windows without it does not announce it
    // Bit 11 is kept for the short movement.
    kCapShortMotion = 1u << 11,  // the short movements, and the cards that go before them
    kCapPosture = 1u << 12,  // the real posture of the bodies
    kCapVoiceManners = 1u << 13,  // how far a voice goes, and the ones of a call
    kCapNpcPosture = 1u << 14,  // the real posture of the characters of the street
    kCapsAllImplemented = kCapEncryptedAead | kCapReliableLanes | kCapQuantizedSync |
                          kCapRoutingBuckets | kCapAreaHostAmbient | kCapVehicleDamageV2 |
                          kCapClockSync | kCapVoiceOpus48k | kCapShortMotion | kCapPosture | kCapVoiceManners | kCapNpcPosture,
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
    uint32_t stampMs = 0;  // clock of whoever sends it; zero when it does not say it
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
    bool hasTail = !n.displayName.empty() || n.wantedLevel != 0 || n.hasRot3 || n.hasAimTarget || n.stampMs != 0;
    if (hasTail) {
        std::string nm = n.displayName.size() > 32 ? n.displayName.substr(0, 32) : n.displayName;
        b.push_back(0xA1);
        b.push_back(uint8_t(nm.size()));
        b.insert(b.end(), nm.begin(), nm.end());
        b.push_back(uint8_t((std::min)(uint8_t(6), n.wantedLevel)));
        uint8_t ext = (n.hasRot3 ? 1u : 0u) | (n.hasAimTarget ? 2u : 0u) | (n.stampMs != 0 ? 4u : 0u);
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
        if (n.stampMs != 0) AppendU32LE(b, n.stampMs);
    }
    return b;
}

inline bool TryDecodeMovement(const uint8_t* b, size_t len, MovementNode& out) {
    if (len < 1) return false;
    size_t p = 0;
    size_t pidLen = b[p++];
    if (len < 1 + pidLen + 75) return false;  // what is read without asking again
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
            out.wantedLevel = (std::min)(uint8_t(6), b[p++]);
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
                out.aimZ = ReadI32LE(b + p) / 1000.0f; p += 4;
                out.hasAimTarget = true;
            }
            if ((ext & 4u) != 0 && p + 4 <= len) out.stampMs = crypto::Load32LE(b + p);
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

constexpr size_t kMaxWorn = 64;  // as many pieces as a character of the game can wear

/// @param worn what the character wears, piece by piece: the piece in the low half and its variant in the high one
inline std::vector<uint8_t> EncodeAppearance(const std::string& pid, uint64_t pedModel, const std::vector<uint32_t>& items, const std::vector<uint64_t>& worn = {}) {
    std::string p = pid.size() > 64 ? pid.substr(0, 64) : pid;
    uint8_t cnt = static_cast<uint8_t>((std::min)(size_t(32), items.size()));
    std::vector<uint8_t> b;
    b.reserve(1 + p.size() + 9 + cnt * 4);
    b.push_back(uint8_t(p.size()));
    b.insert(b.end(), p.begin(), p.end());
    AppendU64LE(b, pedModel);
    b.push_back(cnt);
    for (uint8_t i = 0; i < cnt; ++i) AppendU32LE(b, items[i]);
    // Older versions stop reading before this.
    const size_t many = (std::min)(kMaxWorn, worn.size());
    if (many > 0) b.push_back(static_cast<uint8_t>(many));
    for (size_t i = 0; i < many; ++i) AppendU64LE(b, worn[i]);
    return b;
}

inline bool TryDecodeAppearance(const uint8_t* b, size_t len, std::string& outPid, uint64_t& outPedModel, std::vector<uint32_t>& outItems, std::vector<uint64_t>& outWorn) {
    outItems.clear();
    outWorn.clear();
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
    if (pos == len) return true;
    const size_t many = b[pos++];
    if (many > kMaxWorn || len < pos + many * 8) return false;
    for (size_t i = 0; i < many; ++i, pos += 8) outWorn.push_back(ReadU64LE(b + pos));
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

// Identifies the session without revealing its token.
inline std::array<uint8_t, 32> SessionReference(const std::string& token) {
    static const char kLabel[] = "scarlett-snet2-session-v3";
    std::vector<uint8_t> b(kLabel, kLabel + sizeof(kLabel));  // includes the terminating zero
    b.insert(b.end(), token.begin(), token.end());
    return crypto::Sha256(b.data(), b.size());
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
    const auto reference = SessionReference(tok);
    b.push_back(uint8_t(cp.size())); b.insert(b.end(), cp.begin(), cp.end());
    b.insert(b.end(), reference.begin(), reference.end());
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
}  // namespace scarlett::net

#include "Snet2Motion.h"

namespace scarlett::net {

// ---------- Reliable ordered lane + QPC adaptive timeline + Client Session ----------
class ReliableLane {
public:
    static constexpr uint32_t kMaxReorderAhead = 256;
    // Messages covered by one acknowledgement. The sender never goes further than this beyond its
    // oldest unconfirmed message: past that point no acknowledgement could name it.
    static constexpr uint32_t kAckWindow = 32;
    static constexpr size_t kMaxInflight = 64;  // of an unbounded lane
    // With this many on their way, or fewer, there is no jam to make room for: the first retries keep the same pace.
    static constexpr size_t kFewInflight = 8;
    static constexpr int kSteadyRetries = 4;
    static constexpr int kLaterToRetry = 3;  // later messages confirmed that make a missing one lost, and not only out of order

    // In a line that loses, waiting for the answer before trying again costs a whole trip for each loss, and that is a shot that
    // lands a second late. So a small message goes up to three times in a row, without waiting. Whoever receives it keeps the first.
    static constexpr int kSpareCopies = 2;
    static constexpr size_t kSpareBytes = 256, kSpareInflight = 16;  // bigger, or with more on their way, once: what is missing may be room
    static constexpr ULONGLONG kLossyForMs = 20000;
    static constexpr int kLossyPermille = 10;

    explicit ReliableLane(uint8_t laneId = 0, bool bounded = false) : bounded_(bounded), laneId_(laneId) {}

    /// Stay within kAckWindow. The entity registry needs it; without it the lane works as it always did.
    void SetBounded(bool on) {
        std::lock_guard<std::mutex> lk(mu_);
        bounded_ = on;
    }

    void Enqueue(uint8_t tag, std::vector<uint8_t> payload) {
        std::lock_guard<std::mutex> lk(mu_);
        pending_.push_back(OutItem{nextSeq_++, tag, std::move(payload)});
    }

    /// What this line loses, of each thousand packets.
    void NoteLoss(int permille, ULONGLONG nowMs) {
        if (permille < kLossyPermille) return;
        std::lock_guard<std::mutex> lk(mu_);
        lossyUntilMs_ = nowMs + kLossyForMs;
    }

    std::vector<Tlv> PollOutgoing(ULONGLONG nowMs, int maxFrames = 12) {
        std::vector<Tlv> out;
        std::lock_guard<std::mutex> lk(mu_);
        uint64_t rto = ComputeRtoUnlocked();
        const bool spares = nowMs < lossyUntilMs_ && inflight_.size() <= kSpareInflight;
        const ULONGLONG apart = static_cast<ULONGLONG>((std::max)(30.0, (std::min)(80.0, srtt_ / 4)));
        for (auto& kv : inflight_) {
            if (int(out.size()) >= maxFrames) break;
            if (nowMs >= kv.second.nextRetryMs) {
                kv.second.retries++;
                kv.second.lastSentMs = kv.second.retriedMs = nowMs;
                kv.second.nextRetryMs = nowMs + WaitAfterUnlocked(kv.second.retries, rto);
                kv.second.spares = 0;
                kv.second.nextSpareMs = nowMs + apart;
                out.push_back(Wrap(kv.second));
            } else if (spares && kv.second.spares < kSpareCopies && nowMs >= kv.second.nextSpareMs && kv.second.payload.size() <= kSpareBytes) {
                kv.second.spares++;
                kv.second.lastSentMs = nowMs;
                kv.second.nextSpareMs = nowMs + apart;
                out.push_back(Wrap(kv.second));
            }
        }
        while (!pending_.empty() && int(out.size()) < maxFrames &&
               (bounded_ ? inflight_.empty() || pending_.front().seq - inflight_.begin()->first < kAckWindow
                         : inflight_.size() < kMaxInflight)) {
            OutItem item = std::move(pending_.front());
            pending_.pop_front();
            item.sentAtMs = item.lastSentMs = nowMs;
            item.nextRetryMs = nowMs + rto;
            item.nextSpareMs = nowMs + apart;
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
                    // Sooner than that, the answer is to the first one: it was only late.
                    else if (it->second.retries != 0 && double(nowMs - it->second.retriedMs) >= srtt_ * 0.75) lossyUntilMs_ = nowMs + kLossyForMs;
                    it = inflight_.erase(it);
                    continue;
                }
            }
            ++it;
        }
        // The other side already has later ones: what is missing goes again with the next packet, once per trip.
        for (auto& kv : inflight_) {
            if (kv.first >= ackSeq) break;
            const uint32_t behind = ackSeq - kv.first;
            uint32_t later = behind < 32 ? ackBits & ((1u << behind) - 1) : ackBits;
            int count = 0;
            for (; later != 0; later &= later - 1) ++count;
            if (count >= kLaterToRetry && double(nowMs) - double(kv.second.lastSentMs) >= srtt_) kv.second.nextRetryMs = (std::min)(kv.second.nextRetryMs, nowMs);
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
                if (seq >= expectedRecv_ && seq - expectedRecv_ > kMaxReorderAhead) {
                    // Too far ahead: not stored nor acknowledged, the sender will retry it.
                    return FinishAckUnlocked(outAck, std::move(delivered));
                }
                if (seq >= expectedRecv_ && reorder_.count(seq) == 0) {
                    reorder_[seq] = Tlv{tag, std::vector<uint8_t>(b + 8, b + 8 + ilen)};
                }
                RecordRecvUnlocked(seq);
                if (bounded_ && highestRecv_ - seq >= kAckWindow) {
                    // An old duplicate: the normal acknowledgement no longer reaches it, so it gets its own.
                    FinishAckUnlocked(outAck, {});
                    crypto::Store32LE(outAck.payload.data() + 1, seq);
                    crypto::Store32LE(outAck.payload.data() + 5, 1u);
                    return delivered;
                }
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
        return FinishAckUnlocked(outAck, std::move(delivered));
    }

    size_t BufferedFrames() {
        std::lock_guard<std::mutex> lk(mu_);
        return reorder_.size();
    }

    void Reset() {
        std::lock_guard<std::mutex> lk(mu_);
        pending_.clear(); inflight_.clear(); reorder_.clear();
        nextSeq_ = expectedRecv_ = 1; highestRecv_ = recvBits_ = 0;
        srtt_ = 120.0; rttvar_ = 60.0; hasRtt_ = false;
        lossyUntilMs_ = 0;
    }

private:
    bool bounded_ = false;
    struct OutItem {
        uint32_t seq;
        uint8_t tag;
        std::vector<uint8_t> payload;
        ULONGLONG sentAtMs = 0, lastSentMs = 0, nextRetryMs = 0, retriedMs = 0, nextSpareMs = 0;
        int retries = 0, spares = 0;
    };

    std::vector<Tlv> FinishAckUnlocked(Tlv& outAck, std::vector<Tlv> delivered) const {
        outAck.tag = uint8_t(Tag::ReliableAck);
        outAck.payload.resize(9);
        outAck.payload[0] = laneId_;
        crypto::Store32LE(outAck.payload.data() + 1, highestRecv_);
        crypto::Store32LE(outAck.payload.data() + 5, recvBits_);
        return delivered;
    }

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

    uint64_t WaitAfterUnlocked(int retries, uint64_t rto) const {
        const int steady = inflight_.size() <= kFewInflight ? kSteadyRetries : 1;
        return (std::min)(uint64_t(1500), rto * static_cast<uint64_t>((std::min)(4, (std::max)(1, retries - steady + 1))));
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

    std::mutex mu_;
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
    ULONGLONG lossyUntilMs_ = 0;
};

enum class SessionState { Idle, SentHello, SentAuth, Connected };

struct Snet2InboundResults {
    std::vector<MovementNode> movements;
    std::vector<VehicleDamageNode> vehDamages;
    std::vector<BucketAssign> bucketAssigns;
    struct AppItem { std::string pid; uint64_t pedModel; std::vector<uint32_t> items; std::vector<uint64_t> worn; };
    std::vector<AppItem> appearances;
    std::vector<VoiceFrame> voiceFrames;
    std::vector<std::string> textDatagrams;
    std::vector<Tlv> entityMessages;  // in order of arrival
    std::vector<Tlv> scriptMessages;  // likewise
    std::vector<Tlv> liveMessages;    // likewise
    std::string warningLog;
    bool handshakeCompletedNow = false;
    bool tofuMismatch = false;
};

/// Closes the data packets of one side and opens the ones of the other. Same rules as Snet2PacketCipher in the server.
class PacketCipher {
public:
    void SetKeys(const crypto::Snet2SessionKeys& keys, uint32_t caps, bool isServer = false) {
        Clear();
        sealKey_ = isServer ? keys.s2cKey : keys.c2sKey;
        openKey_ = isServer ? keys.c2sKey : keys.s2cKey;
        sealIv_ = isServer ? keys.s2cIv : keys.c2sIv;
        openIv_ = isServer ? keys.c2sIv : keys.s2cIv;
        if ((caps & kCapAesGcm) == 0) return;
        if (!sealAes_.SetKey((isServer ? keys.s2cAesKey : keys.c2sAesKey).data()) ||
            !openAes_.SetKey((isServer ? keys.c2sAesKey : keys.s2cAesKey).data())) {
            sealAes_.Clear();
            openAes_.Clear();
        }
    }

    void Clear() {
        crypto::SecureZero(sealKey_.data(), sealKey_.size());
        crypto::SecureZero(openKey_.data(), openKey_.size());
        sealAes_.Clear();
        openAes_.Clear();
    }

    /// Without an agreement on AES-GCM it is always ChaCha20.
    std::vector<uint8_t> Seal(uint32_t sessionId, uint64_t seq, const std::vector<Tlv>& tlvs, bool aes) const {
        aes = aes && sealAes_.HasKey();
        std::vector<uint8_t> plain;
        for (const Tlv& t : tlvs) {
            plain.push_back(t.tag);
            wire::AppendU16LE(plain, static_cast<uint16_t>(t.payload.size()));
            plain.insert(plain.end(), t.payload.begin(), t.payload.end());
        }
        std::vector<uint8_t> packet{
            kS2Magic0, kS2Magic1, uint8_t(aes ? PacketKind::EncryptedDataAes : PacketKind::EncryptedData), uint8_t(kCurrentProtocol)};
        wire::AppendU32LE(packet, sessionId);
        wire::AppendU64LE(packet, seq);
        wire::AppendU16LE(packet, kCurrentProtocol);
        uint8_t nonce[12]{};
        BuildNonce(sealIv_, seq, nonce);
        const std::vector<uint8_t> body = aes
            ? sealAes_.Seal(nonce, packet.data(), packet.size(), plain.data(), plain.size())
            : crypto::AeadSeal(sealKey_.data(), nonce, packet.data(), packet.size(), plain.data(), plain.size());
        packet.insert(packet.end(), body.begin(), body.end());
        return packet;
    }

    /// False when it was altered or when its cipher was not agreed.
    bool Open(const uint8_t* raw, size_t len, std::vector<uint8_t>& plain) const {
        plain.clear();
        if (len < kEncryptedHeaderSize + 16) return false;
        uint8_t nonce[12]{};
        BuildNonce(openIv_, wire::ReadU64LE(raw + 8), nonce);
        const uint8_t* body = raw + kEncryptedHeaderSize;
        const size_t bodyLen = len - kEncryptedHeaderSize;
        switch (static_cast<PacketKind>(raw[2])) {
            case PacketKind::EncryptedData:
                return crypto::AeadOpen(openKey_.data(), nonce, raw, kEncryptedHeaderSize, body, bodyLen, plain);
            case PacketKind::EncryptedDataAes:
                return openAes_.Open(nonce, raw, kEncryptedHeaderSize, body, bodyLen, plain);
            default:
                return false;
        }
    }

private:
    static void BuildNonce(const std::array<uint8_t, 4>& iv, uint64_t seq, uint8_t* nonce12) {
        std::memcpy(nonce12, iv.data(), 4);
        crypto::Store64LE(nonce12 + 4, seq);
    }

    std::array<uint8_t, 32> sealKey_{}, openKey_{};
    std::array<uint8_t, 4> sealIv_{}, openIv_{};
    crypto::AesGcm256 sealAes_, openAes_;
};

class Snet2ClientSession {
public:
    static constexpr ULONGLONG kHandshakeTimeoutMs = 2500;
    static constexpr ULONGLONG kSilenceTimeoutMs = 12000;  // the server answers a ping every 2 s
    static constexpr const char* kClientTag = "v2.54.0";

    /// What this client announces. The development tools change it to act as an older one.
    static uint32_t SupportedCaps() { return kCapsAllImplemented | (crypto::AesGcm256::Available() ? kCapAesGcm : 0u); }
    void SetRequestedCaps(uint32_t caps) {
        std::lock_guard<std::mutex> lk(mu_);
        requestedCaps_ = caps;
    }

    /// Whether the newest packet of the server came with AES-GCM. This side answers with the same cipher.
    bool UsesAes() const {
        std::lock_guard<std::mutex> lk(mu_);
        return answerWithAes_;
    }

    void Configure(const std::wstring& modDir, const std::string& endpoint, const std::string& pid, const std::string& token, const std::string& serverKeyHex = {}) {
        std::lock_guard<std::mutex> lk(mu_);
        if (endpoint_ != endpoint || playerId_ != pid || token_ != token || serverKeyHex_ != serverKeyHex) {
            ResetLocked();
            modDir_ = modDir;
            endpoint_ = endpoint;
            playerId_ = pid;
            token_ = token;
            serverKeyHex_ = serverKeyHex;
            hasKey_ = crypto::LoadSessionKey(modDir_, edSeed_, edPub_);
            failedAttempts_ = 0;
            nextAttemptMs_ = 0;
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

    /// What both sides speak in this session.
    bool Agreed(uint32_t cap) const {
        std::lock_guard<std::mutex> lk(mu_);
        return state_ == SessionState::Connected && (negotiatedCaps_ & cap) != 0;
    }

    bool HasSessionKey() const {
        std::lock_guard<std::mutex> lk(mu_);
        return hasKey_;
    }

    // Handshakes without an answer since the last connection.
    int FailedAttempts() const {
        std::lock_guard<std::mutex> lk(mu_);
        return failedAttempts_;
    }

    double GetAdaptiveRenderDelayMs() const {
        std::lock_guard<std::mutex> lk(mu_);
        return adaptiveDelayMs_;
    }

    /// Ping and jitter, in milliseconds.
    std::pair<double, double> GetPing() const {
        std::lock_guard<std::mutex> lk(mu_);
        return {qpcRttMs_, qpcJitterMs_};
    }

    std::vector<std::vector<uint8_t>> StepHandshakeAndMaintenance(ULONGLONG nowMs) {
        std::vector<std::vector<uint8_t>> out;
        std::lock_guard<std::mutex> lk(mu_);
        if (playerId_.empty() || token_.empty() || !hasKey_) return out;

        if (state_ == SessionState::Idle) {
            if (nowMs < nextAttemptMs_) return out;
            StartHandshakeLocked(nowMs);
            out.push_back(wire::BuildClientHello(kMinProtocol, kCurrentProtocol, clientNonce_.data(), kClientTag));
            return out;
        }
        if (state_ == SessionState::SentHello || state_ == SessionState::SentAuth) {
            if (nowMs - handshakeStartMs_ > kHandshakeTimeoutMs) {
                const ULONGLONG wait = (std::min)(15000ULL, 500ULL << (std::min)(failedAttempts_, 5));
                failedAttempts_++;
                ResetLocked();
                nextAttemptMs_ = nowMs + wait;
            } else if (nowMs - lastHandshakeTxMs_ >= 450ULL) {
                lastHandshakeTxMs_ = nowMs;
                // A repeated ClientAuth is answered with the same ServerHello.
                out.push_back(state_ == SessionState::SentAuth
                    ? lastAuth_
                    : wire::BuildClientHello(kMinProtocol, kCurrentProtocol, clientNonce_.data(), kClientTag));
            }
            return out;
        }
        if (state_ == SessionState::Connected && nowMs - lastReceivedMs_ > kSilenceTimeoutMs) {
            ResetLocked();
            return out;
        }
        if (state_ == SessionState::Connected) {
            std::vector<Tlv> frame = lane0_.PollOutgoing(nowMs, 10);
            const std::vector<Tlv> scripts = lane1_.PollOutgoing(nowMs, 16);
            if (nowMs >= lastPingMs_ && (nowMs - lastPingMs_) >= 1000ULL) {
                if ((negotiatedCaps_ & kCapShortMotion) != 0 && lastRttMs_ > 0) frame.push_back(ReportLineLocked(nowMs));
                lastPingMs_ = nowMs;
                LARGE_INTEGER qpc{};
                QueryPerformanceCounter(&qpc);
                Tlv ping{uint8_t(Tag::Ping), {}};
                ping.payload.resize(8);
                crypto::Store64LE(ping.payload.data(), static_cast<uint64_t>(qpc.QuadPart));
                frame.push_back(std::move(ping));
            }
            if (entityTraffic_) SealGroupedLocked(frame, out);
            else if (!frame.empty()) out.push_back(SealPacketLocked(frame));
            SealGroupedLocked(scripts, out);  // empty while the server does not run client scripts
        }
        return out;
    }

    /// The server turned the entity registry on or off. Off, the session works as before the registry existed.
    void SetEntityTraffic(bool on) {
        std::lock_guard<std::mutex> lk(mu_);
        if (entityTraffic_ == on) return;
        entityTraffic_ = on;
        lane0_.SetBounded(on);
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

    std::vector<uint8_t> SealLegacyTextTunnel(const std::string& text) {
        std::lock_guard<std::mutex> lk(mu_);
        if (state_ != SessionState::Connected) return {};
        return SealPacketLocked({Tlv{uint8_t(Tag::LegacyTextTunnel), std::vector<uint8_t>(text.begin(), text.end())}});
    }

    void SendReliable(uint8_t tag, std::vector<uint8_t> payload) {
        std::lock_guard<std::mutex> lk(mu_);
        if (state_ != SessionState::Connected) return;
        lane0_.Enqueue(tag, std::move(payload));
    }

    /// A message of the scripts, in as many parts as it needs. One thread at a time, so that two messages do not mix.
    void SendScript(const std::vector<uint8_t>& message) {
        std::lock_guard<std::mutex> lk(mu_);
        if (state_ != SessionState::Connected) return;
        for (std::vector<uint8_t>& part : script::Split(message)) lane1_.Enqueue(script::kTagPart, std::move(part));
    }

    std::vector<std::vector<uint8_t>> SealMessages(const std::vector<Tlv>& tlvs) {
        std::vector<std::vector<uint8_t>> out;
        std::lock_guard<std::mutex> lk(mu_);
        if (state_ == SessionState::Connected) SealGroupedLocked(tlvs, out);
        return out;
    }

    void SendReliableBucket(int32_t bucketId) {
        std::lock_guard<std::mutex> lk(mu_);
        if (state_ != SessionState::Connected) return;
        lane0_.Enqueue(uint8_t(Tag::BucketAssign), wire::EncodeBucketAssign(BucketAssign{bucketId, "", -1, -1}));
    }

    void SendReliableAppearance(const std::string& pid, uint64_t pedModel, const std::vector<uint32_t>& items, const std::vector<uint64_t>& worn = {}) {
        std::lock_guard<std::mutex> lk(mu_);
        if (state_ != SessionState::Connected) return;
        lane0_.Enqueue(uint8_t(Tag::NodeAppearance), wire::EncodeAppearance(pid, pedModel, items, worn));
    }

    bool OnReceiveDatagram(const uint8_t* raw, size_t len, ULONGLONG nowMs, Snet2InboundResults& res, std::vector<std::vector<uint8_t>>& outReplies) {
        if (len < 4 || raw[0] != kS2Magic0 || raw[1] != kS2Magic1) return false;
        PacketKind kind = static_cast<PacketKind>(raw[2]);
        std::lock_guard<std::mutex> lk(mu_);

        if (kind == PacketKind::ServerChallenge && len >= 54 && state_ == SessionState::SentHello) {
            if (!crypto::SecureEquals(raw + 6, clientNonce_.data(), 16)) return true;
            uint16_t chosen = wire::ReadU16LE(raw + 4);
            if (chosen < kMinProtocol || chosen > kCurrentProtocol) return true;
            std::vector<uint8_t> auth = wire::BuildClientAuth(
                chosen, clientNonce_.data(), raw + 22, xPub_.data(), edPub_.data(),
                requestedCaps_, edSeed_.data(), playerId_, token_);
            lastAuthHash_ = crypto::Sha256(auth.data(), auth.size());
            lastAuth_ = auth;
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
            crypto::TofuStatus tofu = crypto::CheckServerKey(modDir_, endpoint_, srvEdPub, serverKeyHex_);
            if (tofu == crypto::TofuStatus::Mismatch) {
                res.tofuMismatch = true;
                res.warningLog = "SECURITY WARNING: Server Ed25519 identity key changed (TOFU mismatch)!";
                return true;
            }
            auto shared = crypto::X25519ScalarMult(xPriv_.data(), raw + 30);
            uint8_t anyBit = 0;
            for (uint8_t v : shared) anyBit |= v;
            if (anyBit == 0) return true;
            sessionId_ = crypto::Load32LE(raw + 6);
            negotiatedCaps_ = crypto::Load32LE(raw + 10);
            auto fullHash = crypto::Sha256(raw, 126);
            crypto::Snet2SessionKeys keys = crypto::DeriveSessionKeys(shared.data(), fullHash.data());
            cipher_.SetKeys(keys, negotiatedCaps_);
            crypto::SecureZero(&keys, sizeof(keys));
            crypto::SecureZero(shared.data(), shared.size());
            answerWithAes_ = false;
            newestReceived_ = 0;
            scarlett::trace::ServerClock::Global().Forget();  // another server may have another time
            replay_.Reset();
            lane0_.Reset();
            lane1_.Reset();
            nextSendSeq_ = 0;
            state_ = SessionState::Connected;
            lastReceivedMs_ = nowMs;
            failedAttempts_ = 0;
            res.handshakeCompletedNow = true;
            if (tofu == crypto::TofuStatus::PinnedNew) {
                res.warningLog = "SNET2 pinned new server Ed25519 identity key (TOFU)";
            }
            return true;
        }

        if ((kind == PacketKind::EncryptedData || kind == PacketKind::EncryptedDataAes) &&
            state_ == SessionState::Connected && len >= kEncryptedHeaderSize + 16) {
            uint64_t seq = wire::ReadU64LE(raw + 8);
            if (!replay_.CanAccept(seq)) return true;
            std::vector<uint8_t> plain;
            if (!cipher_.Open(raw, len, plain)) return true;
            replay_.RecordAccepted(seq);
            ++arrived_;
            arrivedBytes_ += len;
            if (seq > newestReceived_) {
                newestReceived_ = seq;
                answerWithAes_ = kind == PacketKind::EncryptedDataAes;
            }
            lastReceivedMs_ = nowMs;

            std::vector<Tlv> acksToSend;
            for (const Tlv& tlv : wire::ParseTlvs(plain.data(), plain.size())) {
                switch (static_cast<Tag>(tlv.tag)) {
                    case Tag::Pong:
                        if (tlv.payload.size() >= 8)
                            UpdateQpcRttLocked(wire::ReadU64LE(tlv.payload.data()), tlv.payload.size() >= 16 ? wire::ReadU64LE(tlv.payload.data() + 8) : 0ULL);
                        break;
                    case Tag::ReliableAck:
                        LaneOf(tlv).OnIncomingAck(tlv.payload.data(), tlv.payload.size(), nowMs);
                        break;
                    case Tag::ReliableFrame: {
                        Tlv ack{};
                        auto items = LaneOf(tlv).OnIncomingFrame(tlv.payload.data(), tlv.payload.size(), ack);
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
    /// Lane 1 is only for the scripts: a long event does not delay the rest, nor the other way round.
    ReliableLane& LaneOf(const Tlv& t) { return !t.payload.empty() && t.payload[0] == 1 ? lane1_ : lane0_; }

    void StartHandshakeLocked(ULONGLONG nowMs) {
        crypto::RandomBytes(clientNonce_.data(), 16);
        crypto::RandomBytes(xPriv_.data(), 32);
        xPub_ = crypto::X25519PublicKey(xPriv_.data());
        handshakeStartMs_ = nowMs;
        lastHandshakeTxMs_ = nowMs;
        state_ = SessionState::SentHello;
    }

    /// How the line goes: what was lost, how long it takes and how much arrived. The server sends as much as it carries.
    Tlv ReportLineLocked(ULONGLONG nowMs) {
        const uint64_t sent = newestReceived_ - newestTold_;
        const uint64_t lost = sent > arrived_ ? sent - arrived_ : 0;
        const double seconds = lastReportMs_ != 0 && nowMs > lastReportMs_ ? (nowMs - lastReportMs_) / 1000.0 : 1.0;
        const auto ms = [](double v) { return static_cast<uint16_t>((std::min)(60000.0, v)); };
        Tlv t{uint8_t(Tag::LinkReport), {}};
        const uint16_t permille = static_cast<uint16_t>(sent != 0 ? lost * 1000 / sent : 0);
        wire::AppendU16LE(t.payload, permille);
        // What is lost on the way here tells about the way there: it is the same line.
        lane0_.NoteLoss(permille, nowMs);
        lane1_.NoteLoss(permille, nowMs);
        wire::AppendU16LE(t.payload, ms(lastRttMs_));
        wire::AppendU16LE(t.payload, ms(leastRttMs_));
        wire::AppendU32LE(t.payload, static_cast<uint32_t>(arrivedBytes_ / seconds));
        newestTold_ = newestReceived_;
        arrived_ = arrivedBytes_ = 0;
        lastReportMs_ = nowMs;
        // A route may change: what was the best one day is forgotten little by little.
        leastRttMs_ += 0.05;
        return t;
    }

    void ResetLocked() {
        state_ = SessionState::Idle;
        sessionId_ = 0; negotiatedCaps_ = 0; nextSendSeq_ = 0;
        handshakeStartMs_ = lastHandshakeTxMs_ = lastPingMs_ = lastReceivedMs_ = 0;
        nextAttemptMs_ = 0;
        lastAuth_.clear();
        replay_.Reset(); lane0_.Reset(); lane1_.Reset();
        cipher_.Clear();
        answerWithAes_ = false;
        newestReceived_ = 0;
        cards_.Clear();
        newestTold_ = arrived_ = arrivedBytes_ = 0;
        lastRttMs_ = leastRttMs_ = 0;
        lastReportMs_ = 0;
    }

    /// Several messages in as few datagrams as possible, without going over the size of one.
    void SealGroupedLocked(const std::vector<Tlv>& tlvs, std::vector<std::vector<uint8_t>>& out) {
        constexpr size_t kMaxPlain = 1200;
        std::vector<Tlv> group;
        size_t size = 0;
        for (const Tlv& t : tlvs) {
            const size_t add = 3 + t.payload.size();
            if (!group.empty() && size + add > kMaxPlain) {
                out.push_back(SealPacketLocked(group));
                group.clear();
                size = 0;
            }
            size += add;
            group.push_back(t);
        }
        if (!group.empty()) out.push_back(SealPacketLocked(group));
    }

    std::vector<uint8_t> SealPacketLocked(const std::vector<Tlv>& tlvs) {
        return cipher_.Seal(sessionId_, ++nextSendSeq_, tlvs, answerWithAes_);
    }

    /// The answer to a ping: how long it took and, from newer servers, what time it was there.
    void UpdateQpcRttLocked(uint64_t sentQpc, uint64_t serverMs) {
        LARGE_INTEGER now{}, freq{};
        QueryPerformanceCounter(&now);
        QueryPerformanceFrequency(&freq);
        if (freq.QuadPart <= 0 || static_cast<uint64_t>(now.QuadPart) < sentQpc) return;
        double rttMs = double(uint64_t(now.QuadPart) - sentQpc) * 1000.0 / double(freq.QuadPart);
        rttMs = (std::max)(1.0, (std::min)(1000.0, rttMs));
        lastRttMs_ = rttMs;
        leastRttMs_ = leastRttMs_ > 0 ? (std::min)(leastRttMs_, rttMs) : rttMs;
        scarlett::trace::ServerClock::Global().Heard(serverMs, rttMs);
        if (!hasQpcRtt_) {
            hasQpcRtt_ = true; qpcRttMs_ = rttMs; qpcJitterMs_ = 5.0;
        } else {
            qpcJitterMs_ = 0.75 * qpcJitterMs_ + 0.25 * std::fabs(rttMs - qpcRttMs_);
            qpcRttMs_ = 0.875 * qpcRttMs_ + 0.125 * rttMs;
        }
        adaptiveDelayMs_ = (std::max)(45.0, (std::min)(180.0, qpcRttMs_ * 0.5 + 2.0 * qpcJitterMs_));
    }

    void DispatchInnerTlv(const Tlv& t, Snet2InboundResults& res) {
        switch (static_cast<Tag>(t.tag)) {
            case Tag::NodeMovement: {
                MovementNode mv{};
                if (!wire::TryDecodeMovement(t.payload.data(), t.payload.size(), mv)) break;
                cards_.Saw(mv);
                res.movements.push_back(std::move(mv));
                break;
            }
            case Tag::NodeMotion: {
                MovementNode mv{};
                if (cards_.Read(t.payload.data(), t.payload.size(), mv)) res.movements.push_back(std::move(mv));
                break;
            }
            case Tag::PlayerCard:
                cards_.Learn(t.payload.data(), t.payload.size());
                res.liveMessages.push_back(t);  // the postures use the same numbers
                break;
            case Tag::NodeVehicleDamage: {
                VehicleDamageNode vd{};
                if (wire::TryDecodeVehicleDamage(t.payload.data(), t.payload.size(), vd))
                    res.vehDamages.push_back(vd);
                break;
            }
            case Tag::NodeAppearance: {
                Snet2InboundResults::AppItem ap{};
                if (wire::TryDecodeAppearance(t.payload.data(), t.payload.size(), ap.pid, ap.pedModel, ap.items, ap.worn))
                    res.appearances.push_back(std::move(ap));
                break;
            }
            case Tag::BucketAssign: {
                BucketAssign ba{};
                if (wire::TryDecodeBucketAssign(t.payload.data(), t.payload.size(), ba))
                    res.bucketAssigns.push_back(std::move(ba));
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
                if (ent::IsEntityTag(t.tag)) res.entityMessages.push_back(t);
                else if (script::IsScriptTag(t.tag)) res.scriptMessages.push_back(t);
                else if (live::IsLiveTag(t.tag)) res.liveMessages.push_back(t);
                break;
        }
    }

    mutable std::mutex mu_;
    std::wstring modDir_;
    std::string endpoint_;
    std::string playerId_;
    std::string token_;
    std::string serverKeyHex_;  // empty when the launcher or the server are from before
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
    PacketCipher cipher_;
    uint32_t requestedCaps_ = SupportedCaps();
    CardBook cards_;
    // Of the line, since the last time that the server was told.
    uint64_t newestTold_ = 0, arrived_ = 0, arrivedBytes_ = 0;
    double lastRttMs_ = 0, leastRttMs_ = 0;
    ULONGLONG lastReportMs_ = 0;
    uint64_t newestReceived_ = 0;
    bool answerWithAes_ = false;
    crypto::AntiReplayWindow256 replay_;
    ReliableLane lane0_{0}, lane1_{1, true};
    bool entityTraffic_ = false;
    ULONGLONG handshakeStartMs_ = 0;
    ULONGLONG lastHandshakeTxMs_ = 0;
    ULONGLONG lastPingMs_ = 0;
    ULONGLONG lastReceivedMs_ = 0;
    ULONGLONG nextAttemptMs_ = 0;
    std::vector<uint8_t> lastAuth_;
    int failedAttempts_ = 0;
    bool hasKey_ = false;
    bool hasQpcRtt_ = false;
    double qpcRttMs_ = 40.0;
    double qpcJitterMs_ = 8.0;
    double adaptiveDelayMs_ = 75.0;
};

inline bool SelfCheckSnet2Wire(std::string& outDetail) {
    uint8_t nonce[16]{};
    for (int i = 0; i < 16; ++i) nonce[i] = uint8_t(i);
    auto hello = wire::BuildClientHello(kMinProtocol, kCurrentProtocol, nonce, "v2");
    if (crypto::ToHex(hello.data(), hello.size()) != "5332010303000300000102030405060708090a0b0c0d0e0f027632") {
        outDetail = "ClientHello golden vector mismatch";
        return false;
    }

    // Same inputs and digest as UdpSessionSecurityTests in ScarlettServer.
    uint8_t cookie[32]{}, xPub[32]{}, seed[32]{};
    for (int i = 0; i < 32; ++i) { cookie[i] = uint8_t(0x20 + i); xPub[i] = uint8_t(0x40 + i); seed[i] = 7; }
    auto edPub = crypto::Ed25519PublicKey(seed);
    auto auth = wire::BuildClientAuth(3, nonce, cookie, xPub, edPub.data(), 0xFFu, seed, "p-gold", "golden-token");
    auto authHash = crypto::Sha256(auth.data(), auth.size());
    if (auth.size() != 225 ||
        crypto::ToHex(authHash.data(), authHash.size()) != "b6d11d61b36f8ce057b5c229916ead1751f2e35d2064c3b5ad5d2de49d44c7ae") {
        outDetail = "ClientAuth golden vector mismatch: " + crypto::ToHex(authHash.data(), authHash.size());
        return false;
    }

    // Calculated with OpenSSL. Same inputs and packets as Snet2CipherTests in ScarlettServer.
    uint8_t shared[32]{}, transcript[32]{};
    for (int i = 0; i < 32; ++i) { shared[i] = uint8_t(i); transcript[i] = uint8_t(0x80 + i); }
    const crypto::Snet2SessionKeys keys = crypto::DeriveSessionKeys(shared, transcript);
    const std::vector<Tlv> message{Tlv{0x15, {7, 0, 0, 0, 0}}};
    struct Golden { bool aes, server; const char* hex; };
    for (const Golden& g : {
             Golden{true, false, "5332110344332211080706050403020103006b69aa4aeac154e0699ca0ab2343f60edc147ece2c319a1b"},
             Golden{true, true, "533211034433221108070605040302010300c51ea5f3f18dbe05ae775db8094b120300ce11194a70236d"},
             Golden{false, false, "533210034433221108070605040302010300831269f43c0edef39753014aacd19ce27d48a5ab4a2cd833"}}) {
        if (g.aes && !crypto::AesGcm256::Available()) continue;
        PacketCipher from, to, old;
        from.SetKeys(keys, kCapAesGcm, g.server);
        to.SetKeys(keys, kCapAesGcm, !g.server);
        old.SetKeys(keys, kCapsAllImplemented, !g.server);
        auto packet = from.Seal(0x11223344u, 0x0102030405060708ULL, message, g.aes);
        std::vector<uint8_t> plain;
        if (crypto::ToHex(packet.data(), packet.size()) != g.hex || !to.Open(packet.data(), packet.size(), plain) ||
            crypto::ToHex(plain.data(), plain.size()) != "1505000700000000") {
            outDetail = "Data packet golden vector mismatch: " + crypto::ToHex(packet.data(), packet.size());
            return false;
        }
        if (old.Open(packet.data(), packet.size(), plain) == g.aes ||
            old.Seal(1, 1, message, true)[2] != uint8_t(PacketKind::EncryptedData)) {
            outDetail = "A cipher that was not agreed was used";
            return false;
        }
        for (size_t i = 0; i < packet.size(); ++i) {
            packet[i] ^= 1;
            if (to.Open(packet.data(), packet.size(), plain)) { outDetail = "Altered packet accepted"; return false; }
            packet[i] ^= 1;
        }
    }

    ReliableLane lane(0);
    for (uint32_t s = 2; s < 2000; ++s) {
        uint8_t f[8]{};
        crypto::Store32LE(f + 1, s);
        Tlv ack{};
        if (!lane.OnIncomingFrame(f, sizeof(f), ack).empty()) { outDetail = "ReliableLane order fail"; return false; }
    }
    if (lane.BufferedFrames() > ReliableLane::kMaxReorderAhead) { outDetail = "ReliableLane bound fail"; return false; }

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
