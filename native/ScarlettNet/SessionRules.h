// SPDX-License-Identifier: Apache-2.0
// Session rules that do not touch the game: what is shared between players and what is sent about ourselves.
// Kept free of natives so selfcheck_sync.cpp can run them without GTA VI.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>

namespace scarlett::rules {

/// Server text that removes a player at once. Same format as FormatPeerLeft in ScarlettUdpRelay.Sessions.cs.
inline bool ParsePeerLeft(const std::string& packet, std::string& outPlayerId) {
    static const std::string kPrefix = "PEERLEFT:";
    if (packet.compare(0, kPrefix.size(), kPrefix) != 0) return false;
    std::string id = packet.substr(kPrefix.size());
    if (id.empty() || id.size() > 64) return false;
    for (char c : id) {
        if (static_cast<unsigned char>(c) <= ' ' || c == '|') return false;
    }
    outPlayerId = std::move(id);
    return true;
}

/// Wanted level taken from one nearby player.
/// A level is adopted only when it rises, or when we get close to somebody who already has it.
/// Copying it whenever it is higher made two players hand the same stars back and forth forever.
class WantedShare {
public:
    static constexpr float kForgetMarginMeters = 25.0f;

    /// Level to adopt now, or 0. It stays pending until Settle() or until our own level reaches it.
    int32_t Offer(int32_t peerLevel, bool inRange, bool farAway, int32_t localLevel) {
        if (peerLevel <= 0 || farAway) {
            seen_ = 0;
            return 0;
        }
        if (peerLevel < seen_) seen_ = peerLevel;
        if (!inRange) return 0;
        if (localLevel >= peerLevel) seen_ = peerLevel;
        return peerLevel > seen_ ? peerLevel : 0;
    }

    /// The level was adopted, or deliberately ignored.
    void Settle(int32_t level) { seen_ = (std::max)(seen_, level); }

private:
    int32_t seen_ = 0;
};

/// Compares the speed the game reports with how far we really moved.
/// In slow motion the game keeps reporting full speed, so the others would run ahead and be pulled back.
class MotionTruth {
public:
    static constexpr uint64_t kWindowMs = 180;
    static constexpr uint64_t kMaxGapMs = 400;
    static constexpr float kMinSpeed = 4.0f;
    static constexpr float kMismatch = 0.5f;

    /// Factor in [0, 1] for the reported velocity. Returns 1 while there is not enough history.
    float Factor(float x, float y, float z, float reportedSpeed, uint64_t nowMs) {
        if (count_ > 0 && nowMs - At(count_ - 1).ms > kMaxGapMs) count_ = 0;
        float factor = 1.0f;
        for (size_t i = count_; i-- > 0;) {
            const Sample& old = At(i);
            const uint64_t age = nowMs - old.ms;
            if (age < kWindowMs) continue;
            const float dx = x - old.x, dy = y - old.y, dz = z - old.z;
            const float real = std::sqrt(dx * dx + dy * dy + dz * dz) * 1000.0f / static_cast<float>(age);
            if (reportedSpeed >= kMinSpeed && real < reportedSpeed * kMismatch) factor = real / reportedSpeed;
            break;
        }
        Push(Sample{x, y, z, nowMs});
        return factor;
    }

    void Reset() { count_ = 0; }

private:
    struct Sample {
        float x = 0.0f, y = 0.0f, z = 0.0f;
        uint64_t ms = 0;
    };
    static constexpr size_t kCapacity = 64;

    const Sample& At(size_t i) const { return ring_[(start_ + i) % kCapacity]; }

    void Push(const Sample& s) {
        if (count_ == kCapacity) {
            start_ = (start_ + 1) % kCapacity;
            --count_;
        }
        ring_[(start_ + count_) % kCapacity] = s;
        ++count_;
    }

    std::array<Sample, kCapacity> ring_{};
    size_t start_ = 0;
    size_t count_ = 0;
};

/// The game stops producing samples while the map or a loading screen is open, but the network thread goes on.
constexpr uint64_t kStaleSampleMs = 250;
constexpr uint64_t kStaleSendIntervalMs = 200;

template <typename Snapshot>
bool StopIfStale(Snapshot& snap, uint64_t nowMs) {
    if (snap.sampleMs == 0 || nowMs <= snap.sampleMs || nowMs - snap.sampleMs < kStaleSampleMs) return false;
    snap.velX = snap.velY = snap.velZ = 0.0f;
    snap.vehFwdSpeed = 0.0f;
    snap.isShooting = false;
    snap.isSprinting = false;
    return true;
}

}  // namespace scarlett::rules
