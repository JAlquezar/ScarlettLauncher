// SPDX-License-Identifier: Apache-2.0
// The movement of a player in a third of the bytes, from the server to the games. It names the player with a short number and leaves out
// what almost never changes, which came before in a card, and what has nothing to say at this moment.
// Same layout as Snet2Motion.cs in the server; both sides share the test vectors (motion_vectors.inc).
#pragma once

// Snet2Protocol.h includes this file in its middle, after MovementNode and the functions that write numbers.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace scarlett::net {

/// What the short movements leave out.
struct MotionCard {
    uint16_t slot = 0;
    uint8_t revision = 0;  // zero when it only says whose the number is, like the ones of the postures
    std::string player, name;
    uint64_t pedModel = 0, vehModel = 0;
};

namespace motion {

using namespace wire;

constexpr uint32_t kWanted = 7, kMoves = 1u << 3, kRides = 1u << 4, kDrives = 1u << 5, kTurns = 1u << 6, kAims = 1u << 7, kArmoured = 1u << 8,
                   kHurt = 1u << 9, kArmed = 1u << 10, kActs = 1u << 11, kStamped = 1u << 12, kDistant = 1u << 13;
constexpr int32_t kUsualHealth = 200;
constexpr size_t kLeast = 7 + 9 + 2, kMost = 96;
constexpr double kPlaceStep = 0.002, kPlaceMost = 16000.0, kAimStep = 0.02, kAimMost = 650.0;

inline int64_t Whole(double v, double step) noexcept { return std::isfinite(v) ? std::llround((std::max)(-2147483647.0, (std::min)(2147483647.0, v / step))) : 0; }
inline void Short(std::vector<uint8_t>& b, double v, double step) { AppendI16LE(b, static_cast<int16_t>((std::max)(int64_t(-32767), (std::min)(int64_t(32767), Whole(v, step))))); }
inline void Var(std::vector<uint8_t>& b, uint32_t v) {
    for (; v > 127; v >>= 7) b.push_back(static_cast<uint8_t>(v | 128));
    b.push_back(static_cast<uint8_t>(v));
}

/// Only the tests write one here: the games say the whole movement, and the server makes it short.
inline std::vector<uint8_t> Encode(const MovementNode& n, uint16_t slot, uint8_t revision) {
    std::vector<uint8_t> b;
    const bool rides = n.seat >= 0 || n.vehNetId != 0, drives = n.seat == 0;
    const bool distant = (std::max)({std::fabs(n.x), std::fabs(n.y), std::fabs(n.z)}) > kPlaceMost;
    const uint32_t flags = (std::min)(uint32_t(n.wantedLevel), 6u) | (n.velX != 0 || n.velY != 0 || n.velZ != 0 ? kMoves : 0) | (rides ? kRides : 0) | (drives ? kDrives : 0) |
                           (rides && n.hasRot3 ? kTurns : 0) | (n.hasAimTarget ? kAims : 0) | (n.armour != 0 ? kArmoured : 0) | (n.health != kUsualHealth ? kHurt : 0) |
                           (n.weaponHash != 0 ? kArmed : 0) | (n.combatFlags != 0 ? kActs : 0) | (n.stampMs != 0 ? kStamped : 0) | (distant ? kDistant : 0);
    AppendU16LE(b, slot);
    AppendU16LE(b, static_cast<uint16_t>(n.sequence));
    b.push_back(revision);
    AppendU16LE(b, static_cast<uint16_t>(flags));
    for (const double at : {n.x, n.y, n.z}) {
        const auto v = static_cast<uint32_t>(Whole(at, distant ? 0.001 : kPlaceStep));
        for (int i = 0; i < (distant ? 4 : 3); ++i) b.push_back(static_cast<uint8_t>(v >> 8 * i));
    }
    AppendU16LE(b, QuantHdg(n.headingRad));
    if (flags & kStamped) AppendU16LE(b, static_cast<uint16_t>(n.stampMs));
    if (flags & kMoves) { Short(b, n.velX, 0.01); Short(b, n.velY, 0.01); Short(b, n.velZ, 0.01); }
    if (flags & kArmed) Var(b, n.weaponHash);
    if (flags & kActs) Var(b, n.combatFlags);
    if (flags & kHurt) Var(b, static_cast<uint32_t>((std::max)(0, n.health)));
    if (flags & kArmoured) Var(b, static_cast<uint32_t>((std::max)(0, n.armour)));
    if (rides) { b.push_back(static_cast<uint8_t>(static_cast<int8_t>((std::max)(-128, (std::min)(127, n.seat))))); AppendU32LE(b, n.vehNetId); }
    if (drives) { Short(b, n.vehSteer, 1 / 32767.0); Short(b, n.vehFwdSpeed, 0.01); Var(b, n.vehFlags); }
    if (flags & kTurns) { Short(b, n.rotPitch, 0.01); Short(b, n.rotRoll, 0.01); Short(b, n.rotYaw, 0.01); }
    if (flags & kAims) {
        const double x = n.aimX - n.x, y = n.aimY - n.y, z = n.aimZ - n.z, most = (std::max)({std::fabs(x), std::fabs(y), std::fabs(z)});
        const double less = most > kAimMost ? kAimMost / most : 1;
        Short(b, x * less, kAimStep); Short(b, y * less, kAimStep); Short(b, z * less, kAimStep);
    }
    return b;
}

/// Reads one piece after another; once something does not fit, everything is zero and `ok` stays false.
struct Reader {
    const uint8_t* b;
    size_t len, p = 0;
    bool ok = true;

    bool Room(size_t n) noexcept { return ok = ok && p + n <= len; }
    uint32_t Whole(int bytes) noexcept {
        if (!Room(bytes)) return 0;
        uint32_t v = 0;
        for (int i = 0; i < bytes; ++i) v |= uint32_t(b[p + i]) << 8 * i;
        p += bytes;
        return v;
    }
    double Short(double step) noexcept { return static_cast<int16_t>(Whole(2)) * step; }
    uint32_t Var() noexcept {
        uint32_t v = 0;
        for (int shift = 0; shift < 35; shift += 7) {
            const uint32_t one = Whole(1);
            v |= (one & 127) << shift;
            if (!ok || one < 128) return v;
        }
        ok = false;
        return 0;
    }
};

/// `lastSequence` is the one of the same player, to know the half of the number that does not travel.
inline bool Decode(const uint8_t* b, size_t len, const MotionCard& card, uint32_t lastSequence, MovementNode& out) {
    if (len < kLeast || len > kMost) return false;
    Reader r{b, len};
    if (r.Whole(2) != card.slot) return false;
    MovementNode n{};
    n.sequence = lastSequence + static_cast<uint32_t>(static_cast<int16_t>(static_cast<uint16_t>(r.Whole(2)) - static_cast<uint16_t>(lastSequence)));
    r.Whole(1);
    const uint32_t flags = r.Whole(2);
    for (double* at : {&n.x, &n.y, &n.z})
        *at = flags & kDistant ? static_cast<int32_t>(r.Whole(4)) * 0.001 : (static_cast<int32_t>(r.Whole(3) << 8) >> 8) * kPlaceStep;
    n.headingRad = r.Whole(2) * (6.283185307179586 / 65536.0);
    n.quatW = static_cast<float>(std::cos(n.headingRad / 2));
    n.quatY = static_cast<float>(std::sin(n.headingRad / 2));
    n.playerId = card.player;
    n.displayName = card.name;
    n.pedModel = card.pedModel;
    n.wantedLevel = static_cast<uint8_t>(flags & kWanted);
    if (flags & kStamped) n.stampMs = r.Whole(2);
    if (flags & kMoves) { n.velX = r.Short(0.01); n.velY = r.Short(0.01); n.velZ = r.Short(0.01); }
    if (flags & kArmed) n.weaponHash = r.Var();
    if (flags & kActs) n.combatFlags = r.Var();
    const uint32_t health = flags & kHurt ? r.Var() : kUsualHealth, armour = flags & kArmoured ? r.Var() : 0;
    n.health = static_cast<int32_t>(health);
    n.armour = static_cast<int32_t>(armour);
    if (flags & kRides) { n.seat = static_cast<int8_t>(r.Whole(1)); n.vehNetId = r.Whole(4); n.vehModel = card.vehModel; }
    if (flags & kDrives) { n.vehSteer = static_cast<float>(r.Short(1 / 32767.0)); n.vehFwdSpeed = static_cast<float>(r.Short(0.01)); n.vehFlags = r.Var(); }
    if (flags & kTurns) {
        n.hasRot3 = true;
        n.rotPitch = static_cast<float>(r.Short(0.01)); n.rotRoll = static_cast<float>(r.Short(0.01)); n.rotYaw = static_cast<float>(r.Short(0.01));
    }
    if (flags & kAims) {
        n.hasAimTarget = true;
        n.aimX = static_cast<float>(n.x + r.Short(kAimStep)); n.aimY = static_cast<float>(n.y + r.Short(kAimStep)); n.aimZ = static_cast<float>(n.z + r.Short(kAimStep));
    }
    if (!r.ok || r.p != len || health > 0x7FFFFFFFu || armour > 0x7FFFFFFFu) return false;
    out = std::move(n);
    return true;
}

inline bool DecodeCard(const uint8_t* b, size_t len, MotionCard& out) {
    Reader r{b, len};
    const auto text = [&] {
        const size_t n = r.Whole(1);
        if (n > 64 || !r.Room(n)) { r.ok = false; return std::string(); }
        r.p += n;
        return std::string(reinterpret_cast<const char*>(b + r.p - n), n);
    };
    MotionCard c;
    c.slot = static_cast<uint16_t>(r.Whole(2));
    c.player = text();
    if (!r.ok || c.slot == 0 || c.player.empty()) return false;
    MotionCard more = c;
    more.revision = static_cast<uint8_t>(r.Whole(1));
    more.name = text();
    more.pedModel = r.Whole(4); more.pedModel |= uint64_t(r.Whole(4)) << 32;
    more.vehModel = r.Whole(4); more.vehModel |= uint64_t(r.Whole(4)) << 32;
    out = r.ok ? more : c;
    return true;
}

}  // namespace motion

/// What this game knows of the short numbers: with it, each short movement is again a whole one. Of the network thread only.
class CardBook {
public:
    void Clear() { known_.clear(); said_.clear(); }

    void Learn(const uint8_t* b, size_t len) {
        MotionCard card;
        if (!motion::DecodeCard(b, len, card) || card.revision == 0) return;
        const auto said = said_.find(card.player);
        Entry& e = known_[card.slot];
        if (said != said_.end()) e.sequence = said->second;
        e.card = std::move(card);
    }

    /// A whole movement comes with each card, so that nobody waits for it. It also says the whole number, and the models before the card does.
    void Saw(const MovementNode& n) {
        said_[n.playerId] = n.sequence;
        for (auto& [slot, e] : known_) {
            if (e.card.player != n.playerId) continue;
            e.sequence = n.sequence;
            e.card.name = n.displayName;
            e.card.pedModel = n.pedModel;
            if (n.vehModel != 0) e.card.vehModel = n.vehModel;
            return;
        }
    }

    /// False when its card has not arrived yet, or is not a movement.
    bool Read(const uint8_t* b, size_t len, MovementNode& out) {
        if (len < motion::kLeast) return false;
        const auto at = known_.find(static_cast<uint16_t>(b[0] | b[1] << 8));
        if (at == known_.end() || !motion::Decode(b, len, at->second.card, at->second.sequence, out)) return false;
        if (static_cast<int32_t>(out.sequence - at->second.sequence) > 0) at->second.sequence = out.sequence;
        return true;
    }

private:
    struct Entry { MotionCard card; uint32_t sequence = 0; };
    std::unordered_map<uint16_t, Entry> known_;
    std::unordered_map<std::string, uint32_t> said_;  // number of the last whole movement of each player
};

/// When each movement left, seen from here. The ones that waited on the way are as old as they really are, and the copy does not go back and forth.
class SenderClock {
public:
    /// How late it came compared with the fastest ones, in milliseconds. `stampMs` may only bring its lower half.
    double Late(uint32_t stampMs, double arrivedMs) {
        if (stampMs == 0) return 0;
        if (!known_ || arrivedMs - heardMs_ > 5000) { known_ = true; last_ = stampMs; said_ = 0; least_ = arrivedMs; }
        const int32_t ahead = static_cast<int16_t>(static_cast<uint16_t>(stampMs) - static_cast<uint16_t>(last_));
        last_ = stampMs;
        said_ += ahead;
        heardMs_ = arrivedMs;
        const double took = arrivedMs - said_;
        // The clock of the other goes a little faster or slower: what was the least is forgotten little by little.
        least_ = (std::min)(took, least_ + 0.01);
        if (took - least_ > 2000) { known_ = false; return 0; }
        return took - least_;
    }

private:
    bool known_ = false;
    uint32_t last_ = 0;
    double said_ = 0, least_ = 0, heardMs_ = 0;
};

}  // namespace scarlett::net
