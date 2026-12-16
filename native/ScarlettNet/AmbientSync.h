// SPDX-License-Identifier: Apache-2.0
// Clean-room ScarlettSync Phase 3 & 4 manager:
// Area Host traffic/ped/police replication, alpha fades, ownership hand-off, and mutual damage.
#pragma once

#include "GameAbi.h"
#include "SyncBase64.h"
#include "SyncTraceLog.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <functional>
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace scarlett::ambient {

constexpr float kTwoPi = 6.28318530718f;
constexpr float kPi = 3.14159265359f;
constexpr ULONGLONG kFadeDurationMs = 180ULL;
constexpr ULONGLONG kStaleDespawnMs = 3500ULL;
constexpr ULONGLONG kSpawnTaskTimeoutMs = 950ULL;
constexpr ULONGLONG kVehSpawnSpacingMs = 0ULL;
constexpr ULONGLONG kPedSpawnSpacingMs = 0ULL;
constexpr ULONGLONG kUnspawnedTargetStaleMs = 2400ULL;
constexpr ULONGLONG kSpawnedBehindStaleMs = 1200ULL;
constexpr ULONGLONG kSpawnedNormalStaleMs = 2400ULL;
constexpr ULONGLONG kSpawnedCloseStaleMs = 3200ULL;
constexpr ULONGLONG kFadeDeleteSpacingMs = 55ULL;
constexpr ULONGLONG kCleanupPollIntervalMs = 200ULL;
constexpr ULONGLONG kUnseatSpacingMs = 160ULL;
constexpr uint64_t  kProtagonistJasonModel64 = 0xFBF1DAE41545B75DULL;
constexpr uint64_t  kProtagonistLuciaModel64 = 0xCBBE9E407F67D2CCULL;

inline float WrapRad(float a) {
    if (!std::isfinite(a)) return 0.0f;
    float r = std::fmod(a + kPi, kTwoPi);
    if (r < 0.0f) r += kTwoPi;
    return r - kPi;
}

inline bool ContainsHandle(const std::vector<scarlett::abi::NativeHandle>& list, const scarlett::abi::NativeHandle& h) {
    if (!h.IsValid()) return false;
    for (const auto& item : list) {
        if (item == h) return true;
    }
    return false;
}

struct AmbVehSnapshot {
    uint32_t ambId = 0;
    uint64_t model64 = 0;
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    float hdg = 0.0f;
    float vx = 0.0f;
    float vy = 0.0f;
    float vz = 0.0f;
    float pitch = 0.0f;
    float roll = 0.0f;
    uint32_t flags = 0; // bit0=engineOn, bit1=sirenOn, bit2=hasDriver, bit3=dead
    uint32_t preset = 0; // _GET_VEHICLE_PRESET_HASH: variant, paint and fitted parts
    int32_t engHp = 1000;
    int32_t bodyHp = 1000;
    uint8_t tyreMask = 0;
    std::vector<uint32_t> customItems;
    uint32_t trailerAmbId = 0;
    uint32_t truckAmbId = 0;
    uint32_t seq = 0;
    ULONGLONG rxMs = 0;
};

struct AmbPedSnapshot {
    uint32_t ambId = 0;
    uint64_t model64 = 0;
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    float hdg = 0.0f;
    float vx = 0.0f;
    float vy = 0.0f;
    float vz = 0.0f;
    int32_t hp = 200;
    uint32_t flags = 0; // bit0=dead, bit1=inVehicle, bit2=cop, bit3=shooting, bit4=fleeing, bit5=ragdoll
    uint32_t vehAmbId = 0;
    int32_t seat = -99; // -1=driver, 0..3=passenger, -99=unknown/on-foot
    std::vector<uint64_t> outfitItems;
    uint32_t scenario = 0;
    uint32_t seq = 0;
    ULONGLONG rxMs = 0;
};

struct IncomingAmbHit {
    std::string attackerId;
    char kind = 'P'; // 'P' or 'V'
    uint32_t ambId = 0;
    int32_t dmg = 0;
    uint32_t weaponOrPart = 0;
    uint32_t extraMask = 0;
};

struct HostTrackedVeh {
    uint32_t ambId = 0;
    scarlett::abi::NativeHandle handle{};
    uint64_t model64 = 0;
    ULONGLONG lastSeenMs = 0;
    ULONGLONG lastSampledMs = 0;
    ULONGLONG lastLookSentMs = 0;
};

struct HostTrackedPed {
    uint32_t ambId = 0;
    scarlett::abi::NativeHandle handle{};
    uint64_t model64 = 0;
    ULONGLONG lastSeenMs = 0;
    ULONGLONG lastOutfitReadMs = 0;
    uint64_t outfitHash = 0;
    ULONGLONG lastScenarioReadMs = 0;
    uint32_t scenario = 0;
    uint32_t actionFlags = 0;
};

struct FollowerVehClone {
    AmbVehSnapshot target{};
    scarlett::abi::NativeHandle handle{};
    ULONGLONG spawnMs = 0;
    ULONGLONG fadeOutStartMs = 0;
    bool fadeInComplete = false;
    bool fadingOut = false;
    bool hasRender = false;
    bool appliedEngineOn = false;
    bool appliedSirenOn = false;
    int32_t appliedEngHp = 1000;
    int32_t appliedBodyHp = 1000;
    uint8_t appliedTyreMask = 0;
    int32_t probeEngHp = 1000;
    uint8_t probeTyreMask = 0;
    ULONGLONG lastDamageProbeMs = 0;
    ULONGLONG claimedFadeMs = 0;
    ULONGLONG smoothRecoveryUntilMs = 0;
    ULONGLONG lastSnapLogMs = 0;
    bool appliedCustom = false;
    uint64_t appliedCustomHash = 0;
    uint32_t appliedPreset = 0;
    ULONGLONG lastPresetTryMs = 0;
    bool appliedSirenParts = false;
    ULONGLONG lastSirenPartsMs = 0;
    uint32_t attachedTrailerId = 0;
    uint32_t attachedTruckId = 0;
};

struct FollowerPedClone {
    AmbPedSnapshot target{};
    scarlett::abi::NativeHandle handle{};
    ULONGLONG spawnMs = 0;
    ULONGLONG fadeOutStartMs = 0;
    bool fadeInComplete = false;
    bool fadingOut = false;
    bool seatedInVeh = false;
    uint32_t seatedVehAmbId = 0;
    bool deadApplied = false;
    int32_t lastObservedHp = 200;
    ULONGLONG lastGaitMs = 0;
    ULONGLONG lastDamageProbeMs = 0;
    ULONGLONG smoothRecoveryUntilMs = 0;
    ULONGLONG lastSnapLogMs = 0;
    uint64_t appliedOutfitHash = 0;
    ULONGLONG lastOutfitApplyMs = 0;
    uint64_t outfitAttemptHash = 0;
    uint8_t outfitAttempts = 0;
    uint32_t appliedScenario = 0;
    bool appliedFlee = false;
};

struct PendingAmbSpawn {
    bool active = false;
    bool isVehicle = false;
    uint32_t ambId = 0;
    uint64_t model64 = 0;
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    float hdg = 0.0f;
    uint64_t taskPtr = 0;
    ULONGLONG startedMs = 0;
    uint8_t peakState = 0;
};

struct ClaimedHostVeh {
    scarlett::abi::NativeHandle handle{};
    uint32_t ambId = 0;
    uint64_t model64 = 0;
    ULONGLONG claimedMs = 0;
};

struct CachedHostVehCustom {
    std::vector<uint32_t> items;
    ULONGLONG sampledMs = 0;
};

struct FadingCleanupEntity {
    scarlett::abi::NativeHandle handle{};
    bool isVehicle = false;
    ULONGLONG startMs = 0;
};

class AmbientSyncManager {
public:
    static constexpr size_t kMaxTrackedVehs = 24;
    static constexpr size_t kMaxDrivenVehs = 16;
    static constexpr size_t kMaxParkedVehs = 8;
    static constexpr size_t kMaxTrackedPeds = 32;
    static constexpr size_t kMaxOnFootPedReserved = 12;
    static constexpr size_t kMaxFadingVehCleanup = 32;
    static constexpr size_t kMaxFadingPedCleanup = 32;
    static constexpr size_t kMaxFadingCleanup = 64;
    using EntitySpawnRequestFn = std::function<bool(
        bool isVehicle,
        uint64_t model64,
        float x,
        float y,
        float z,
        float headingRad,
        int32_t health,
        const scarlett::abi::NativeHandle& handle,
        ULONGLONG nowMs)>;
    using EntityQuotaBackoffFn = std::function<bool()>;

    void SetEntityRegistrySpawnBridge(EntitySpawnRequestFn fn) {
        std::lock_guard<std::mutex> lock(mu_);
        entitySpawnRequestFn_ = std::move(fn);
    }

    void SetEntityRegistryQuotaBackoffBridge(EntityQuotaBackoffFn fn) {
        std::lock_guard<std::mutex> lock(mu_);
        entityQuotaBackoffFn_ = std::move(fn);
    }

    void SetEntityRegistryActive(bool active) noexcept {
        entityRegistryActive_.store(active, std::memory_order_release);
    }

    bool IsEntityRegistryActive() const noexcept {
        return entityRegistryActive_.load(std::memory_order_acquire);
    }

    bool IsAreaHostRole() const {
        std::lock_guard<std::mutex> lock(mu_);
        return isHost_;
    }

    int AreaHostEpoch() const {
        std::lock_guard<std::mutex> lock(mu_);
        return epoch_;
    }

    void SetSharedEnabled(bool enabled) {
        std::lock_guard<std::mutex> lock(mu_);
        if (sharedEnabled_ != enabled) {
            sharedEnabled_ = enabled;
            if (!enabled) {
                BeginFadeOutAllFollowerUnlocked(GetTickCount64());
            }
        }
    }

    void OnAreaHostPacket(
        bool isHost,
        const std::string& hostId,
        int followerCount,
        int epoch,
        ULONGLONG nowMs,
        std::vector<std::string>& outLogs) {
        std::lock_guard<std::mutex> lock(mu_);
        bool roleChanged = (isHost_ != isHost) || hostId_ != hostId || epoch_ != epoch;
        if (roleChanged || !hasRoleYet_) {
            hasRoleYet_ = true;
            char logBuf[192];
            if (isHost) {
                std::snprintf(logBuf, sizeof(logBuf),
                    "Area Host role -> HOST (followers=%d, epoch=%d)", followerCount, epoch);
            } else {
                std::snprintf(logBuf, sizeof(logBuf),
                    "Area Host role -> FOLLOWER of %s (epoch=%d)", hostId.c_str(), epoch);
            }
            outLogs.push_back(logBuf);
            if (!isHost && !hostId.empty()) {
                followerGraceUntilMs_ = (std::max)(followerGraceUntilMs_, nowMs + 1200ULL);
            }
        }
        isHost_ = isHost;
        hostId_ = hostId;
        followerCount_ = followerCount;
        epoch_ = epoch;
        lastAreaHostMs_ = nowMs;
    }

    void SetGracePeriod(ULONGLONG untilMs) {
        std::lock_guard<std::mutex> lock(mu_);
        followerGraceUntilMs_ = (std::max)(followerGraceUntilMs_, untilMs);
    }

    bool ShouldSuppressLocalAmbient(ULONGLONG nowMs) const {
        std::lock_guard<std::mutex> lock(mu_);
        return sharedEnabled_ && !isHost_ && !hostId_.empty() &&
               scarlett::abi::ElapsedMs(nowMs, lastAreaHostMs_) < 5000ULL;
    }

    bool HasPendingSpawns() const {
        std::lock_guard<std::mutex> lock(mu_);
        if (!sharedEnabled_ || isHost_ || hostId_.empty()) return false;
        if (!vehSpawn_.active && CountActiveFollowerVehsUnlocked() < kMaxTrackedVehs &&
            followerVehs_.size() < kMaxTrackedVehs + 12) {
            for (const auto& kv : followerVehTargets_) {
                if (followerVehs_.count(kv.first) == 0) return true;
            }
        }
        if (!pedSpawn_.active && CountActiveFollowerPedsUnlocked() < kMaxTrackedPeds &&
            followerPeds_.size() < kMaxTrackedPeds + 12) {
            for (const auto& kv : followerPedTargets_) {
                if (followerPeds_.count(kv.first) == 0) return true;
            }
        }
        return false;
    }

    bool HasActiveSpawnTask() const {
        std::lock_guard<std::mutex> lock(mu_);
        return vehSpawn_.active || pedSpawn_.active;
    }

    void TrySubmitSpawnsOnMatchingProgram(
        uintptr_t base,
        ULONGLONG nowMs,
        int32_t pedTaskTypeId,
        bool allowNewSpawns = true) {
        if (!base || pedTaskTypeId < 0 || !allowNewSpawns) return;
        std::lock_guard<std::mutex> lock(mu_);
        if (entityRegistryActive_.load(std::memory_order_acquire)) return;
        if (nowMs < followerGraceUntilMs_) return;
        bool suppressLocal = !isHost_ && !hostId_.empty() &&
                             scarlett::abi::ElapsedMs(nowMs, lastAreaHostMs_) < 5000ULL;
        if (!sharedEnabled_ || !suppressLocal) return;
        SyncFollowerSpawnsAndDespawnsUnlocked(base, nowMs, pedTaskTypeId, allowNewSpawns);
    }

    void OnAmbVehPacket(const std::string& payload, ULONGLONG nowMs) {
        std::vector<std::string> fields;
        SplitChar(payload, '|', fields);
        if (fields.size() < 5) return;

        std::string senderId = fields[0];
        int pktEpoch = static_cast<int>(std::strtol(fields[1].c_str(), nullptr, 10));
        uint32_t pktSeq = static_cast<uint32_t>(std::strtoul(fields[2].c_str(), nullptr, 10));
        std::vector<std::string> items;
        SplitChar(fields[4], ';', items);

        std::lock_guard<std::mutex> lock(mu_);
        if (!sharedEnabled_ || isHost_ || (!hostId_.empty() && senderId != hostId_)) {
            return;
        }
        if (pktEpoch != epoch_) return;
        if (pktSeq != 0 && latestVehSeq_ != 0 &&
            pktSeq < latestVehSeq_ && (latestVehSeq_ - pktSeq) < 1000u) {
            return;
        }
        if (pktSeq > latestVehSeq_) latestVehSeq_ = pktSeq;
        for (const std::string& item : items) {
            if (item.empty()) continue;
            std::vector<std::string> cols;
            SplitChar(item, ',', cols);
            if (cols.size() < 14) continue;

            AmbVehSnapshot snap{};
            snap.ambId = static_cast<uint32_t>(std::strtoul(cols[0].c_str(), nullptr, 16));
            snap.model64 = std::strtoull(cols[1].c_str(), nullptr, 16);
            snap.x = static_cast<float>(std::strtod(cols[2].c_str(), nullptr));
            snap.y = static_cast<float>(std::strtod(cols[3].c_str(), nullptr));
            snap.z = static_cast<float>(std::strtod(cols[4].c_str(), nullptr));
            snap.hdg = static_cast<float>(std::strtod(cols[5].c_str(), nullptr));
            snap.vx = static_cast<float>(std::strtod(cols[6].c_str(), nullptr));
            snap.vy = static_cast<float>(std::strtod(cols[7].c_str(), nullptr));
            snap.vz = static_cast<float>(std::strtod(cols[8].c_str(), nullptr));
            snap.pitch = static_cast<float>(std::strtod(cols[9].c_str(), nullptr));
            snap.roll = static_cast<float>(std::strtod(cols[10].c_str(), nullptr));
            snap.flags = static_cast<uint32_t>(std::strtoul(cols[11].c_str(), nullptr, 10));
            snap.engHp = static_cast<int32_t>(std::strtol(cols[12].c_str(), nullptr, 10));
            snap.bodyHp = static_cast<int32_t>(std::strtol(cols[13].c_str(), nullptr, 10));
            snap.tyreMask = (cols.size() >= 15)
                ? static_cast<uint8_t>(std::strtoul(cols[14].c_str(), nullptr, 10) & 0xFFu)
                : 0;
            auto prevTarget = followerVehTargets_.find(snap.ambId);
            bool lookProvided = false;
            if (cols.size() >= 16 && !cols[15].empty()) {
                lookProvided = true;
                const std::string& lookField = cols[15];
                if (lookField == "-") {
                    snap.customItems.clear();
                } else if (lookField.rfind("b64:", 0) == 0) {
                    std::vector<uint32_t> decoded;
                    if (scarlett::syncb64::DecodeU32(lookField.substr(4), decoded, 200)) {
                        snap.customItems = std::move(decoded);
                    }
                } else {
                    std::vector<std::string> hToks;
                    SplitChar(lookField, '+', hToks);
                    for (const std::string& ht : hToks) {
                        if (ht.empty() || snap.customItems.size() >= 200) continue;
                        uint32_t hv = static_cast<uint32_t>(std::strtoul(ht.c_str(), nullptr, 16));
                        if (hv != 0U) snap.customItems.push_back(hv);
                    }
                }
            }
            if (!lookProvided && prevTarget != followerVehTargets_.end()) {
                snap.customItems = prevTarget->second.customItems;
            }
            if (cols.size() >= 17 && !cols[16].empty()) {
                snap.preset = static_cast<uint32_t>(std::strtoul(cols[16].c_str(), nullptr, 16));
            }
            if (cols.size() >= 18 && !cols[17].empty()) {
                snap.trailerAmbId = static_cast<uint32_t>(std::strtoul(cols[17].c_str(), nullptr, 16));
            }
            if (cols.size() >= 19 && !cols[18].empty()) {
                snap.truckAmbId = static_cast<uint32_t>(std::strtoul(cols[18].c_str(), nullptr, 16));
            }
            snap.seq = pktSeq;
            snap.rxMs = nowMs;
            if (snap.ambId == 0 || snap.model64 == 0 ||
                !std::isfinite(snap.x) || !std::isfinite(snap.y) || !std::isfinite(snap.z)) {
                continue;
            }
            if (followerVehTargets_.count(snap.ambId) == 0 && followerVehTargets_.size() >= kMaxTrackedVehs * 2) {
                auto evictIt = followerVehTargets_.end();
                ULONGLONG oldestUnspawned = ULLONG_MAX;
                auto oldestAny = followerVehTargets_.end();
                ULONGLONG oldestAnyRx = ULLONG_MAX;
                for (auto it = followerVehTargets_.begin(); it != followerVehTargets_.end(); ++it) {
                    if (it->second.rxMs < oldestAnyRx) {
                        oldestAnyRx = it->second.rxMs;
                        oldestAny = it;
                    }
                    if (followerVehs_.count(it->first) == 0 && it->second.rxMs < oldestUnspawned) {
                        oldestUnspawned = it->second.rxMs;
                        evictIt = it;
                    }
                }
                if (evictIt == followerVehTargets_.end()) evictIt = oldestAny;
                if (evictIt != followerVehTargets_.end()) {
                    followerVehTargets_.erase(evictIt);
                    ++evictedTargets_;
                }
            }
            followerVehTargets_[snap.ambId] = snap;
        }
    }

    void OnAmbPedPacket(const std::string& payload, ULONGLONG nowMs) {
        std::vector<std::string> fields;
        SplitChar(payload, '|', fields);
        if (fields.size() < 5) return;

        std::string senderId = fields[0];
        int pktEpoch = static_cast<int>(std::strtol(fields[1].c_str(), nullptr, 10));
        uint32_t pktSeq = static_cast<uint32_t>(std::strtoul(fields[2].c_str(), nullptr, 10));
        std::vector<std::string> items;
        SplitChar(fields[4], ';', items);

        std::lock_guard<std::mutex> lock(mu_);
        if (!sharedEnabled_ || isHost_ || (!hostId_.empty() && senderId != hostId_)) {
            return;
        }
        if (pktEpoch != epoch_) return;
        if (pktSeq != 0 && latestPedSeq_ != 0 &&
            pktSeq < latestPedSeq_ && (latestPedSeq_ - pktSeq) < 1000u) {
            return;
        }
        if (pktSeq > latestPedSeq_) latestPedSeq_ = pktSeq;
        for (const std::string& item : items) {
            if (item.empty()) continue;
            std::vector<std::string> cols;
            SplitChar(item, ',', cols);
            if (cols.size() < 12) continue;

            AmbPedSnapshot snap{};
            snap.ambId = static_cast<uint32_t>(std::strtoul(cols[0].c_str(), nullptr, 16));
            snap.model64 = std::strtoull(cols[1].c_str(), nullptr, 16);
            snap.x = static_cast<float>(std::strtod(cols[2].c_str(), nullptr));
            snap.y = static_cast<float>(std::strtod(cols[3].c_str(), nullptr));
            snap.z = static_cast<float>(std::strtod(cols[4].c_str(), nullptr));
            snap.hdg = static_cast<float>(std::strtod(cols[5].c_str(), nullptr));
            snap.vx = static_cast<float>(std::strtod(cols[6].c_str(), nullptr));
            snap.vy = static_cast<float>(std::strtod(cols[7].c_str(), nullptr));
            snap.vz = static_cast<float>(std::strtod(cols[8].c_str(), nullptr));
            snap.hp = static_cast<int32_t>(std::strtol(cols[9].c_str(), nullptr, 10));
            snap.flags = static_cast<uint32_t>(std::strtoul(cols[10].c_str(), nullptr, 10));
            snap.vehAmbId = static_cast<uint32_t>(std::strtoul(cols[11].c_str(), nullptr, 16));
            snap.seat = (cols.size() >= 13) ? static_cast<int32_t>(std::strtol(cols[12].c_str(), nullptr, 10)) : -99;
            auto prevTarget = followerPedTargets_.find(snap.ambId);
            if (cols.size() >= 14 && !cols[13].empty()) {
                if (cols[13] == "-") {
                    snap.outfitItems.clear();
                } else if (cols[13].rfind("b64:", 0) == 0) {
                    std::vector<uint64_t> decoded;
                    if (scarlett::syncb64::DecodeU64Pairs(cols[13].substr(4), decoded, 64)) {
                        snap.outfitItems = std::move(decoded);
                    }
                }
            } else if (prevTarget != followerPedTargets_.end()) {
                snap.outfitItems = prevTarget->second.outfitItems;
            }
            if (cols.size() >= 15 && !cols[14].empty()) {
                snap.scenario = static_cast<uint32_t>(std::strtoul(cols[14].c_str(), nullptr, 16));
            }
            snap.seq = pktSeq;
            snap.rxMs = nowMs;
            if (snap.ambId == 0 || snap.model64 == 0 ||
                !std::isfinite(snap.x) || !std::isfinite(snap.y) || !std::isfinite(snap.z)) {
                continue;
            }
            if (followerPedTargets_.count(snap.ambId) == 0 && followerPedTargets_.size() >= kMaxTrackedPeds * 2) {
                auto evictIt = followerPedTargets_.end();
                ULONGLONG oldestUnspawned = ULLONG_MAX;
                auto oldestAny = followerPedTargets_.end();
                ULONGLONG oldestAnyRx = ULLONG_MAX;
                for (auto it = followerPedTargets_.begin(); it != followerPedTargets_.end(); ++it) {
                    if (it->second.rxMs < oldestAnyRx) {
                        oldestAnyRx = it->second.rxMs;
                        oldestAny = it;
                    }
                    if (followerPeds_.count(it->first) == 0 && it->second.rxMs < oldestUnspawned) {
                        oldestUnspawned = it->second.rxMs;
                        evictIt = it;
                    }
                }
                if (evictIt == followerPedTargets_.end()) evictIt = oldestAny;
                if (evictIt != followerPedTargets_.end()) {
                    followerPedTargets_.erase(evictIt);
                    ++evictedTargets_;
                }
            }
            followerPedTargets_[snap.ambId] = snap;
        }
    }

    void OnAmbHitPacket(const std::string& payload) {
        std::vector<std::string> parts;
        SplitChar(payload, '|', parts);
        if (parts.size() < 5) return;

        IncomingAmbHit hit{};
        hit.attackerId = parts[0];
        hit.kind = (parts[1].empty()) ? 'P' : parts[1][0];
        hit.ambId = static_cast<uint32_t>(std::strtoul(parts[2].c_str(), nullptr, 16));
        hit.dmg = static_cast<int32_t>(std::strtol(parts[3].c_str(), nullptr, 10));
        hit.weaponOrPart = static_cast<uint32_t>(std::strtoul(parts[4].c_str(), nullptr, 16));
        hit.extraMask = (parts.size() >= 6) ? static_cast<uint32_t>(std::strtoul(parts[5].c_str(), nullptr, 10)) : 0;
        if (hit.ambId == 0) return;

        std::lock_guard<std::mutex> lock(mu_);
        if (incomingHits_.size() < 64) {
            incomingHits_.push_back(hit);
        }
    }

    void OnAmbClaimPacket(const std::string& payload, ULONGLONG nowMs) {
        std::vector<std::string> parts;
        SplitChar(payload, '|', parts);
        if (parts.size() < 2) return;
        uint32_t ambId = static_cast<uint32_t>(std::strtoul(parts[1].c_str(), nullptr, 16));
        if (ambId == 0) return;

        std::lock_guard<std::mutex> lock(mu_);
        incomingClaims_.push_back({ambId, nowMs});
    }

    bool IsManagedAmbientEntity(const scarlett::abi::NativeHandle& h) const {
        if (!h.IsValid()) return false;
        std::lock_guard<std::mutex> lock(mu_);
        for (const auto& kv : followerVehs_) {
            if (kv.second.handle == h) return true;
        }
        for (const auto& kv : followerPeds_) {
            if (kv.second.handle == h) return true;
        }
        for (const auto& f : fadingCleanup_) {
            if (f.handle == h) return true;
        }
        return false;
    }

    void CollectManagedEntityHandles(std::vector<scarlett::abi::NativeHandle>& outHandles) const {
        std::lock_guard<std::mutex> lock(mu_);
        for (const auto& kv : followerVehs_) {
            if (kv.second.handle.IsValid()) outHandles.push_back(kv.second.handle);
        }
        for (const auto& kv : followerPeds_) {
            if (kv.second.handle.IsValid()) outHandles.push_back(kv.second.handle);
        }
        for (const auto& f : fadingCleanup_) {
            if (f.handle.IsValid()) outHandles.push_back(f.handle);
        }
    }

    bool TryAdoptVehicleForPeer(
        uintptr_t base,
        uint64_t model64,
        float x,
        float y,
        float z,
        float maxDistMeters,
        scarlett::abi::NativeHandle& outHandle,
        uint32_t& outAmbId) {
        outHandle = scarlett::abi::NativeHandle{};
        outAmbId = 0;
        if (!base || model64 == 0) return false;
        std::lock_guard<std::mutex> lock(mu_);
        float bestDistSq = maxDistMeters * maxDistMeters;
        auto bestIt = followerVehs_.end();
        for (auto it = followerVehs_.begin(); it != followerVehs_.end(); ++it) {
            const FollowerVehClone& c = it->second;
            if (c.fadingOut || !c.handle.IsValid() || c.target.model64 != model64) continue;
            if (!scarlett::abi::DoesEntityExist(base, c.handle) ||
                scarlett::abi::GetEntityModel(base, c.handle) != model64) {
                continue;
            }
            scarlett::abi::Vec3 vp = scarlett::abi::GetEntityCoords(base, c.handle, true);
            float dx = vp.x - x;
            float dy = vp.y - y;
            float dz = vp.z - z;
            float dSq = dx * dx + dy * dy + dz * dz;
            if (dSq <= bestDistSq) {
                bestDistSq = dSq;
                bestIt = it;
            }
        }
        if (bestIt != followerVehs_.end()) {
            outHandle = bestIt->second.handle;
            outAmbId = bestIt->first;
            scarlett::abi::ResetEntityAlpha(base, outHandle);
            followerVehTargets_.erase(outAmbId);
            vehModelReqSince_.erase(outAmbId);
            followerVehs_.erase(bestIt);
            ++adoptedVehCount_;
            scarlett::trace::GlobalSyncTrace().Emit(
                "amb_veh", "adopt", "", model64, outAmbId, x, y, z,
                "src=fol dist=" + std::to_string(std::sqrt(bestDistSq)));
            return true;
        }

        // Also search host-tracked & recently claimed host vehicles so entering an ambient car
        // after shared TP never fails adoption on the Area Host and never spawns a duplicate!
        bestDistSq = maxDistMeters * maxDistMeters;
        int bestClaimedIdx = -1;
        for (size_t i = 0; i < claimedHostVehs_.size(); ++i) {
            const ClaimedHostVeh& ch = claimedHostVehs_[i];
            if (!ch.handle.IsValid() || ch.model64 != model64) continue;
            if (!scarlett::abi::DoesEntityExist(base, ch.handle) ||
                scarlett::abi::GetEntityModel(base, ch.handle) != model64) {
                continue;
            }
            scarlett::abi::Vec3 vp = scarlett::abi::GetEntityCoords(base, ch.handle, true);
            float dx = vp.x - x, dy = vp.y - y, dz = vp.z - z;
            float dSq = dx * dx + dy * dy + dz * dz;
            if (dSq <= bestDistSq) {
                bestDistSq = dSq;
                bestClaimedIdx = static_cast<int>(i);
            }
        }
        if (bestClaimedIdx >= 0) {
            ClaimedHostVeh ch = claimedHostVehs_[bestClaimedIdx];
            claimedHostVehs_.erase(claimedHostVehs_.begin() + bestClaimedIdx);
            outHandle = ch.handle;
            outAmbId = ch.ambId;
            if (outAmbId != 0) claimedAmbIds_[outAmbId] = GetTickCount64();
            ++adoptedVehCount_;
            scarlett::trace::GlobalSyncTrace().Emit(
                "amb_veh", "adopt", "", model64, outAmbId, x, y, z,
                "src=claimed_host dist=" + std::to_string(std::sqrt(bestDistSq)));
            return true;
        }

        bestDistSq = maxDistMeters * maxDistMeters;
        int bestHostIdx = -1;
        for (size_t i = 0; i < hostVehs_.size(); ++i) {
            const HostTrackedVeh& hv = hostVehs_[i];
            if (!hv.handle.IsValid() || hv.model64 != model64) continue;
            if (!scarlett::abi::DoesEntityExist(base, hv.handle) ||
                scarlett::abi::GetEntityModel(base, hv.handle) != model64) {
                continue;
            }
            scarlett::abi::Vec3 vp = scarlett::abi::GetEntityCoords(base, hv.handle, true);
            float dx = vp.x - x, dy = vp.y - y, dz = vp.z - z;
            float dSq = dx * dx + dy * dy + dz * dz;
            if (dSq <= bestDistSq) {
                bestDistSq = dSq;
                bestHostIdx = static_cast<int>(i);
            }
        }
        if (bestHostIdx >= 0) {
            HostTrackedVeh hv = hostVehs_[bestHostIdx];
            hostVehs_.erase(hostVehs_.begin() + bestHostIdx);
            outHandle = hv.handle;
            outAmbId = hv.ambId;
            if (outAmbId != 0) claimedAmbIds_[outAmbId] = GetTickCount64();
            ++adoptedVehCount_;
            scarlett::trace::GlobalSyncTrace().Emit(
                "amb_veh", "adopt", "", model64, outAmbId, x, y, z,
                "src=host dist=" + std::to_string(std::sqrt(bestDistSq)));
            return true;
        }

        return false;
    }

    void EvictDuplicateAmbientNear(
        uintptr_t base,
        uint64_t model64,
        float x,
        float y,
        float z,
        float radiusMeters,
        scarlett::abi::NativeHandle keepHandle,
        ULONGLONG nowMs) {
        if (!base || model64 == 0) return;
        std::lock_guard<std::mutex> lock(mu_);
        float maxSq = radiusMeters * radiusMeters;
        for (auto it = followerVehs_.begin(); it != followerVehs_.end();) {
            FollowerVehClone& c = it->second;
            if (c.target.model64 != model64 || c.handle == keepHandle) {
                ++it;
                continue;
            }
            float dx = c.target.x - x;
            float dy = c.target.y - y;
            float dz = c.target.z - z;
            bool matchPos = (dx * dx + dy * dy + dz * dz) <= maxSq;
            if (!matchPos && c.handle.IsValid() && scarlett::abi::DoesEntityExist(base, c.handle)) {
                scarlett::abi::Vec3 vp = scarlett::abi::GetEntityCoords(base, c.handle, true);
                float vdx = vp.x - x;
                float vdy = vp.y - y;
                float vdz = vp.z - z;
                matchPos = (vdx * vdx + vdy * vdy + vdz * vdz) <= maxSq;
            }
            if (!matchPos) {
                ++it;
                continue;
            }

            uint32_t ambId = it->first;
            followerVehTargets_.erase(ambId);
            vehModelReqSince_.erase(ambId);
            ++evictedDupCount_;
            scarlett::trace::GlobalSyncTrace().Emit(
                "amb_veh", "evict_dup", "", model64, ambId, x, y, z, "src=fol");

            if (c.handle.IsValid() && scarlett::abi::DoesEntityExist(base, c.handle)) {
                if (!HasAnySeatOccupant(base, c.handle)) {
                    scarlett::abi::SafeDeleteVehicle(base, c.handle);
                    it = followerVehs_.erase(it);
                    continue;
                }
                c.fadingOut = true;
                c.fadeOutStartMs = nowMs;
                ++it;
            } else {
                it = followerVehs_.erase(it);
            }
        }
        for (auto it = hostVehs_.begin(); it != hostVehs_.end();) {
            scarlett::abi::NativeHandle vh = it->handle;
            if (it->model64 != model64 || vh == keepHandle || !vh.IsValid() || !scarlett::abi::DoesEntityExist(base, vh)) {
                ++it;
                continue;
            }
            scarlett::abi::Vec3 vp = scarlett::abi::GetEntityCoords(base, vh, true);
            float vdx = vp.x - x, vdy = vp.y - y, vdz = vp.z - z;
            if ((vdx * vdx + vdy * vdy + vdz * vdz) <= maxSq && !HasAnySeatOccupant(base, vh)) {
                uint32_t ambId = it->ambId;
                scarlett::abi::SafeDeleteVehicle(base, vh);
                it = hostVehs_.erase(it);
                ++evictedDupCount_;
                scarlett::trace::GlobalSyncTrace().Emit(
                    "amb_veh", "evict_dup", "", model64, ambId, x, y, z, "src=host");
                continue;
            }
            ++it;
        }
    }

    void PollPendingSpawnsOnly(
        uintptr_t base,
        scarlett::abi::NativeHandle localPed,
        scarlett::abi::NativeHandle localVehicle,
        ULONGLONG nowMs,
        const std::vector<scarlett::abi::NativeHandle>& excludedHandles = {}) {
        if (!base || !localPed.IsValid()) return;
        std::lock_guard<std::mutex> lock(mu_);
        PollPendingSpawnUnlocked(base, localPed, localVehicle, excludedHandles, nowMs);
    }

    void FastTick(
        uintptr_t base,
        scarlett::abi::NativeHandle localPed,
        scarlett::abi::NativeHandle localVehicle,
        ULONGLONG nowMs,
        const std::string& selfId,
        std::vector<std::string>& outUdpPackets,
        const std::vector<scarlett::abi::NativeHandle>& excludedHandles = {}) {
        if (!base || !localPed.IsValid()) return;
        std::lock_guard<std::mutex> lock(mu_);

        PollPendingSpawnUnlocked(base, localPed, localVehicle, excludedHandles, nowMs);
        TickFollowerVehiclesFastUnlocked(base, localVehicle, nowMs, selfId, outUdpPackets);
        TickFollowerPedsFastUnlocked(base, localPed, nowMs);
    }

    void SlowTick(
        uintptr_t base,
        scarlett::abi::NativeHandle localPed,
        scarlett::abi::NativeHandle localVehicle,
        const scarlett::abi::Vec3& localPos,
        const scarlett::abi::Vec3& localVel,
        uint32_t localWeaponHash,
        const std::string& selfId,
        ULONGLONG nowMs,
        int32_t pedTaskTypeId,
        const std::vector<scarlett::abi::NativeHandle>& excludedHandles,
        std::vector<std::string>& outUdpPackets,
        std::vector<std::string>& outLogs,
        bool allowNewSpawns = true) {
        if (!base || !localPed.IsValid()) return;
        std::lock_guard<std::mutex> lock(mu_);
        lastLocalPos_ = localPos;
        lastLocalVel_ = localVel;

        // Process incoming ownership claims and mutual damage hits regardless of role.
        ApplyIncomingClaimsUnlocked(nowMs, outLogs);
        ApplyIncomingHitsUnlocked(base, localPed, outLogs);

        // Expire old claimed IDs (> 30 s), spawn failure cooldowns, and stale targets (> 3.5 s).
        for (auto it = claimedAmbIds_.begin(); it != claimedAmbIds_.end();) {
            if (scarlett::abi::ElapsedMs(nowMs, it->second) > 30000ULL) it = claimedAmbIds_.erase(it);
            else ++it;
        }
        for (auto it = claimedHostVehs_.begin(); it != claimedHostVehs_.end();) {
            if (scarlett::abi::ElapsedMs(nowMs, it->claimedMs) > 30000ULL ||
                !it->handle.IsValid() || !scarlett::abi::DoesEntityExist(base, it->handle)) {
                it = claimedHostVehs_.erase(it);
            } else {
                ++it;
            }
        }
        for (auto it = hostVehCustomCache_.begin(); it != hostVehCustomCache_.end();) {
            if (scarlett::abi::ElapsedMs(nowMs, it->second.sampledMs) > 30000ULL) it = hostVehCustomCache_.erase(it);
            else ++it;
        }
        for (auto it = failedVehSpawnUntil_.begin(); it != failedVehSpawnUntil_.end();) {
            if (nowMs >= it->second) it = failedVehSpawnUntil_.erase(it);
            else ++it;
        }
        for (auto it = failedPedSpawnUntil_.begin(); it != failedPedSpawnUntil_.end();) {
            if (nowMs >= it->second) it = failedPedSpawnUntil_.erase(it);
            else ++it;
        }

        ULONGLONG diagInterval = (followerCount_ > 0 || (!isHost_ && !hostId_.empty())) ? 10000ULL : 20000ULL;
        if (hasRoleYet_ && scarlett::abi::ElapsedMs(nowMs, lastDiagLogMs_) >= diagInterval) {
            lastDiagLogMs_ = nowMs;
            size_t folSiren = 0;
            for (const auto& kv : followerVehs_) {
                if ((kv.second.target.flags & 2u) != 0) ++folSiren;
            }
            float spd = std::hypot(localVel.x, localVel.y);
            char diagBuf[360];
            std::snprintf(
                diagBuf, sizeof(diagBuf),
                "AreaHost diag: role=%s host=%s ep=%d fol=%d pos=(%.0f,%.0f) spd=%.1f hostV=%zu hostP=%zu folV=%zu/%zu folP=%zu/%zu fade=%zu siren=%zu/%zu rej=%u/%u vSp=%u/%u/%u/%zu pSp=%u/%u/%u/%zu adopt=%u evict=%u clean=%u",
                isHost_ ? "HOST" : "FOLLOWER",
                hostId_.empty() ? "-" : hostId_.c_str(),
                epoch_,
                followerCount_,
                localPos.x,
                localPos.y,
                spd,
                hostVehs_.size(),
                hostPeds_.size(),
                followerVehs_.size(),
                followerVehTargets_.size(),
                followerPeds_.size(),
                followerPedTargets_.size(),
                fadingCleanup_.size(),
                lastHostSirenCount_,
                folSiren,
                rejVehModels_,
                rejPedModels_,
                vehSpawnOk_,
                vehSpawnTimeout_,
                vehSpawnMismatch_,
                vehModelReqSince_.size(),
                pedSpawnOk_,
                pedSpawnTimeout_,
                pedSpawnMismatch_,
                pedModelReqSince_.size(),
                adoptedVehCount_,
                evictedDupCount_,
                cleanDeletedCount_);
            outLogs.push_back(diagBuf);
        }

        if (!sharedEnabled_) return;

        bool suppressLocal = !isHost_ && !hostId_.empty() &&
                             scarlett::abi::ElapsedMs(nowMs, lastAreaHostMs_) < 5000ULL;

        if (isHost_ && followerCount_ > 0 && !selfId.empty()) {
            float spd = std::hypot(localVel.x, localVel.y);
            ULONGLONG sampleInterval = (spd > 4.0f) ? 65ULL : 95ULL;
            if (scarlett::abi::ElapsedMs(nowMs, lastHostSampleMs_) >= sampleInterval) {
                lastHostSampleMs_ = nowMs;
                HostSampleAndBroadcastUnlocked(
                    base, localPed, localVehicle, localPos, selfId, nowMs, excludedHandles, outUdpPackets);
            }
            return;
        }

        if (!suppressLocal) return;

        // Follower mode: periodically fade out excess native ambient entities, submit throttled spawns,
        // and probe follower hits on replicated entities.
        if (!loggedFirstAmbVeh_ && !followerVehs_.empty()) {
            loggedFirstAmbVeh_ = true;
            outLogs.push_back("AreaHost follower spawned first synced ambient vehicle");
        }
        if (!loggedFirstAmbPed_ && !followerPeds_.empty()) {
            loggedFirstAmbPed_ = true;
            outLogs.push_back("AreaHost follower spawned first synced ambient ped");
        }

        TickFadeCleanupsUnlocked(base, localVehicle, nowMs);
        if (scarlett::abi::ElapsedMs(nowMs, lastFollowerCleanupMs_) >= kCleanupPollIntervalMs) {
            lastFollowerCleanupMs_ = nowMs;
            EnqueueExcessLocalAmbientUnlocked(base, localPed, localVehicle, localPos, excludedHandles, nowMs);
        }

        SyncFollowerSpawnsAndDespawnsUnlocked(base, nowMs, pedTaskTypeId, allowNewSpawns);

        if (!selfId.empty() && scarlett::abi::ElapsedMs(nowMs, lastFollowerDamageProbeMs_) >= 200ULL) {
            lastFollowerDamageProbeMs_ = nowMs;
            ProbeFollowerHitsUnlocked(base, localPed, localVehicle, localWeaponHash, selfId, nowMs, outUdpPackets);
        }
    }

    void CleanupAll(uintptr_t base) {
        std::lock_guard<std::mutex> lock(mu_);
        if (base) {
            for (auto& kv : followerPeds_) {
                if (kv.second.handle.IsValid() && scarlett::abi::DoesEntityExist(base, kv.second.handle)) {
                    scarlett::abi::SafeDeletePed(base, kv.second.handle);
                }
            }
            for (auto& kv : followerVehs_) {
                if (kv.second.handle.IsValid() && scarlett::abi::DoesEntityExist(base, kv.second.handle)) {
                    scarlett::abi::SafeDeleteVehicle(base, kv.second.handle);
                }
            }
            for (auto& f : fadingCleanup_) {
                if (!f.handle.IsValid() || !scarlett::abi::DoesEntityExist(base, f.handle)) continue;
                if (f.isVehicle) scarlett::abi::SafeDeleteVehicle(base, f.handle);
                else scarlett::abi::SafeDeletePed(base, f.handle);
            }
        }
        followerPeds_.clear();
        followerVehs_.clear();
        followerPedTargets_.clear();
        followerVehTargets_.clear();
        fadingCleanup_.clear();
        hostVehs_.clear();
        hostPeds_.clear();
        claimedHostVehs_.clear();
        hostVehCustomCache_.clear();
        claimedAmbIds_.clear();
        failedVehSpawnUntil_.clear();
        failedPedSpawnUntil_.clear();
        vehModelReqSince_.clear();
        pedModelReqSince_.clear();
        incomingHits_.clear();
        incomingClaims_.clear();
        vehSpawn_ = PendingAmbSpawn{};
        pedSpawn_ = PendingAmbSpawn{};
        hasRoleYet_ = false;
        isHost_ = true;
        hostId_.clear();
        followerCount_ = 0;
        followerGraceUntilMs_ = 0;
        lastFadeDeleteMs_ = 0;
        loggedFirstAmbVeh_ = false;
        loggedFirstAmbPed_ = false;
        lastHostSirenCount_ = 0;
        hostSelectedDrivenIds_.clear();
        hostSelectedParkedIds_.clear();
        hostSelectedPedIds_.clear();
        lastHostFollowerCount_ = 0;
        rejVehModels_ = 0;
        rejPedModels_ = 0;
        lastUnseatMs_ = 0;
        latestVehSeq_ = 0;
        latestPedSeq_ = 0;
        consecutiveVehSpawns_ = 0;
        vehSpawnOk_ = 0;
        vehSpawnTimeout_ = 0;
        vehSpawnMismatch_ = 0;
        vehModelWaitDropped_ = 0;
        pedSpawnOk_ = 0;
        pedSpawnTimeout_ = 0;
        pedSpawnMismatch_ = 0;
        pedModelWaitDropped_ = 0;
        adoptedVehCount_ = 0;
        evictedDupCount_ = 0;
        evictedTargets_ = 0;
        cleanDeletedCount_ = 0;
    }

private:
    mutable std::mutex mu_;
    EntitySpawnRequestFn entitySpawnRequestFn_;
    EntityQuotaBackoffFn entityQuotaBackoffFn_;
    std::atomic<bool> entityRegistryActive_{false};
    bool sharedEnabled_ = true;
    bool hasRoleYet_ = false;
    bool isHost_ = true;
    std::string hostId_;
    int followerCount_ = 0;
    int epoch_ = 1;
    ULONGLONG lastAreaHostMs_ = 0;
    ULONGLONG followerGraceUntilMs_ = 0;
    ULONGLONG lastFadeDeleteMs_ = 0;
    bool loggedFirstAmbVeh_ = false;
    bool loggedFirstAmbPed_ = false;
    ULONGLONG lastHostSampleMs_ = 0;
    ULONGLONG lastHostExcessCleanupMs_ = 0;
    ULONGLONG lastFollowerCleanupMs_ = 0;
    ULONGLONG lastFollowerDamageProbeMs_ = 0;
    ULONGLONG lastVehSpawnSubmitMs_ = 0;
    ULONGLONG lastPedSpawnSubmitMs_ = 0;
    ULONGLONG lastDiagLogMs_ = 0;
    ULONGLONG lastUnseatMs_ = 0;
    size_t lastHostSirenCount_ = 0;
    int lastHostFollowerCount_ = 0;
    uint32_t rejVehModels_ = 0;
    uint32_t rejPedModels_ = 0;
    uint32_t nextAmbId_ = 0x1000u;
    uint32_t hostSeq_ = 0;
    uint32_t latestVehSeq_ = 0;
    uint32_t latestPedSeq_ = 0;
    uint32_t consecutiveVehSpawns_ = 0;
    uint32_t vehSpawnOk_ = 0;
    uint32_t vehSpawnTimeout_ = 0;
    uint32_t vehSpawnMismatch_ = 0;
    uint32_t vehModelWaitDropped_ = 0;
    uint32_t pedSpawnOk_ = 0;
    uint32_t pedSpawnTimeout_ = 0;
    uint32_t pedSpawnMismatch_ = 0;
    uint32_t pedModelWaitDropped_ = 0;
    uint32_t adoptedVehCount_ = 0;
    uint32_t evictedDupCount_ = 0;
    uint32_t evictedTargets_ = 0;
    uint32_t cleanDeletedCount_ = 0;

    std::vector<HostTrackedVeh> hostVehs_;
    std::vector<uint32_t> hostSelectedDrivenIds_;
    std::vector<uint32_t> hostSelectedParkedIds_;
    std::vector<uint32_t> hostSelectedPedIds_;
    std::vector<HostTrackedPed> hostPeds_;
    std::vector<ClaimedHostVeh> claimedHostVehs_;
    std::unordered_map<uint32_t, CachedHostVehCustom> hostVehCustomCache_;
    std::unordered_map<uint32_t, ULONGLONG> claimedAmbIds_;
    std::unordered_map<uint32_t, ULONGLONG> failedVehSpawnUntil_;
    std::unordered_map<uint32_t, ULONGLONG> failedPedSpawnUntil_;
    std::unordered_map<uint32_t, ULONGLONG> vehModelReqSince_;
    std::unordered_map<uint32_t, ULONGLONG> pedModelReqSince_;
    std::vector<IncomingAmbHit> incomingHits_;
    std::vector<std::pair<uint32_t, ULONGLONG>> incomingClaims_;

    std::unordered_map<uint32_t, AmbVehSnapshot> followerVehTargets_;
    std::unordered_map<uint32_t, AmbPedSnapshot> followerPedTargets_;
    std::unordered_map<uint32_t, FollowerVehClone> followerVehs_;
    std::unordered_map<uint32_t, FollowerPedClone> followerPeds_;
    std::deque<FadingCleanupEntity> fadingCleanup_;

    scarlett::abi::Vec3 lastLocalPos_{};
    scarlett::abi::Vec3 lastLocalVel_{};
    PendingAmbSpawn vehSpawn_{};
    PendingAmbSpawn pedSpawn_{};

    size_t CountActiveFollowerVehsUnlocked() const {
        size_t n = 0;
        for (const auto& kv : followerVehs_) {
            if (!kv.second.fadingOut) ++n;
        }
        return n;
    }

    size_t CountActiveFollowerPedsUnlocked() const {
        size_t n = 0;
        for (const auto& kv : followerPeds_) {
            if (!kv.second.fadingOut) ++n;
        }
        return n;
    }

    static void SplitChar(const std::string& s, char delim, std::vector<std::string>& out) {
        out.clear();
        size_t start = 0;
        while (start <= s.size()) {
            size_t sep = s.find(delim, start);
            if (sep == std::string::npos) {
                out.push_back(s.substr(start));
                break;
            }
            out.push_back(s.substr(start, sep - start));
            start = sep + 1;
        }
    }

    uint32_t GetOrAssignHostVehIdUnlocked(const scarlett::abi::NativeHandle& h, uint64_t model64, ULONGLONG nowMs) {
        for (auto& e : hostVehs_) {
            if (e.handle == h) {
                e.lastSeenMs = nowMs;
                return e.ambId;
            }
        }
        uint32_t id = nextAmbId_++;
        if (nextAmbId_ == 0) nextAmbId_ = 0x1000u;
        hostVehs_.push_back(HostTrackedVeh{id, h, model64, nowMs});
        return id;
    }

    uint32_t FindHostVehIdUnlocked(const scarlett::abi::NativeHandle& h) const {
        if (!h.IsValid()) return 0;
        for (const auto& e : hostVehs_) {
            if (e.handle == h) return e.ambId;
        }
        return 0;
    }

    uint32_t GetOrAssignHostPedIdUnlocked(const scarlett::abi::NativeHandle& h, uint64_t model64, ULONGLONG nowMs) {
        for (auto& e : hostPeds_) {
            if (e.handle == h) {
                e.lastSeenMs = nowMs;
                return e.ambId;
            }
        }
        uint32_t id = nextAmbId_++;
        if (nextAmbId_ == 0) nextAmbId_ = 0x1000u;
        hostPeds_.push_back(HostTrackedPed{id, h, model64, nowMs});
        return id;
    }

    bool IsTrackedFollowerEntityUnlocked(const scarlett::abi::NativeHandle& h) const {
        for (const auto& kv : followerVehs_) {
            if (kv.second.handle == h) return true;
        }
        for (const auto& kv : followerPeds_) {
            if (kv.second.handle == h) return true;
        }
        for (const auto& f : fadingCleanup_) {
            if (f.handle == h) return true;
        }
        return false;
    }

    void BeginFadeOutAllFollowerUnlocked(ULONGLONG nowMs) {
        for (auto& kv : followerVehs_) {
            if (!kv.second.fadingOut) {
                kv.second.fadingOut = true;
                kv.second.fadeOutStartMs = nowMs;
            }
        }
        for (auto& kv : followerPeds_) {
            if (!kv.second.fadingOut) {
                kv.second.fadingOut = true;
                kv.second.fadeOutStartMs = nowMs;
            }
        }
    }

    void EnqueueFadeOutCleanupUnlocked(const scarlett::abi::NativeHandle& h, bool isVehicle, ULONGLONG nowMs) {
        if (!h.IsValid() || fadingCleanup_.size() >= kMaxFadingCleanup) return;
        size_t kindCount = 0;
        for (const auto& f : fadingCleanup_) {
            if (f.handle == h) return;
            if (f.isVehicle == isVehicle) ++kindCount;
        }
        if (kindCount >= (isVehicle ? kMaxFadingVehCleanup : kMaxFadingPedCleanup)) return;
        fadingCleanup_.push_back(FadingCleanupEntity{h, isVehicle, nowMs});
    }

    static bool HasAnySeatOccupant(uintptr_t base, scarlett::abi::NativeHandle veh) {
        for (int32_t s = -1; s <= 3; ++s) {
            scarlett::abi::NativeHandle occ = scarlett::abi::GetPedInVehicleSeat(base, veh, s);
            if (occ.IsValid()) return true;
        }
        return false;
    }

    void TickFadeCleanupsUnlocked(uintptr_t base, scarlett::abi::NativeHandle localVehicle, ULONGLONG nowMs) {
        for (auto it = fadingCleanup_.begin(); it != fadingCleanup_.end();) {
            if (!it->handle.IsValid() || !scarlett::abi::DoesEntityExist(base, it->handle)) {
                it = fadingCleanup_.erase(it);
                continue;
            }
            if (it->isVehicle && localVehicle.IsValid() && it->handle == localVehicle) {
                scarlett::abi::ResetEntityAlpha(base, it->handle);
                it = fadingCleanup_.erase(it);
                continue;
            }
            if (it->isVehicle) {
                if (HasAnySeatOccupant(base, it->handle)) {
                    scarlett::abi::ResetEntityAlpha(base, it->handle);
                    it = fadingCleanup_.erase(it);
                    continue;
                }
            } else {
                if (scarlett::abi::IsPedInAnyVehicle(base, it->handle)) {
                    scarlett::abi::ResetEntityAlpha(base, it->handle);
                    it = fadingCleanup_.erase(it);
                    continue;
                }
            }
            ULONGLONG elapsed = scarlett::abi::ElapsedMs(nowMs, it->startMs);
            if (elapsed >= kFadeDurationMs) {
                if (scarlett::abi::ElapsedMs(nowMs, lastFadeDeleteMs_) < kFadeDeleteSpacingMs) {
                    ++it;
                    continue;
                }
                lastFadeDeleteMs_ = nowMs;
                scarlett::trace::GlobalSyncTrace().Emit(
                    it->isVehicle ? "amb_veh" : "amb_ped", "clean_del", "", 0ULL, 0u,
                    lastLocalPos_.x, lastLocalPos_.y, lastLocalPos_.z, "");
                if (it->isVehicle) scarlett::abi::SafeDeleteVehicle(base, it->handle);
                else scarlett::abi::SafeDeletePed(base, it->handle);
                ++cleanDeletedCount_;
                it = fadingCleanup_.erase(it);
                continue;
            }
            int32_t alpha = 255 - static_cast<int32_t>((elapsed * 223ULL) / kFadeDurationMs);
            if (alpha < 32) alpha = 32;
            scarlett::abi::SetEntityAlpha(base, it->handle, alpha, false);
            ++it;
        }
    }

    void HostSampleAndBroadcastUnlocked(
        uintptr_t base,
        scarlett::abi::NativeHandle localPed,
        scarlett::abi::NativeHandle localVehicle,
        const scarlett::abi::Vec3& localPos,
        const std::string& selfId,
        ULONGLONG nowMs,
        const std::vector<scarlett::abi::NativeHandle>& excludedHandles,
        std::vector<std::string>& outUdpPackets) {
        const bool registryMode = entityRegistryActive_.load(std::memory_order_acquire);
        // If host entered a previously ambient vehicle, immediately claim & hand off so follower stops cloning it.
        if (!registryMode && localVehicle.IsValid()) {
            uint32_t takeoverId = FindHostVehIdUnlocked(localVehicle);
            if (takeoverId != 0) {
                for (auto it = hostVehs_.begin(); it != hostVehs_.end(); ++it) {
                    if (it->ambId == takeoverId) {
                        uint64_t mdl = it->model64;
                        hostVehs_.erase(it);
                        claimedAmbIds_[takeoverId] = nowMs;
                        char claimPkt[64];
                        std::snprintf(claimPkt, sizeof(claimPkt), "AMB_CLAIM:%s|%x", selfId.c_str(), takeoverId);
                        outUdpPackets.push_back(claimPkt);
                        scarlett::trace::GlobalSyncTrace().Emit(
                            "amb_veh", "host_takeover", selfId, mdl, takeoverId,
                            localPos.x, localPos.y, localPos.z, "");
                        break;
                    }
                }
            }
        }

        // Prune host tables that haven't been observed for 5 s.
        for (auto it = hostVehs_.begin(); it != hostVehs_.end();) {
            if (!it->handle.IsValid() || scarlett::abi::ElapsedMs(nowMs, it->lastSeenMs) > 5000ULL ||
                !scarlett::abi::DoesEntityExist(base, it->handle)) {
                it = hostVehs_.erase(it);
            } else {
                ++it;
            }
        }
        for (auto it = hostPeds_.begin(); it != hostPeds_.end();) {
            if (!it->handle.IsValid() || scarlett::abi::ElapsedMs(nowMs, it->lastSeenMs) > 5000ULL ||
                !scarlett::abi::DoesEntityExist(base, it->handle)) {
                it = hostPeds_.erase(it);
            } else {
                ++it;
            }
        }

        float hostSpd = std::hypot(lastLocalVel_.x, lastLocalVel_.y);
        float velDirX = (hostSpd > 0.1f) ? (lastLocalVel_.x / hostSpd) : 0.0f;
        float velDirY = (hostSpd > 0.1f) ? (lastLocalVel_.y / hostSpd) : 0.0f;
        scarlett::abi::Vec3 vehQueryPos = localPos;
        float vehQueryRadius = 150.0f;
        if (hostSpd > 8.0f) {
            float ahead = (std::min)(90.0f, hostSpd * 2.2f);
            vehQueryPos.x += velDirX * ahead;
            vehQueryPos.y += velDirY * ahead;
            vehQueryRadius = 200.0f;
        }

        scarlett::abi::NativeHandle rawVehs[96]{};
        int vehCount = scarlett::abi::EnumNearbyVehicles(base, vehQueryPos, vehQueryRadius, rawVehs, 96);

        struct VehCandidate {
            scarlett::abi::NativeHandle h;
            uint32_t ambId = 0;
            uint64_t model64 = 0;
            float score = 0.0f;
            scarlett::abi::Vec3 pos{};
            scarlett::abi::Vec3 vel{};
            scarlett::abi::Vec3 rot{};
            float hdg = 0.0f;
            uint32_t flags = 0;
            uint32_t preset = 0;
            uint32_t trailerAmbId = 0;
            uint32_t truckAmbId = 0;
            bool driven = false;
            bool isTrailer = false;
            bool sendLook = false;
            int32_t engHp = 1000;
            int32_t bodyHp = 1000;
            uint8_t tyreMask = 0;
            std::vector<uint32_t> customItems;
        };
        std::vector<VehCandidate> vehCands;
        vehCands.reserve(64);
        const bool forceLook = (followerCount_ != lastHostFollowerCount_);
        lastHostFollowerCount_ = followerCount_;

        auto isClaimedHostVeh = [&](const scarlett::abi::NativeHandle& vh, uint64_t mdl, const scarlett::abi::Vec3& vpos) {
            for (const ClaimedHostVeh& ch : claimedHostVehs_) {
                if (ch.handle == vh) return true;
                if (ch.model64 == mdl && ch.handle.IsValid() && scarlett::abi::DoesEntityExist(base, ch.handle)) {
                    scarlett::abi::Vec3 cp = scarlett::abi::GetEntityCoords(base, ch.handle, true);
                    float dx = cp.x - vpos.x, dy = cp.y - vpos.y, dz = cp.z - vpos.z;
                    if ((dx * dx + dy * dy + dz * dz) <= 9.0f) return true;
                }
            }
            for (const scarlett::abi::NativeHandle& ex : excludedHandles) {
                if (!ex.IsValid() || ex == vh || !scarlett::abi::DoesEntityExist(base, ex)) continue;
                if (scarlett::abi::GetEntityModel(base, ex) == mdl) {
                    scarlett::abi::Vec3 ep = scarlett::abi::GetEntityCoords(base, ex, true);
                    float dx = ep.x - vpos.x, dy = ep.y - vpos.y, dz = ep.z - vpos.z;
                    if ((dx * dx + dy * dy + dz * dz) <= 9.0f) return true;
                }
            }
            return false;
        };

        for (int i = 0; i < vehCount; ++i) {
            scarlett::abi::NativeHandle vh = rawVehs[i];
            if (!vh.IsValid() || vh == localVehicle || ContainsHandle(excludedHandles, vh) ||
                IsTrackedFollowerEntityUnlocked(vh) || !scarlett::abi::DoesEntityExist(base, vh)) {
                continue;
            }
            scarlett::abi::NativeHandle drv = scarlett::abi::GetPedInVehicleSeat(base, vh, -1);
            if (drv.IsValid() && scarlett::abi::IsPedAPlayer(base, drv)) continue;

            uint64_t model = scarlett::abi::GetEntityModel(base, vh);
            if (model == 0) continue;

            scarlett::abi::Vec3 vPos = scarlett::abi::GetEntityCoords(base, vh, true);
            if (isClaimedHostVeh(vh, model, vPos)) continue;

            uint32_t ambId = GetOrAssignHostVehIdUnlocked(vh, model, nowMs);
            if (claimedAmbIds_.count(ambId) != 0) continue;

            VehCandidate c{};
            c.h = vh;
            c.ambId = ambId;
            c.model64 = model;
            c.pos = vPos;
            c.vel = scarlett::abi::GetEntityVelocity(base, vh);
            c.rot = scarlett::abi::GetEntityRotation(base, vh, 2);
            c.hdg = scarlett::abi::GetEntityHeading(base, vh);
            bool engOn = scarlett::abi::GetIsVehicleEngineRunning(base, vh);
            bool sirenOn = scarlett::abi::IsVehicleSirenOn(base, vh);
            bool dead = scarlett::abi::IsEntityDead(base, vh);
            c.flags = (engOn ? 1u : 0u) | (sirenOn ? 2u : 0u) | (drv.IsValid() ? 4u : 0u) | (dead ? 8u : 0u);
            bool moving = (c.vel.x * c.vel.x + c.vel.y * c.vel.y) > 1.0f;
            c.driven = sirenOn || drv.IsValid() || moving;
            c.engHp = static_cast<int32_t>(scarlett::abi::GetVehicleEngineHealth(base, vh));
            c.bodyHp = static_cast<int32_t>(scarlett::abi::GetVehicleBodyHealth(base, vh));
            uint8_t tMask = 0;
            for (int32_t w = 0; w < 8; ++w) {
                if (scarlett::abi::IsVehicleTyreBurst(base, vh, w, false)) {
                    tMask |= static_cast<uint8_t>(1u << w);
                }
            }
            c.tyreMask = tMask;

            bool customRefreshed = false;
            auto itCus = hostVehCustomCache_.find(ambId);
            if (itCus == hostVehCustomCache_.end() ||
                scarlett::abi::ElapsedMs(nowMs, itCus->second.sampledMs) >= 5000ULL) {
                uint32_t cBuf[200]{};
                size_t cCnt = 0;
                scarlett::abi::ReadVehicleCustomItemsSeh(base, vh, cBuf, 200, cCnt);
                CachedHostVehCustom entry{};
                entry.sampledMs = nowMs;
                for (size_t k = 0; k < cCnt; ++k) entry.items.push_back(cBuf[k]);
                hostVehCustomCache_[ambId] = entry;
                c.customItems = std::move(entry.items);
                customRefreshed = true;
            } else {
                c.customItems = itCus->second.items;
            }
            uint32_t vehPreset = 0;
            scarlett::abi::ReadVehiclePresetSeh(base, vh, vehPreset);
            c.preset = vehPreset;
            uint32_t trailerAmbId = 0;
            scarlett::abi::NativeHandle trailerHandle{};
            if (scarlett::abi::GetVehicleTrailerVehicle(base, vh, trailerHandle) &&
                trailerHandle.IsValid() && trailerHandle != localVehicle &&
                !ContainsHandle(excludedHandles, trailerHandle) &&
                !IsTrackedFollowerEntityUnlocked(trailerHandle) &&
                scarlett::abi::DoesEntityExist(base, trailerHandle)) {
                uint64_t trailerModel = scarlett::abi::GetEntityModel(base, trailerHandle);
                if (trailerModel != 0) {
                    trailerAmbId = GetOrAssignHostVehIdUnlocked(trailerHandle, trailerModel, nowMs);
                }
            }
            c.trailerAmbId = trailerAmbId;
            if (customRefreshed && (sirenOn || c.customItems.size() >= 12)) {
                char customExtra[128];
                std::snprintf(
                    customExtra,
                    sizeof(customExtra),
                    "custom=%zu siren=%d preset=0x%X",
                    c.customItems.size(),
                    sirenOn ? 1 : 0,
                    c.preset);
                scarlett::trace::GlobalSyncTrace().Emit(
                    "amb_veh", "host_sample", selfId, c.model64, ambId,
                    c.pos.x, c.pos.y, c.pos.z, customExtra);
            }

            float dx = c.pos.x - vehQueryPos.x;
            float dy = c.pos.y - vehQueryPos.y;
            float dz = c.pos.z - vehQueryPos.z;
            float distSq = dx * dx + dy * dy + dz * dz;
            if (hostSpd > 6.0f) {
                float along = (c.pos.x - localPos.x) * velDirX + (c.pos.y - localPos.y) * velDirY;
                if (along > 5.0f) distSq *= 0.55f;
                else if (along < -25.0f) distSq *= 3.5f;
            }
            bool hasDrv = drv.IsValid();
            float pdx = c.pos.x - localPos.x;
            float pdy = c.pos.y - localPos.y;
            float localDistSq = pdx * pdx + pdy * pdy;
            // Prioritize active police/siren & moving/driver traffic, while preserving nearby parked cars <= 55m.
            c.score = sirenOn ? (distSq * 0.02f)
                              : ((hasDrv || moving)
                                     ? (distSq * 0.20f)
                                     : (localDistSq < 3025.0f ? (distSq * 0.90f) : (distSq * 2.0f)));
            ULONGLONG lastLookSent = 0;
            for (const HostTrackedVeh& hv : hostVehs_) {
                if (hv.ambId == ambId) {
                    lastLookSent = hv.lastLookSentMs;
                    break;
                }
            }
            c.sendLook = forceLook || customRefreshed ||
                         lastLookSent == 0 ||
                         (nowMs >= lastLookSent && (nowMs - lastLookSent) >= 5000ULL);
            vehCands.push_back(std::move(c));
        }

        // A trailer is a separate vehicle and may sit outside the spatial list that
        // produced the tractors above. Add it explicitly so the pair travels together.
        std::vector<VehCandidate> extraTrailers;
        for (const VehCandidate& truck : vehCands) {
            if (truck.trailerAmbId == 0) continue;
            bool present = false;
            for (const VehCandidate& c : vehCands) {
                if (c.ambId == truck.trailerAmbId) { present = true; break; }
            }
            if (present) continue;
            const HostTrackedVeh* hv = nullptr;
            for (const HostTrackedVeh& h : hostVehs_) {
                if (h.ambId == truck.trailerAmbId) { hv = &h; break; }
            }
            if (!hv || !hv->handle.IsValid() || !scarlett::abi::DoesEntityExist(base, hv->handle)) continue;
            VehCandidate tc{};
            tc.h = hv->handle;
            tc.ambId = hv->ambId;
            tc.model64 = hv->model64;
            tc.pos = scarlett::abi::GetEntityCoords(base, hv->handle, true);
            tc.vel = scarlett::abi::GetEntityVelocity(base, hv->handle);
            tc.rot = scarlett::abi::GetEntityRotation(base, hv->handle, 2);
            tc.hdg = scarlett::abi::GetEntityHeading(base, hv->handle);
            scarlett::abi::NativeHandle drv = scarlett::abi::GetPedInVehicleSeat(base, hv->handle, -1);
            bool engOn = scarlett::abi::GetIsVehicleEngineRunning(base, hv->handle);
            bool sirenOn = scarlett::abi::IsVehicleSirenOn(base, hv->handle);
            bool dead = scarlett::abi::IsEntityDead(base, hv->handle);
            tc.flags = (engOn ? 1u : 0u) | (sirenOn ? 2u : 0u) | (drv.IsValid() ? 4u : 0u) | (dead ? 8u : 0u);
            tc.engHp = static_cast<int32_t>(scarlett::abi::GetVehicleEngineHealth(base, hv->handle));
            tc.bodyHp = static_cast<int32_t>(scarlett::abi::GetVehicleBodyHealth(base, hv->handle));
            tc.driven = true;
            tc.isTrailer = true;
            tc.truckAmbId = truck.ambId;
            float dx = tc.pos.x - vehQueryPos.x;
            float dy = tc.pos.y - vehQueryPos.y;
            float dz = tc.pos.z - vehQueryPos.z;
            tc.score = (dx * dx + dy * dy + dz * dz) * 0.20f;
            uint32_t cBuf[200]{};
            size_t cCnt = 0;
            if (scarlett::abi::ReadVehicleCustomItemsSeh(base, hv->handle, cBuf, 200, cCnt)) {
                for (size_t k = 0; k < cCnt; ++k) tc.customItems.push_back(cBuf[k]);
            }
            scarlett::abi::ReadVehiclePresetSeh(base, hv->handle, tc.preset);
            ULONGLONG lastLook = 0;
            for (const HostTrackedVeh& h : hostVehs_) {
                if (h.ambId == tc.ambId) { lastLook = h.lastLookSentMs; break; }
            }
            tc.sendLook = forceLook || lastLook == 0 ||
                          (nowMs >= lastLook && (nowMs - lastLook) >= 5000ULL);
            extraTrailers.push_back(std::move(tc));
        }
        for (VehCandidate& tc : extraTrailers) vehCands.push_back(std::move(tc));

        for (VehCandidate& truck : vehCands) {
            if (truck.trailerAmbId == 0) continue;
            for (VehCandidate& trailer : vehCands) {
                if (trailer.ambId != truck.trailerAmbId) continue;
                trailer.truckAmbId = truck.ambId;
                trailer.isTrailer = true;
                trailer.driven = true;
                break;
            }
        }

        std::sort(vehCands.begin(), vehCands.end(), [](const VehCandidate& a, const VehCandidate& b) {
            return a.score < b.score;
        });
        std::unordered_map<uint32_t, size_t> vehIndexById;
        vehIndexById.reserve(vehCands.size() * 2 + 1);
        for (size_t i = 0; i < vehCands.size(); ++i) vehIndexById[vehCands[i].ambId] = i;

        std::vector<uint8_t> vehUsed(vehCands.size(), 0);
        std::vector<size_t> vehSelected;
        vehSelected.reserve(kMaxTrackedVehs);
        size_t selectedDriven = 0;
        size_t selectedParked = 0;
        auto selectVeh = [&](size_t idx, bool force) -> bool {
            if (idx >= vehCands.size() || vehUsed[idx]) return false;
            bool driven = vehCands[idx].driven;
            if (!force) {
                if (driven && selectedDriven >= kMaxDrivenVehs) return false;
                if (!driven && selectedParked >= kMaxParkedVehs) return false;
            }
            vehUsed[idx] = 1;
            vehSelected.push_back(idx);
            if (driven) ++selectedDriven;
            else ++selectedParked;
            return true;
        };
        for (size_t i = 0; i < vehCands.size(); ++i) selectVeh(i, false);

        // A truck and its trailer must travel together. If the trailer missed the
        // 24-car window, replace the least important selected car with it.
        for (size_t si = 0; si < vehSelected.size(); ++si) {
            uint32_t trailerId = vehCands[vehSelected[si]].trailerAmbId;
            if (trailerId == 0) continue;
            auto itTrailer = vehIndexById.find(trailerId);
            if (itTrailer == vehIndexById.end() || vehUsed[itTrailer->second]) continue;
            if (vehSelected.size() >= kMaxTrackedVehs) {
                int victimPos = -1;
                for (int k = static_cast<int>(vehSelected.size()) - 1; k >= 0; --k) {
                    const VehCandidate& vc = vehCands[vehSelected[k]];
                    if (vc.isTrailer || vc.trailerAmbId != 0) continue;
                    if (!vc.driven) { victimPos = k; break; }
                }
                if (victimPos < 0) {
                    for (int k = static_cast<int>(vehSelected.size()) - 1; k >= 0; --k) {
                        const VehCandidate& vc = vehCands[vehSelected[k]];
                        if (vc.isTrailer || vc.trailerAmbId != 0) continue;
                        victimPos = k;
                        break;
                    }
                }
                if (victimPos < 0) continue;
                size_t victimIdx = vehSelected[victimPos];
                vehUsed[victimIdx] = 0;
                if (vehCands[victimIdx].driven) --selectedDriven;
                else --selectedParked;
                vehSelected.erase(vehSelected.begin() + victimPos);
            }
            selectVeh(itTrailer->second, true);
        }

        std::vector<VehCandidate> selectedCandidates;
        selectedCandidates.reserve(vehSelected.size());
        for (size_t idx : vehSelected) selectedCandidates.push_back(std::move(vehCands[idx]));
        vehCands.swap(selectedCandidates);
        hostSelectedDrivenIds_.clear();
        hostSelectedParkedIds_.clear();
        for (const VehCandidate& vc : vehCands) {
            if (vc.driven) hostSelectedDrivenIds_.push_back(vc.ambId);
            else hostSelectedParkedIds_.push_back(vc.ambId);
            for (HostTrackedVeh& hv : hostVehs_) {
                if (hv.ambId == vc.ambId) {
                    hv.lastSampledMs = nowMs;
                    if (vc.sendLook) hv.lastLookSentMs = nowMs;
                    break;
                }
            }
        }
        lastHostSirenCount_ = 0;
        for (const auto& vc : vehCands) {
            if ((vc.flags & 2u) != 0) ++lastHostSirenCount_;
        }

        std::vector<std::string> vehItemStrings;
        vehItemStrings.reserve(vehCands.size());
        for (const VehCandidate& v : vehCands) {
            char entry[224];
            std::snprintf(entry, sizeof(entry),
                "%x,%llx,%.1f,%.1f,%.1f,%.2f,%.1f,%.1f,%.1f,%.2f,%.2f,%u,%d,%d,%u",
                v.ambId,
                static_cast<unsigned long long>(v.model64),
                v.pos.x, v.pos.y, v.pos.z,
                v.hdg,
                v.vel.x, v.vel.y, v.vel.z,
                v.rot.x, v.rot.y,
                v.flags,
                v.engHp, v.bodyHp,
                static_cast<unsigned int>(v.tyreMask));
            std::string item(entry);
            item.push_back(',');
            if (v.sendLook) {
                if (v.customItems.empty()) {
                    item.push_back('-');
                } else {
                    item.append("b64:");
                    item.append(scarlett::syncb64::EncodeU32(v.customItems));
                }
            }
            item.push_back(',');
            char presetHex[16];
            std::snprintf(presetHex, sizeof(presetHex), "%x", v.preset);
            item.append(presetHex);
            item.push_back(',');
            char trailerHex[16];
            std::snprintf(trailerHex, sizeof(trailerHex), "%x", v.trailerAmbId);
            item.append(trailerHex);
            item.push_back(',');
            char truckHex[16];
            std::snprintf(truckHex, sizeof(truckHex), "%x", v.truckAmbId);
            item.append(truckHex);
            vehItemStrings.push_back(std::move(item));
        }
        if (registryMode) {
            if (entitySpawnRequestFn_) {
                for (const VehCandidate& v : vehCands) {
                    if (!v.h.IsValid()) continue;
                    entitySpawnRequestFn_(
                        true, v.model64, v.pos.x, v.pos.y, v.pos.z, v.hdg,
                        static_cast<int32_t>(scarlett::abi::GetEntityHealth(base, v.h)), v.h, nowMs);
                }
            }
        } else {
        ++hostSeq_;
        constexpr size_t kMaxAmbVehPacketChars = 1300;
        size_t off = 0;
        while (off < vehItemStrings.size()) {
            size_t end = off;
            size_t used = 96; // header reserve
            while (end < vehItemStrings.size() && (end - off) < 4) {
                size_t add = vehItemStrings[end].size() + (end > off ? 1 : 0);
                if (end > off && used + add > kMaxAmbVehPacketChars) break;
                used += add;
                ++end;
            }
            if (end == off) end = off + 1;
            std::string pkt;
            pkt.reserve(used + 32);
            char hdr[96];
            std::snprintf(hdr, sizeof(hdr), "AMB_VEH:%s|%d|%u|%zu|",
                selfId.c_str(), epoch_, hostSeq_, end - off);
            pkt.append(hdr);
            for (size_t i = off; i < end; ++i) {
                if (i > off) pkt.push_back(';');
                pkt.append(vehItemStrings[i]);
            }
            outUdpPackets.push_back(std::move(pkt));
            off = end;
        }
        }

        // First sample occupants of tracked ambient vehicles and nearby on-foot peds,
        // reserving a guaranteed quota for sidewalk/cop/on-foot NPCs so drivers don't starve them.
        struct PedCandidate {
            uint32_t ambId = 0;
            uint64_t model64 = 0;
            scarlett::abi::NativeHandle handle{};
            float score = 0.0f;
            scarlett::abi::Vec3 pos{};
            scarlett::abi::Vec3 vel{};
            float hdg = 0.0f;
            int32_t hp = 200;
            uint32_t flags = 0;
            uint32_t vehAmbId = 0;
            int32_t seat = -99;
            std::vector<uint64_t> outfitItems;
            bool sendOutfit = false;
            uint32_t scenario = 0;
        };
        std::vector<PedCandidate> vehOccPeds;
        std::vector<PedCandidate> onFootPeds;
        vehOccPeds.reserve(24);
        onFootPeds.reserve(24);
        std::unordered_set<uint64_t> addedPedKeys;
        auto makePedKey = [](const scarlett::abi::NativeHandle& h) -> uint64_t {
            return h.lo ^ (h.hi * 0x9e3779b97f4a7c15ULL);
        };

        auto appendPedCandidate = [&](
            scarlett::abi::NativeHandle ph,
            uint32_t vehAmbId,
            int32_t seat,
            bool vehHasSiren) {
            if (!ph.IsValid() || ph == localPed || ContainsHandle(excludedHandles, ph) ||
                IsTrackedFollowerEntityUnlocked(ph) || !scarlett::abi::DoesEntityExist(base, ph) ||
                scarlett::abi::IsPedAPlayer(base, ph)) {
                return;
            }
            // EntityRegistry does not support child peds attached to vehicles yet.
            // Occupants are represented by the vehicle snapshot/seats; never send them
            // as standalone kind=Ped requests.
            if (scarlett::abi::IsPedInAnyVehicle(base, ph)) return;
            uint64_t key = makePedKey(ph);
            if (addedPedKeys.count(key) != 0) return;

            uint64_t model = scarlett::abi::GetEntityModel(base, ph);
            if (model == 0 || model == kProtagonistJasonModel64 || model == kProtagonistLuciaModel64 ||
                !scarlett::abi::IsModelInCdImage64(base, model) ||
                !scarlett::abi::IsModelAPed64(base, model)) {
                return;
            }
            if (!scarlett::abi::IsPedHuman(base, ph)) return;
            if (scarlett::abi::IsEntityDead(base, ph) || scarlett::abi::IsPedDeadOrDying(base, ph)) return;

            bool inVeh = (vehAmbId != 0);
            if (!inVeh && scarlett::abi::IsPedInAnyVehicle(base, ph)) {
                scarlett::abi::NativeHandle pv = scarlett::abi::GetVehiclePedIsIn(base, ph);
                if (pv.IsValid() && (pv == localVehicle || ContainsHandle(excludedHandles, pv))) {
                    return;
                }
                uint32_t foundVehId = FindHostVehIdUnlocked(pv);
                if (foundVehId != 0) {
                    vehAmbId = foundVehId;
                    seat = scarlett::abi::GetSeatPedIsUsing(base, ph);
                    inVeh = true;
                }
            }

            uint32_t ambId = GetOrAssignHostPedIdUnlocked(ph, model, nowMs);
            PedCandidate p{};
            p.ambId = ambId;
            p.model64 = model;
            p.handle = ph;
            p.pos = scarlett::abi::GetEntityCoords(base, ph, false);
            if (!std::isfinite(p.pos.x) || !std::isfinite(p.pos.y) || !std::isfinite(p.pos.z)) return;
            if (p.pos.z < -0.5f) return;
            if (p.pos.z < localPos.z - 2.0f && std::fabs(p.pos.z - localPos.z) > 4.0f) return;
            p.vel = scarlett::abi::GetEntityVelocity(base, ph);
            p.hdg = scarlett::abi::GetEntityHeading(base, ph);
            p.hp = scarlett::abi::GetEntityHealth(base, ph);
            bool dead = (p.hp <= 0) || scarlett::abi::IsPedDeadOrDying(base, ph);
            p.vehAmbId = vehAmbId;
            p.seat = seat;
            bool shooting = !dead && scarlett::abi::IsPedShooting(base, ph);
            uint32_t relGrp = scarlett::abi::GetPedRelationshipGroupHash(base, ph);
            bool isCop = (relGrp == scarlett::abi::JoaatLower("COP")) || vehHasSiren;
            p.flags = (dead ? 1u : 0u) | (inVeh ? 2u : 0u) | (isCop ? 4u : 0u) | (shooting ? 8u : 0u);

            float dx = p.pos.x - localPos.x;
            float dy = p.pos.y - localPos.y;
            float dz = p.pos.z - localPos.z;
            float distSq = dx * dx + dy * dy + dz * dz;
            if (inVeh) {
                p.score = distSq * (vehHasSiren ? 0.05f : 1.0f);
                vehOccPeds.push_back(p);
            } else {
                if (hostSpd > 6.0f) {
                    float along = dx * velDirX + dy * velDirY;
                    if (along > 5.0f) distSq *= 0.55f;
                    else if (along < -25.0f) distSq *= 3.5f;
                }
                p.score = (shooting || isCop) ? (distSq * 0.25f) : distSq;
                onFootPeds.push_back(p);
            }
            addedPedKeys.insert(key);
        };

        for (const VehCandidate& vc : vehCands) {
            bool vehHasSiren = (vc.flags & 2u) != 0;
            for (int32_t s = -1; s <= 3; ++s) {
                scarlett::abi::NativeHandle occ = scarlett::abi::GetPedInVehicleSeat(base, vc.h, s);
                if (occ.IsValid()) {
                    appendPedCandidate(occ, vc.ambId, s, vehHasSiren);
                }
            }
        }

        scarlett::abi::Vec3 pedQueryPos = localPos;
        float pedQueryRadius = 105.0f;
        if (hostSpd > 6.0f) {
            float ahead = (std::min)(35.0f, hostSpd * 1.2f);
            pedQueryPos.x += velDirX * ahead;
            pedQueryPos.y += velDirY * ahead;
            pedQueryRadius = 120.0f;
        }
        scarlett::abi::NativeHandle rawPeds[96]{};
        int pedCount = scarlett::abi::EnumNearbyPeds(base, pedQueryPos, pedQueryRadius, rawPeds, 96);
        for (int i = 0; i < pedCount; ++i) {
            appendPedCandidate(rawPeds[i], 0, -99, false);
        }

        auto byScore = [](const PedCandidate& a, const PedCandidate& b) { return a.score < b.score; };
        std::sort(vehOccPeds.begin(), vehOccPeds.end(), byScore);
        std::sort(onFootPeds.begin(), onFootPeds.end(), byScore);

        std::vector<PedCandidate> pedCands;
        pedCands.reserve(kMaxTrackedPeds);
        std::unordered_set<uint32_t> pedChosen;
        auto addPedCandidate = [&](const PedCandidate& p) -> bool {
            if (pedCands.size() >= kMaxTrackedPeds || pedChosen.count(p.ambId) != 0) return false;
            pedChosen.insert(p.ambId);
            pedCands.push_back(p);
            return true;
        };
        size_t onFootCount = 0;
        for (const PedCandidate& p : pedCands) {
            if (p.vehAmbId == 0) ++onFootCount;
        }
        for (const PedCandidate& p : onFootPeds) {
            if (onFootCount >= kMaxOnFootPedReserved || pedCands.size() >= kMaxTrackedPeds) break;
            if (addPedCandidate(p) && p.vehAmbId == 0) ++onFootCount;
        }
        for (const PedCandidate& p : vehOccPeds) {
            if (pedCands.size() >= kMaxTrackedPeds) break;
            addPedCandidate(p);
        }
        for (const PedCandidate& p : onFootPeds) {
            if (pedCands.size() >= kMaxTrackedPeds) break;
            addPedCandidate(p);
        }
        for (const PedCandidate& p : vehOccPeds) {
            if (pedCands.size() >= kMaxTrackedPeds) break;
            addPedCandidate(p);
        }

        hostSelectedPedIds_.clear();
        for (PedCandidate& p : pedCands) {
            hostSelectedPedIds_.push_back(p.ambId);
            if ((p.flags & 1u) != 0) continue;
            HostTrackedPed* hp = nullptr;
            for (HostTrackedPed& h : hostPeds_) {
                if (h.ambId == p.ambId) { hp = &h; break; }
            }
            if (!hp || !hp->handle.IsValid()) continue;
            if (!forceLook && hp->lastScenarioReadMs != 0 &&
                scarlett::abi::ElapsedMs(nowMs, hp->lastScenarioReadMs) < 250ULL) {
                p.scenario = hp->scenario;
            } else {
                hp->lastScenarioReadMs = nowMs;
                uint32_t scenario = 0;
                if (p.vehAmbId == 0 && scarlett::abi::IsPedActiveInScenario(base, hp->handle, false)) {
                    scenario = scarlett::abi::GetPedScenarioType(base, hp->handle);
                }
                hp->scenario = scenario;
                p.scenario = scenario;
                bool fleeing = scarlett::abi::IsPedFleeing(base, hp->handle);
                bool ragdoll = scarlett::abi::IsPedRagdoll(base, hp->handle);
                hp->actionFlags = (fleeing ? 0x10u : 0u) | (ragdoll ? 0x20u : 0u);
            }
            p.flags |= hp->actionFlags;
            if (!forceLook && hp->lastOutfitReadMs != 0 &&
                scarlett::abi::ElapsedMs(nowMs, hp->lastOutfitReadMs) < 15000ULL) {
                continue;
            }
            hp->lastOutfitReadMs = nowMs;
            if (!scarlett::abi::IsPedHuman(base, hp->handle)) continue;
            std::vector<uint64_t> items;
            if (!scarlett::abi::CapturePedOutfitItems(base, hp->handle, items)) continue;
            uint64_t outfitHash = HashOutfitItems(items);
            if (forceLook || outfitHash != hp->outfitHash) {
                hp->outfitHash = outfitHash;
                p.outfitItems = std::move(items);
                p.sendOutfit = true;
                char outfitBuf[96];
                std::snprintf(outfitBuf, sizeof(outfitBuf), "items=%zu", p.outfitItems.size());
                scarlett::trace::GlobalSyncTrace().Emit(
                    "amb_ped", "outfit_tx", selfId, p.model64, p.ambId,
                    p.pos.x, p.pos.y, p.pos.z, outfitBuf);
            }
        }

        if (registryMode) {
            if (entitySpawnRequestFn_) {
                for (const PedCandidate& p : pedCands) {
                    if (!p.handle.IsValid()) continue;
                    entitySpawnRequestFn_(
                        false, p.model64, p.pos.x, p.pos.y, p.pos.z, p.hdg,
                        p.hp, p.handle, nowMs);
                }
            }
            if (entityQuotaBackoffFn_ && entityQuotaBackoffFn_() &&
                (lastHostExcessCleanupMs_ == 0 ||
                 nowMs - lastHostExcessCleanupMs_ >= 300ULL)) {
                lastHostExcessCleanupMs_ = nowMs;
                EnqueueExcessLocalAmbientUnlocked(
                    base, localPed, localVehicle, localPos, excludedHandles, nowMs, 85.0f);
            }
        } else {
        for (size_t off = 0; off < pedCands.size();) {
            size_t end = off;
            while (end < pedCands.size() && (end - off) < 8) {
                if (pedCands[end].sendOutfit) {
                    if (end > off) break;
                    ++end;
                    break;
                }
                ++end;
            }
            if (end == off) end = off + 1;
            std::string pkt;
            pkt.reserve(1150);
            char hdr[96];
            std::snprintf(hdr, sizeof(hdr), "AMB_PED:%s|%d|%u|%zu|",
                selfId.c_str(), epoch_, hostSeq_, end - off);
            pkt.append(hdr);
            for (size_t i = off; i < end; ++i) {
                const PedCandidate& p = pedCands[i];
                if (i > off) pkt.push_back(';');
                char entry[200];
                std::snprintf(entry, sizeof(entry),
                    "%x,%llx,%.1f,%.1f,%.1f,%.2f,%.1f,%.1f,%.1f,%d,%u,%x,%d",
                    p.ambId,
                    static_cast<unsigned long long>(p.model64),
                    p.pos.x, p.pos.y, p.pos.z,
                    p.hdg,
                    p.vel.x, p.vel.y, p.vel.z,
                    p.hp,
                    p.flags,
                    p.vehAmbId,
                    p.seat);
                pkt.append(entry);
                pkt.push_back(',');
                if (p.sendOutfit) {
                    if (p.outfitItems.empty()) {
                        pkt.push_back('-');
                    } else {
                        pkt.append("b64:");
                        pkt.append(scarlett::syncb64::EncodeU64Pairs(p.outfitItems));
                    }
                }
                pkt.push_back(',');
                char scenarioHex[16];
                std::snprintf(scenarioHex, sizeof(scenarioHex), "%x", p.scenario);
                pkt.append(scenarioHex);
            }
            outUdpPackets.push_back(std::move(pkt));
            off = end;
        }
        }
    }

    void ApplyIncomingClaimsUnlocked(ULONGLONG nowMs, std::vector<std::string>& outLogs) {
        for (const auto& cl : incomingClaims_) {
            claimedAmbIds_[cl.first] = nowMs;
            if (!isHost_) {
                auto itF = followerVehs_.find(cl.first);
                if (itF != followerVehs_.end() && !itF->second.fadingOut && itF->second.claimedFadeMs == 0) {
                    itF->second.claimedFadeMs = nowMs + 600ULL;
                    scarlett::trace::GlobalSyncTrace().Emit(
                        "amb_veh", "claim_rx", hostId_, itF->second.target.model64, cl.first,
                        itF->second.target.x, itF->second.target.y, itF->second.target.z, "");
                }
            }
            for (auto it = hostVehs_.begin(); it != hostVehs_.end(); ++it) {
                if (it->ambId == cl.first) {
                    if (it->handle.IsValid()) {
                        claimedHostVehs_.push_back(ClaimedHostVeh{it->handle, it->ambId, it->model64, nowMs});
                    }
                    hostVehs_.erase(it);
                    char logBuf[96];
                    std::snprintf(logBuf, sizeof(logBuf), "Ambient vehicle 0x%x handed off via AMB_CLAIM", cl.first);
                    outLogs.push_back(logBuf);
                    break;
                }
            }
        }
        incomingClaims_.clear();
    }

    void ApplyIncomingHitsUnlocked(
        uintptr_t base,
        scarlett::abi::NativeHandle localPed,
        std::vector<std::string>& outLogs) {
        for (const IncomingAmbHit& hit : incomingHits_) {
            if (hit.kind == 'P') {
                for (const HostTrackedPed& tp : hostPeds_) {
                    if (tp.ambId != hit.ambId || !tp.handle.IsValid() ||
                        !scarlett::abi::DoesEntityExist(base, tp.handle)) {
                        continue;
                    }
                    int32_t curHp = scarlett::abi::GetEntityHealth(base, tp.handle);
                    if ((hit.extraMask & 1u) != 0 || curHp <= hit.dmg) {
                        scarlett::abi::SetEntityHealth(base, tp.handle, 0);
                    } else if (hit.dmg > 0) {
                        scarlett::abi::ApplyDamageToPed(base, tp.handle, hit.dmg, localPed, hit.weaponOrPart);
                    }
                    break;
                }
            } else if (hit.kind == 'V') {
                for (const HostTrackedVeh& tv : hostVehs_) {
                    if (tv.ambId != hit.ambId || !tv.handle.IsValid() ||
                        !scarlett::abi::DoesEntityExist(base, tv.handle)) {
                        continue;
                    }
                    if (hit.dmg > 0) {
                        float curEng = scarlett::abi::GetVehicleEngineHealth(base, tv.handle);
                        scarlett::abi::SetVehicleEngineHealth(base, tv.handle, curEng - static_cast<float>(hit.dmg));
                    }
                    for (int32_t w = 0; w < 8; ++w) {
                        if ((hit.extraMask & (1u << w)) != 0 &&
                            !scarlett::abi::IsVehicleTyreBurst(base, tv.handle, w, false)) {
                            scarlett::abi::SetVehicleTyreBurst(base, tv.handle, w, true, 1000.0f);
                        }
                    }
                    if (hit.weaponOrPart >= 1 && hit.weaponOrPart <= 6) {
                        scarlett::abi::SmashVehicleWindow(base, tv.handle, static_cast<int32_t>(hit.weaponOrPart - 1));
                    }
                    break;
                }
            }
        }
        if (!incomingHits_.empty()) {
            outLogs.push_back("Applied " + std::to_string(incomingHits_.size()) + " ambient AMB_HIT updates");
            incomingHits_.clear();
        }
    }

    void EnqueueExcessLocalAmbientUnlocked(
        uintptr_t base,
        scarlett::abi::NativeHandle localPed,
        scarlett::abi::NativeHandle localVehicle,
        const scarlett::abi::Vec3& localPos,
        const std::vector<scarlett::abi::NativeHandle>& excludedHandles,
        ULONGLONG nowMs,
        float minDistanceMeters = 0.0f) {
        if (nowMs < followerGraceUntilMs_) return;

        int addedVeh = 0;
        int unseatedVeh = 0;
        scarlett::abi::NativeHandle vehs[48]{};
        int nv = scarlett::abi::EnumNearbyVehicles(base, localPos, 120.0f, vehs, 48);
        for (int i = 0; i < nv && addedVeh < 10; ++i) {
            scarlett::abi::NativeHandle vh = vehs[i];
            if (!vh.IsValid() || vh == localVehicle || ContainsHandle(excludedHandles, vh) ||
                IsTrackedFollowerEntityUnlocked(vh) || !scarlett::abi::DoesEntityExist(base, vh) ||
                scarlett::abi::IsEntityAMissionEntity(base, vh)) {
                continue;
            }
            const scarlett::abi::Vec3 vposCheck = scarlett::abi::GetEntityCoords(base, vh, true);
            if (minDistanceMeters > 0.0f &&
                std::hypot(vposCheck.x - localPos.x, vposCheck.y - localPos.y) < minDistanceMeters) {
                continue;
            }
            if (!HasAnySeatOccupant(base, vh)) {
                EnqueueFadeOutCleanupUnlocked(vh, true, nowMs);
                ++addedVeh;
                continue;
            }
            if (unseatedVeh >= 2 || scarlett::abi::ElapsedMs(nowMs, lastUnseatMs_) < kUnseatSpacingMs) {
                continue;
            }
            bool protectedOccupant = false;
            std::vector<scarlett::abi::NativeHandle> aiOccupants;
            for (int32_t s = -1; s <= 3; ++s) {
                scarlett::abi::NativeHandle occ = scarlett::abi::GetPedInVehicleSeat(base, vh, s);
                if (!occ.IsValid()) continue;
                if (occ == localPed || ContainsHandle(excludedHandles, occ) ||
                    IsTrackedFollowerEntityUnlocked(occ) || !scarlett::abi::DoesEntityExist(base, occ) ||
                    scarlett::abi::IsPedAPlayer(base, occ) || scarlett::abi::IsEntityAMissionEntity(base, occ)) {
                    protectedOccupant = true;
                    break;
                }
                aiOccupants.push_back(occ);
            }
            if (protectedOccupant || aiOccupants.empty()) {
                continue;
            }
            scarlett::abi::Vec3 vpos = scarlett::abi::GetEntityCoords(base, vh, true);
            for (const scarlett::abi::NativeHandle& occ : aiOccupants) {
                scarlett::abi::ClearPedTasksImmediately(base, occ);
                scarlett::abi::SetEntityCoordsNoOffset(base, occ, vpos.x, vpos.y, vpos.z + 1.8f);
                EnqueueFadeOutCleanupUnlocked(occ, false, nowMs);
            }
            // Delete the unregistered host/follower vehicle together with its AI crew;
            // leaving the car after unseating was the source of floating drivers.
            EnqueueFadeOutCleanupUnlocked(vh, true, nowMs);
            lastUnseatMs_ = nowMs;
            ++unseatedVeh;
            ++addedVeh;
        }

        int addedPed = 0;
        scarlett::abi::NativeHandle peds[40]{};
        int np = scarlett::abi::EnumNearbyPeds(base, localPos, 90.0f, peds, 40);
        for (int i = 0; i < np && addedPed < 8; ++i) {
            scarlett::abi::NativeHandle ph = peds[i];
            if (!ph.IsValid() || ph == localPed || ContainsHandle(excludedHandles, ph) ||
                IsTrackedFollowerEntityUnlocked(ph) || !scarlett::abi::DoesEntityExist(base, ph) ||
                scarlett::abi::IsPedAPlayer(base, ph) || scarlett::abi::IsEntityAMissionEntity(base, ph) ||
                scarlett::abi::IsPedInAnyVehicle(base, ph)) {
                continue;
            }
            if (minDistanceMeters > 0.0f) {
                const scarlett::abi::Vec3 pposCheck = scarlett::abi::GetEntityCoords(base, ph, true);
                if (std::hypot(pposCheck.x - localPos.x, pposCheck.y - localPos.y) < minDistanceMeters) {
                    continue;
                }
            }
            EnqueueFadeOutCleanupUnlocked(ph, false, nowMs);
            ++addedPed;
        }
    }

    static uint64_t HashCustomItems(const std::vector<uint32_t>& items) noexcept {
        uint64_t h = 0xCBF29CE484222325ULL;
        for (uint32_t v : items) {
            h ^= static_cast<uint64_t>(v);
            h *= 0x100000001B3ULL;
        }
        return h == 0ULL ? 1ULL : h;
    }

    static uint64_t HashOutfitItems(const std::vector<uint64_t>& items) noexcept {
        uint64_t h = 0xCBF29CE484222325ULL;
        for (uint64_t v : items) {
            h ^= v;
            h *= 0x100000001B3ULL;
        }
        return h == 0ULL ? 1ULL : h;
    }

    bool TryBindFollowerVehicleCloneUnlocked(
        uintptr_t base,
        scarlett::abi::NativeHandle ent,
        const PendingAmbSpawn& spawn,
        ULONGLONG nowMs,
        const char* traceEv) {
        auto itT = followerVehTargets_.find(spawn.ambId);
        if (itT == followerVehTargets_.end() ||
            CountActiveFollowerVehsUnlocked() >= kMaxTrackedVehs ||
            followerVehs_.size() >= kMaxTrackedVehs + 12) {
            scarlett::abi::SafeDeleteVehicle(base, ent);
            return false;
        }
        scarlett::abi::SetEntityAsMissionEntity(base, ent, true, true);
        // Ambient copies are driven by the network velocity. Leave the engine off:
        // with a seated ambient driver and engine on, the local vehicle physics
        // fights the streamed velocity and the copy trails its host target.
        scarlett::abi::SetVehicleEngineOn(base, ent, false, true, false);
        FollowerVehClone clone{};
        clone.target = itT->second;
        clone.handle = ent;
        clone.spawnMs = nowMs;
        clone.appliedEngHp = itT->second.engHp;
        clone.appliedBodyHp = itT->second.bodyHp;
        clone.probeEngHp = itT->second.engHp;
        clone.appliedTyreMask = itT->second.tyreMask;
        clone.probeTyreMask = itT->second.tyreMask;
        float dx = itT->second.x - lastLocalPos_.x;
        float dy = itT->second.y - lastLocalPos_.y;
        bool closeOrSiren = ((dx * dx + dy * dy) < (50.0f * 50.0f)) || ((itT->second.flags & 2u) != 0);
        if (closeOrSiren) {
            scarlett::abi::ResetEntityAlpha(base, ent);
            clone.fadeInComplete = true;
        }
        if (!clone.target.customItems.empty()) {
            scarlett::abi::SyncVehicleCustomItems(
                base, ent, clone.target.customItems.data(), clone.target.customItems.size());
            clone.appliedCustom = true;
            clone.appliedCustomHash = HashCustomItems(clone.target.customItems);
        } else if (clone.target.preset != 0) {
            if (scarlett::abi::ApplyVehiclePreset(base, ent, clone.target.preset)) {
                clone.appliedPreset = clone.target.preset;
            }
        }
        followerVehs_[spawn.ambId] = clone;
        ++vehSpawnOk_;
        vehModelReqSince_.erase(spawn.ambId);
        char extra[96];
        std::snprintf(
            extra,
            sizeof(extra),
            "custom=%zu siren=%d preset=0x%X",
            clone.target.customItems.size(),
            (clone.target.flags & 2u) ? 1 : 0,
            clone.appliedPreset);
        scarlett::trace::GlobalSyncTrace().Emit(
            "amb_veh", traceEv, hostId_, spawn.model64, spawn.ambId,
            itT->second.x, itT->second.y, itT->second.z, extra);
        return true;
    }

    bool TryBindFollowerPedCloneUnlocked(
        uintptr_t base,
        scarlett::abi::NativeHandle ent,
        const PendingAmbSpawn& spawn,
        ULONGLONG nowMs,
        const char* traceEv) {
        auto itT = followerPedTargets_.find(spawn.ambId);
        if (itT == followerPedTargets_.end() ||
            CountActiveFollowerPedsUnlocked() >= kMaxTrackedPeds ||
            followerPeds_.size() >= kMaxTrackedPeds + 12) {
            scarlett::abi::SafeDeletePed(base, ent);
            return false;
        }
        scarlett::abi::SetEntityAsMissionEntity(base, ent, true, true);
        scarlett::abi::SetBlockingOfNonTemporaryEvents(base, ent, true);
        scarlett::abi::SetPedFleeAttributes(base, ent, 0, false);
        scarlett::abi::SetPedCanRagdoll(base, ent, true);
        FollowerPedClone clone{};
        clone.target = itT->second;
        clone.handle = ent;
        clone.spawnMs = nowMs;
        clone.lastObservedHp = itT->second.hp > 0 ? itT->second.hp : 200;
        followerPeds_[spawn.ambId] = clone;
        ++pedSpawnOk_;
        pedModelReqSince_.erase(spawn.ambId);
        char pedExtra[160];
        std::snprintf(
            pedExtra,
            sizeof(pedExtra),
            "flags=0x%X veh=0x%X seat=%d cop=%d shooting=%d",
            itT->second.flags,
            itT->second.vehAmbId,
            itT->second.seat,
            (itT->second.flags & 4u) ? 1 : 0,
            (itT->second.flags & 8u) ? 1 : 0);
        scarlett::trace::GlobalSyncTrace().Emit(
            "amb_ped", traceEv, hostId_, spawn.model64, spawn.ambId,
            itT->second.x, itT->second.y, itT->second.z, pedExtra);
        return true;
    }

    scarlett::abi::NativeHandle FindUnclaimedNearbyVehicleUnlocked(
        uintptr_t base,
        uint64_t model64,
        float x,
        float y,
        float z,
        scarlett::abi::NativeHandle localPed,
        scarlett::abi::NativeHandle localVehicle,
        const std::vector<scarlett::abi::NativeHandle>& excludedHandles) const {
        scarlett::abi::NativeHandle raw[16]{};
        int n = scarlett::abi::EnumNearbyVehicles(base, scarlett::abi::Vec3{x, y, z, 0.0f}, 4.5f, raw, 16);
        for (int i = 0; i < n; ++i) {
            scarlett::abi::NativeHandle h = raw[i];
            if (!h.IsValid() || h == localPed || h == localVehicle ||
                ContainsHandle(excludedHandles, h) || IsTrackedFollowerEntityUnlocked(h) ||
                !scarlett::abi::DoesEntityExist(base, h) ||
                scarlett::abi::IsEntityAMissionEntity(base, h)) {
                continue;
            }
            if (scarlett::abi::GetEntityModel(base, h) == model64) return h;
        }
        return scarlett::abi::NativeHandle{};
    }

    scarlett::abi::NativeHandle FindUnclaimedNearbyPedUnlocked(
        uintptr_t base,
        uint64_t model64,
        float x,
        float y,
        float z,
        scarlett::abi::NativeHandle localPed,
        scarlett::abi::NativeHandle localVehicle,
        const std::vector<scarlett::abi::NativeHandle>& excludedHandles) const {
        scarlett::abi::NativeHandle raw[16]{};
        int n = scarlett::abi::EnumNearbyPeds(base, scarlett::abi::Vec3{x, y, z, 0.0f}, 4.5f, raw, 16);
        for (int i = 0; i < n; ++i) {
            scarlett::abi::NativeHandle h = raw[i];
            if (!h.IsValid() || h == localPed || h == localVehicle ||
                ContainsHandle(excludedHandles, h) || IsTrackedFollowerEntityUnlocked(h) ||
                !scarlett::abi::DoesEntityExist(base, h) ||
                scarlett::abi::IsPedAPlayer(base, h) ||
                scarlett::abi::IsEntityAMissionEntity(base, h)) {
                continue;
            }
            if (scarlett::abi::GetEntityModel(base, h) == model64) return h;
        }
        return scarlett::abi::NativeHandle{};
    }

    void PollPendingSpawnUnlocked(
        uintptr_t base,
        scarlett::abi::NativeHandle localPed,
        scarlett::abi::NativeHandle localVehicle,
        const std::vector<scarlett::abi::NativeHandle>& excludedHandles,
        ULONGLONG nowMs) {
        if (vehSpawn_.active && vehSpawn_.taskPtr != 0) {
            scarlett::abi::NativeHandle ent{};
            uint8_t state = 0;
            if (scarlett::abi::ReadCompletedPedTask(base, vehSpawn_.taskPtr, ent, state) && ent.IsValid()) {
                uint64_t actualModel = scarlett::abi::DoesEntityExist(base, ent)
                    ? scarlett::abi::GetEntityModel(base, ent)
                    : 0ULL;
                bool validVeh = actualModel != 0 &&
                                ent != localPed &&
                                ent != localVehicle &&
                                !ContainsHandle(excludedHandles, ent) &&
                                !IsTrackedFollowerEntityUnlocked(ent) &&
                                scarlett::abi::IsModelAVehicle64(base, actualModel) &&
                                actualModel == vehSpawn_.model64;
                if (validVeh) {
                    TryBindFollowerVehicleCloneUnlocked(base, ent, vehSpawn_, nowMs, "spawn");
                } else {
                    ++vehSpawnMismatch_;
                    failedVehSpawnUntil_[vehSpawn_.ambId] = nowMs + 1500ULL;
                    scarlett::trace::GlobalSyncTrace().Emit(
                        "amb_veh", "mismatch", hostId_, actualModel, vehSpawn_.ambId,
                        vehSpawn_.x, vehSpawn_.y, vehSpawn_.z,
                        "expected=" + std::to_string(vehSpawn_.model64));
                }
                vehSpawn_ = PendingAmbSpawn{};
            } else {
                if (state > vehSpawn_.peakState) vehSpawn_.peakState = state;
                const ULONGLONG el = scarlett::abi::ElapsedMs(nowMs, vehSpawn_.startedMs);
                const bool gcSwept = (vehSpawn_.peakState != 0 && state == 0) || (state == 0 && el >= 450ULL);
                if (gcSwept || state == 6 || state == 7 || el > kSpawnTaskTimeoutMs) {
                    scarlett::abi::NativeHandle orphan = FindUnclaimedNearbyVehicleUnlocked(
                        base, vehSpawn_.model64, vehSpawn_.x, vehSpawn_.y, vehSpawn_.z,
                        localPed, localVehicle, excludedHandles);
                    if (orphan.IsValid()) {
                        TryBindFollowerVehicleCloneUnlocked(base, orphan, vehSpawn_, nowMs, "adopt_gc");
                    } else {
                        ++vehSpawnTimeout_;
                        failedVehSpawnUntil_[vehSpawn_.ambId] = nowMs + 1500ULL;
                        scarlett::trace::GlobalSyncTrace().Emit(
                            "amb_veh", "timeout", hostId_, vehSpawn_.model64, vehSpawn_.ambId,
                            vehSpawn_.x, vehSpawn_.y, vehSpawn_.z,
                            "state=" + std::to_string(static_cast<unsigned int>(state)) +
                            " peak=" + std::to_string(static_cast<unsigned int>(vehSpawn_.peakState)));
                    }
                    vehSpawn_ = PendingAmbSpawn{};
                }
            }
        }

        if (pedSpawn_.active && pedSpawn_.taskPtr != 0) {
            scarlett::abi::NativeHandle ent{};
            uint8_t state = 0;
            if (scarlett::abi::ReadCompletedPedTask(base, pedSpawn_.taskPtr, ent, state) && ent.IsValid()) {
                uint64_t actualModel = scarlett::abi::DoesEntityExist(base, ent)
                    ? scarlett::abi::GetEntityModel(base, ent)
                    : 0ULL;
                bool validPed = actualModel != 0 &&
                                ent != localPed &&
                                ent != localVehicle &&
                                !ContainsHandle(excludedHandles, ent) &&
                                !IsTrackedFollowerEntityUnlocked(ent) &&
                                scarlett::abi::IsModelAPed64(base, actualModel) &&
                                actualModel == pedSpawn_.model64;
                if (validPed) {
                    TryBindFollowerPedCloneUnlocked(base, ent, pedSpawn_, nowMs, "spawn");
                } else {
                    ++pedSpawnMismatch_;
                    failedPedSpawnUntil_[pedSpawn_.ambId] = nowMs + 1500ULL;
                    scarlett::trace::GlobalSyncTrace().Emit(
                        "amb_ped", "mismatch", hostId_, actualModel, pedSpawn_.ambId,
                        pedSpawn_.x, pedSpawn_.y, pedSpawn_.z,
                        "expected=" + std::to_string(pedSpawn_.model64));
                }
                pedSpawn_ = PendingAmbSpawn{};
            } else {
                if (state > pedSpawn_.peakState) pedSpawn_.peakState = state;
                const ULONGLONG el = scarlett::abi::ElapsedMs(nowMs, pedSpawn_.startedMs);
                const bool gcSwept = (pedSpawn_.peakState != 0 && state == 0) || (state == 0 && el >= 450ULL);
                if (gcSwept || state == 6 || state == 7 || el > kSpawnTaskTimeoutMs) {
                    scarlett::abi::NativeHandle orphan = FindUnclaimedNearbyPedUnlocked(
                        base, pedSpawn_.model64, pedSpawn_.x, pedSpawn_.y, pedSpawn_.z,
                        localPed, localVehicle, excludedHandles);
                    if (orphan.IsValid()) {
                        TryBindFollowerPedCloneUnlocked(base, orphan, pedSpawn_, nowMs, "adopt_gc");
                    } else {
                        ++pedSpawnTimeout_;
                        failedPedSpawnUntil_[pedSpawn_.ambId] = nowMs + 1500ULL;
                        scarlett::trace::GlobalSyncTrace().Emit(
                            "amb_ped", "timeout", hostId_, pedSpawn_.model64, pedSpawn_.ambId,
                            pedSpawn_.x, pedSpawn_.y, pedSpawn_.z,
                            "state=" + std::to_string(static_cast<unsigned int>(state)) +
                            " peak=" + std::to_string(static_cast<unsigned int>(pedSpawn_.peakState)));
                    }
                    pedSpawn_ = PendingAmbSpawn{};
                }
            }
        }
    }

    void SyncFollowerSpawnsAndDespawnsUnlocked(
        uintptr_t base,
        ULONGLONG nowMs,
        int32_t pedTaskTypeId,
        bool allowNewSpawns) {
        float spd = std::hypot(lastLocalVel_.x, lastLocalVel_.y);
        float dirX = (spd > 0.1f) ? (lastLocalVel_.x / spd) : 0.0f;
        float dirY = (spd > 0.1f) ? (lastLocalVel_.y / spd) : 0.0f;

        auto computeSpawnedStaleMs = [&](float ex, float ey, float ez) -> ULONGLONG {
            float dx = ex - lastLocalPos_.x;
            float dy = ey - lastLocalPos_.y;
            float dz = ez - lastLocalPos_.z;
            if ((dx * dx + dy * dy + dz * dz) <= (45.0f * 45.0f)) {
                return kSpawnedCloseStaleMs;
            }
            if (spd > 6.0f && (dx * dirX + dy * dirY) < -70.0f) {
                return kSpawnedBehindStaleMs;
            }
            return kSpawnedNormalStaleMs;
        };

        // Update target snapshots on existing clones & mark stale clones for graceful fade-out.
        for (auto& kv : followerVehs_) {
            auto itT = followerVehTargets_.find(kv.first);
            if (itT != followerVehTargets_.end()) {
                const ULONGLONG oldRx = kv.second.target.rxMs;
                const ULONGLONG newRx = itT->second.rxMs;
                if (oldRx != 0 && newRx > oldRx && (newRx - oldRx) >= 220ULL) {
                    const ULONGLONG recoveryMs = (std::max)(320ULL, (std::min)(1500ULL, (newRx - oldRx) * 2ULL));
                    kv.second.smoothRecoveryUntilMs = nowMs + recoveryMs;
                    scarlett::trace::GlobalSyncTrace().Emit(
                        "amb_veh", "recover", hostId_, itT->second.model64, kv.first,
                        itT->second.x, itT->second.y, itT->second.z,
                        "gapMs=" + std::to_string(newRx - oldRx) +
                            " recoveryMs=" + std::to_string(recoveryMs));
                }
                kv.second.target = itT->second;
            }
            if (!kv.second.fadingOut) {
                ULONGLONG staleMs = computeSpawnedStaleMs(kv.second.target.x, kv.second.target.y, kv.second.target.z);
                const bool claimedFade = (kv.second.claimedFadeMs != 0 && nowMs >= kv.second.claimedFadeMs);
                const bool staleFade = scarlett::abi::ElapsedMs(nowMs, kv.second.target.rxMs) > staleMs;
                if (claimedFade || staleFade) {
                    kv.second.fadingOut = true;
                    kv.second.fadeOutStartMs = nowMs;
                    followerVehTargets_.erase(kv.first);
                    vehModelReqSince_.erase(kv.first);
                    char fadeBuf[192];
                    std::snprintf(
                        fadeBuf,
                        sizeof(fadeBuf),
                        "ambId=0x%X model=0x%llX reason=%s ageMs=%llu",
                        kv.first,
                        static_cast<unsigned long long>(kv.second.target.model64),
                        claimedFade ? "claim" : "stale",
                        static_cast<unsigned long long>(
                            scarlett::abi::ElapsedMs(nowMs, kv.second.target.rxMs)));
                    scarlett::trace::GlobalSyncTrace().Emit(
                        "amb_veh", "fade_out", hostId_, kv.second.target.model64, kv.first,
                        kv.second.target.x, kv.second.target.y, kv.second.target.z, fadeBuf);
                }
            }
        }
        for (auto& kv : followerPeds_) {
            auto itT = followerPedTargets_.find(kv.first);
            if (itT != followerPedTargets_.end()) {
                const ULONGLONG oldRx = kv.second.target.rxMs;
                const ULONGLONG newRx = itT->second.rxMs;
                if (oldRx != 0 && newRx > oldRx && (newRx - oldRx) >= 220ULL) {
                    const ULONGLONG recoveryMs = (std::max)(320ULL, (std::min)(1500ULL, (newRx - oldRx) * 2ULL));
                    kv.second.smoothRecoveryUntilMs = nowMs + recoveryMs;
                    scarlett::trace::GlobalSyncTrace().Emit(
                        "amb_ped", "recover", hostId_, itT->second.model64, kv.first,
                        itT->second.x, itT->second.y, itT->second.z,
                        "gapMs=" + std::to_string(newRx - oldRx) +
                            " recoveryMs=" + std::to_string(recoveryMs));
                }
                kv.second.target = itT->second;
            }
            if (!kv.second.fadingOut) {
                ULONGLONG staleMs = computeSpawnedStaleMs(kv.second.target.x, kv.second.target.y, kv.second.target.z);
                if (scarlett::abi::ElapsedMs(nowMs, kv.second.target.rxMs) > staleMs) {
                    kv.second.fadingOut = true;
                    kv.second.fadeOutStartMs = nowMs;
                    followerPedTargets_.erase(kv.first);
                    pedModelReqSince_.erase(kv.first);
                    char fadeBuf[192];
                    std::snprintf(
                        fadeBuf,
                        sizeof(fadeBuf),
                        "ambId=0x%X model=0x%llX reason=stale ageMs=%llu",
                        kv.first,
                        static_cast<unsigned long long>(kv.second.target.model64),
                        static_cast<unsigned long long>(
                            scarlett::abi::ElapsedMs(nowMs, kv.second.target.rxMs)));
                    scarlett::trace::GlobalSyncTrace().Emit(
                        "amb_ped", "fade_out", hostId_, kv.second.target.model64, kv.first,
                        kv.second.target.x, kv.second.target.y, kv.second.target.z, fadeBuf);
                }
            }
        }
        // Clean stale unspawned targets aggressively so oncoming traffic isn't crowded out.
        for (auto it = followerVehTargets_.begin(); it != followerVehTargets_.end();) {
            bool hasClone = (followerVehs_.count(it->first) != 0);
            bool seqStale = !hasClone && latestVehSeq_ > it->second.seq && (latestVehSeq_ - it->second.seq) >= 8u;
            ULONGLONG limitMs = hasClone
                ? computeSpawnedStaleMs(it->second.x, it->second.y, it->second.z)
                : kUnspawnedTargetStaleMs;
            if (seqStale || scarlett::abi::ElapsedMs(nowMs, it->second.rxMs) > limitMs) {
                vehModelReqSince_.erase(it->first);
                it = followerVehTargets_.erase(it);
            } else {
                ++it;
            }
        }
        for (auto it = followerPedTargets_.begin(); it != followerPedTargets_.end();) {
            bool hasClone = (followerPeds_.count(it->first) != 0);
            bool seqStale = !hasClone && latestPedSeq_ > it->second.seq && (latestPedSeq_ - it->second.seq) >= 8u;
            ULONGLONG limitMs = hasClone
                ? computeSpawnedStaleMs(it->second.x, it->second.y, it->second.z)
                : kUnspawnedTargetStaleMs;
            if (seqStale || scarlett::abi::ElapsedMs(nowMs, it->second.rxMs) > limitMs) {
                pedModelReqSince_.erase(it->first);
                it = followerPedTargets_.erase(it);
            } else {
                ++it;
            }
        }

        if (!allowNewSpawns || pedTaskTypeId < 0 || nowMs < followerGraceUntilMs_) return;

        // Prioritize oncoming/closest targets and pre-request VRAM models in parallel.
        scarlett::abi::Vec3 lookPos = lastLocalPos_;
        if (spd > 6.0f) {
            float ahead = (std::min)(50.0f, spd * 1.5f);
            lookPos.x += dirX * ahead;
            lookPos.y += dirY * ahead;
        }

        std::vector<std::pair<float, uint32_t>> rankedVehs;
        rankedVehs.reserve(followerVehTargets_.size());
        for (const auto& kv : followerVehTargets_) {
            if (followerVehs_.count(kv.first) != 0) continue;
            auto itFail = failedVehSpawnUntil_.find(kv.first);
            if (itFail != failedVehSpawnUntil_.end() && nowMs < itFail->second) continue;
            const AmbVehSnapshot& t = kv.second;
            if (!scarlett::abi::IsModelInCdImage64(base, t.model64) ||
                !scarlett::abi::IsModelAVehicle64(base, t.model64)) {
                failedVehSpawnUntil_[t.ambId] = nowMs + 60000ULL;
                ++rejVehModels_;
                continue;
            }
            float dx = t.x - lookPos.x;
            float dy = t.y - lookPos.y;
            float dz = t.z - lookPos.z;
            float distSq = dx * dx + dy * dy + dz * dz;
            if (spd > 6.0f) {
                float along = (t.x - lastLocalPos_.x) * dirX + (t.y - lastLocalPos_.y) * dirY;
                if (along > 5.0f) distSq *= 0.55f;
                else if (along < -25.0f) distSq *= 3.5f;
            }
            float w = ((t.flags & 2u) != 0) ? 0.05f : (((t.flags & 4u) != 0 || (t.vx * t.vx + t.vy * t.vy) > 1.0f) ? 0.4f : 1.0f);
            rankedVehs.emplace_back(distSq * w, t.ambId);
        }
        std::sort(rankedVehs.begin(), rankedVehs.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
        for (size_t i = 0; i < rankedVehs.size() && i < 16; ++i) {
            auto itT = followerVehTargets_.find(rankedVehs[i].second);
            if (itT == followerVehTargets_.end()) continue;
            if (!scarlett::abi::HasModelLoaded64(base, itT->second.model64)) {
                scarlett::abi::RequestModel64(base, itT->second.model64);
                auto itReq = vehModelReqSince_.find(itT->second.ambId);
                if (itReq == vehModelReqSince_.end()) {
                    vehModelReqSince_[itT->second.ambId] = nowMs;
                } else if (scarlett::abi::ElapsedMs(nowMs, itReq->second) > 3000ULL) {
                    failedVehSpawnUntil_[itT->second.ambId] = nowMs + 10000ULL;
                    vehModelReqSince_.erase(itReq);
                    ++vehModelWaitDropped_;
                }
            }
        }

        std::vector<std::pair<float, uint32_t>> rankedPeds;
        rankedPeds.reserve(followerPedTargets_.size());
        for (const auto& kv : followerPedTargets_) {
            if (followerPeds_.count(kv.first) != 0) continue;
            auto itFail = failedPedSpawnUntil_.find(kv.first);
            if (itFail != failedPedSpawnUntil_.end() && nowMs < itFail->second) continue;
            const AmbPedSnapshot& t = kv.second;
            if (!scarlett::abi::IsModelInCdImage64(base, t.model64) ||
                !scarlett::abi::IsModelAPed64(base, t.model64)) {
                failedPedSpawnUntil_[t.ambId] = nowMs + 60000ULL;
                ++rejPedModels_;
                continue;
            }
            float dx = t.x - lastLocalPos_.x;
            float dy = t.y - lastLocalPos_.y;
            float dz = t.z - lastLocalPos_.z;
            float distSq = dx * dx + dy * dy + dz * dz;
            bool inSpawnedVeh = (t.vehAmbId != 0 && followerVehs_.count(t.vehAmbId) != 0);
            float w = inSpawnedVeh ? 0.08f : ((t.vehAmbId != 0) ? 0.35f : (((t.flags & 12u) != 0) ? 0.25f : 0.7f));
            rankedPeds.emplace_back(distSq * w, t.ambId);
        }
        std::sort(rankedPeds.begin(), rankedPeds.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
        for (size_t i = 0; i < rankedPeds.size() && i < 10; ++i) {
            auto itT = followerPedTargets_.find(rankedPeds[i].second);
            if (itT == followerPedTargets_.end()) continue;
            if (!scarlett::abi::HasModelLoaded64(base, itT->second.model64)) {
                scarlett::abi::RequestModel64(base, itT->second.model64);
                auto itReq = pedModelReqSince_.find(itT->second.ambId);
                if (itReq == pedModelReqSince_.end()) {
                    pedModelReqSince_[itT->second.ambId] = nowMs;
                } else if (scarlett::abi::ElapsedMs(nowMs, itReq->second) > 3000ULL) {
                    failedPedSpawnUntil_[itT->second.ambId] = nowMs + 10000ULL;
                    pedModelReqSince_.erase(itReq);
                    ++pedModelWaitDropped_;
                }
            }
        }

        const size_t activeVehCount = CountActiveFollowerVehsUnlocked();
        const size_t activePedCount = CountActiveFollowerPedsUnlocked();

        const AmbVehSnapshot* readyVeh = nullptr;
        for (const auto& cand : rankedVehs) {
            auto itT = followerVehTargets_.find(cand.second);
            if (itT == followerVehTargets_.end()) continue;
            if (scarlett::abi::HasModelLoaded64(base, itT->second.model64)) {
                readyVeh = &itT->second;
                break;
            }
        }
        const AmbPedSnapshot* readyPed = nullptr;
        for (const auto& cand : rankedPeds) {
            auto itT = followerPedTargets_.find(cand.second);
            if (itT == followerPedTargets_.end()) continue;
            if (scarlett::abi::HasModelLoaded64(base, itT->second.model64)) {
                readyPed = &itT->second;
                break;
            }
        }

        const bool canSpawnVeh = !vehSpawn_.active && !pedSpawn_.active &&
            readyVeh != nullptr &&
            activeVehCount < kMaxTrackedVehs && followerVehs_.size() < kMaxTrackedVehs + 12 &&
            scarlett::abi::ElapsedMs(nowMs, lastVehSpawnSubmitMs_) >= kVehSpawnSpacingMs;
        const bool canSpawnPed = !pedSpawn_.active && !vehSpawn_.active &&
            readyPed != nullptr &&
            activePedCount < kMaxTrackedPeds && followerPeds_.size() < kMaxTrackedPeds + 12 &&
            scarlett::abi::ElapsedMs(nowMs, lastPedSpawnSubmitMs_) >= kPedSpawnSpacingMs;

        // Fair round-robin scheduler: guarantee NPCs spawn even during continuous driving!
        bool preferPed = canSpawnPed &&
            (!canSpawnVeh || consecutiveVehSpawns_ >= 2 || (activePedCount * 2 < activeVehCount));

        if (preferPed && readyPed != nullptr) {
            const AmbPedSnapshot& t = *readyPed;
            uint64_t task = scarlett::abi::CreatePedOutfitAsync(
                base, t.model64, t.x, t.y, t.z, t.hdg, pedTaskTypeId);
            if (task != 0) {
                pedSpawn_.active = true;
                pedSpawn_.isVehicle = false;
                pedSpawn_.ambId = t.ambId;
                pedSpawn_.model64 = t.model64;
                pedSpawn_.x = t.x;
                pedSpawn_.y = t.y;
                pedSpawn_.z = t.z;
                pedSpawn_.hdg = t.hdg;
                pedSpawn_.taskPtr = task;
                pedSpawn_.startedMs = nowMs;
                pedSpawn_.peakState = 0;
                lastPedSpawnSubmitMs_ = nowMs;
                consecutiveVehSpawns_ = 0;
            } else {
                failedPedSpawnUntil_[t.ambId] = nowMs + 5000ULL;
            }
        } else if (canSpawnVeh && readyVeh != nullptr) {
            const AmbVehSnapshot& t = *readyVeh;
            uint64_t task = scarlett::abi::CreateVehicleAsync(
                base, t.model64, t.x, t.y, t.z, t.hdg, pedTaskTypeId);
            if (task != 0) {
                vehSpawn_.active = true;
                vehSpawn_.isVehicle = true;
                vehSpawn_.ambId = t.ambId;
                vehSpawn_.model64 = t.model64;
                vehSpawn_.x = t.x;
                vehSpawn_.y = t.y;
                vehSpawn_.z = t.z;
                vehSpawn_.hdg = t.hdg;
                vehSpawn_.taskPtr = task;
                vehSpawn_.startedMs = nowMs;
                vehSpawn_.peakState = 0;
                lastVehSpawnSubmitMs_ = nowMs;
                ++consecutiveVehSpawns_;
            } else {
                failedVehSpawnUntil_[t.ambId] = nowMs + 5000ULL;
            }
        }
    }

    void TickFollowerVehiclesFastUnlocked(
        uintptr_t base,
        scarlett::abi::NativeHandle localVehicle,
        ULONGLONG nowMs,
        const std::string& selfId,
        std::vector<std::string>& outUdpPackets) {
        for (auto it = followerVehs_.begin(); it != followerVehs_.end();) {
            FollowerVehClone& c = it->second;
            if (!c.handle.IsValid() || !scarlett::abi::DoesEntityExist(base, c.handle)) {
                it = followerVehs_.erase(it);
                continue;
            }

            // Ownership hand-off: local player entered this ambient vehicle!
            if (localVehicle.IsValid() && localVehicle == c.handle) {
                scarlett::abi::ResetEntityAlpha(base, c.handle);
                if (!selfId.empty() && !entityRegistryActive_.load(std::memory_order_acquire)) {
                    char claim[64];
                    std::snprintf(claim, sizeof(claim), "AMB_CLAIM:%s|%x", selfId.c_str(), c.target.ambId);
                    outUdpPackets.push_back(claim);
                }
                followerVehTargets_.erase(it->first);
                it = followerVehs_.erase(it);
                continue;
            }

            if (c.fadingOut) {
                ULONGLONG el = (nowMs >= c.fadeOutStartMs) ? (nowMs - c.fadeOutStartMs) : 0ULL;
                if (el >= kFadeDurationMs) {
                    scarlett::trace::GlobalSyncTrace().Emit(
                        "amb_veh", "despawn", hostId_, c.target.model64, it->first,
                        c.target.x, c.target.y, c.target.z,
                        "reason=fade_complete ageMs=" + std::to_string(el));
                    scarlett::abi::SafeDeleteVehicle(base, c.handle);
                    it = followerVehs_.erase(it);
                    continue;
                }
                int32_t alpha = 255 - static_cast<int32_t>((el * 207ULL) / kFadeDurationMs);
                if (alpha < 48) alpha = 48;
                scarlett::abi::SetEntityAlpha(base, c.handle, alpha, false);
                ++it;
                continue;
            }

            if (!c.fadeInComplete) {
                ULONGLONG el = (nowMs >= c.spawnMs) ? (nowMs - c.spawnMs) : 0ULL;
                if (el >= kFadeDurationMs) {
                    scarlett::abi::ResetEntityAlpha(base, c.handle);
                    c.fadeInComplete = true;
                } else if (el >= 50ULL) {
                    int32_t alpha = 64 + static_cast<int32_t>(((el - 50ULL) * 191ULL) / (kFadeDurationMs - 50ULL));
                    if (alpha > 255) alpha = 255;
                    scarlett::abi::SetEntityAlpha(base, c.handle, alpha, false);
                }
            }

            const AmbVehSnapshot& t = c.target;
            const ULONGLONG targetAgeMs = scarlett::abi::ElapsedMs(nowMs, t.rxMs);
            float dtRx = (nowMs >= t.rxMs)
                ? (std::max)(0.0f, (std::min)(0.75f, static_cast<float>(nowMs - t.rxMs) / 1000.0f))
                : 0.0f;
            float predX = t.x + t.vx * dtRx;
            float predY = t.y + t.vy * dtRx;
            float predZ = t.z + t.vz * dtRx;

            scarlett::abi::Vec3 actual = scarlett::abi::GetEntityCoords(base, c.handle, true);
            float errX = predX - actual.x;
            float errY = predY - actual.y;
            float errZ = predZ - actual.z;
            float distSq = errX * errX + errY * errY + errZ * errZ;
            const bool targetFresh = targetAgeMs < 300ULL;
            const bool targetUsable = targetAgeMs < 1500ULL;
            const bool inSmoothRecovery = (nowMs < c.smoothRecoveryUntilMs);

            if (t.truckAmbId != 0) {
                auto itTruck = followerVehs_.find(t.truckAmbId);
                if (itTruck != followerVehs_.end() && itTruck->second.handle.IsValid()) {
                    if (c.attachedTruckId != t.truckAmbId) {
                        scarlett::abi::AttachVehicleToTrailer(base, itTruck->second.handle, c.handle, 0.0f);
                        c.attachedTruckId = t.truckAmbId;
                        itTruck->second.attachedTrailerId = it->first;
                    }
                }
            } else if (t.trailerAmbId != 0) {
                auto itTrailer = followerVehs_.find(t.trailerAmbId);
                if (itTrailer != followerVehs_.end() && itTrailer->second.handle.IsValid()) {
                    if (c.attachedTrailerId != t.trailerAmbId) {
                        scarlett::abi::AttachVehicleToTrailer(base, c.handle, itTrailer->second.handle, 0.0f);
                        c.attachedTrailerId = t.trailerAmbId;
                        itTrailer->second.attachedTruckId = it->first;
                    }
                }
            }

            if (t.truckAmbId == 0 && (!c.hasRender || (!inSmoothRecovery && targetFresh && distSq > 64.0f))) {
                if (c.hasRender && scarlett::abi::ElapsedMs(nowMs, c.lastSnapLogMs) >= 1000ULL) {
                    c.lastSnapLogMs = nowMs;
                    char snapBuf[256];
                    std::snprintf(
                        snapBuf,
                        sizeof(snapBuf),
                        "[amb-veh] snap ambId=0x%X dist=%.2fm ageMs=%llu recovery=%d actual=(%.1f,%.1f,%.1f) tvel=(%.1f,%.1f,%.1f)",
                        it->first,
                        std::sqrt(distSq),
                        static_cast<unsigned long long>(scarlett::abi::ElapsedMs(nowMs, t.rxMs)),
                        inSmoothRecovery ? 1 : 0,
                        actual.x, actual.y, actual.z,
                        t.vx, t.vy, t.vz);
                    scarlett::trace::GlobalSyncTrace().Emit(
                        "amb_veh", "snap", hostId_, t.model64, it->first,
                        t.x, t.y, t.z, snapBuf);
                }
                scarlett::abi::SetEntityCoordsNoOffset(base, c.handle, predX, predY, predZ);
                scarlett::abi::SetEntityRotation(base, c.handle, t.pitch, t.roll, t.hdg, 2);
                scarlett::abi::SetEntityVelocity(base, c.handle, t.vx, t.vy, t.vz);
                c.hasRender = true;
            } else if (t.truckAmbId == 0 && targetUsable) {
                // Drive remote copies with target velocity plus a bounded pull. Keep
                // SET_VEHICLE_FORWARD_SPEED out of it: it fights the game's physics.
                const float pull = 3.0f;
                float vx = t.vx + (std::max)(-12.0f, (std::min)(12.0f, errX * pull));
                float vy = t.vy + (std::max)(-12.0f, (std::min)(12.0f, errY * pull));
                float vz = t.vz + (std::max)(-6.0f, (std::min)(6.0f, errZ * pull));
                scarlett::abi::SetEntityVelocity(base, c.handle, vx, vy, vz);
                scarlett::abi::Vec3 curRot = scarlett::abi::GetEntityRotation(base, c.handle, 2);
                float nextP = WrapRad(curRot.x + WrapRad(t.pitch - curRot.x) * 0.35f);
                float nextR = WrapRad(curRot.y + WrapRad(t.roll - curRot.y) * 0.35f);
                float nextY = WrapRad(curRot.z + WrapRad(t.hdg - curRot.z) * 0.35f);
                scarlett::abi::SetEntityRotation(base, c.handle, nextP, nextR, nextY, 2);
            }

            // Do not enable the engine on ambient follower copies. The host's
            // engine flag belongs to its local vehicle; here the engine would make
            // the seated ambient driver apply drag while we chase with velocity.
            bool wantEng = false;
            bool wantSiren = (t.flags & 2u) != 0;
            if (c.appliedEngineOn != wantEng) {
                scarlett::abi::SetVehicleEngineOn(base, c.handle, wantEng, true, false);
                c.appliedEngineOn = wantEng;
            }
            if (c.appliedSirenOn != wantSiren) {
                scarlett::abi::SetVehicleSiren(base, c.handle, wantSiren);
                c.appliedSirenOn = wantSiren;
            }
            if (std::abs(c.appliedEngHp - t.engHp) > 40) {
                scarlett::abi::SetVehicleEngineHealth(base, c.handle, static_cast<float>(t.engHp));
                c.appliedEngHp = t.engHp;
            }
            if (std::abs(c.appliedBodyHp - t.bodyHp) > 40) {
                scarlett::abi::SetVehicleBodyHealth(base, c.handle, static_cast<float>(t.bodyHp));
                c.appliedBodyHp = t.bodyHp;
            }
            if (c.appliedTyreMask != t.tyreMask) {
                for (int32_t w = 0; w < 8; ++w) {
                    uint8_t bit = static_cast<uint8_t>(1u << w);
                    bool wantBurst = (t.tyreMask & bit) != 0;
                    bool hadBurst = (c.appliedTyreMask & bit) != 0;
                    if (wantBurst && !hadBurst) scarlett::abi::SetVehicleTyreBurst(base, c.handle, w, true, 1000.0f);
                    else if (!wantBurst && hadBurst) scarlett::abi::SetVehicleTyreFixed(base, c.handle, w);
                }
                c.appliedTyreMask = t.tyreMask;
            }
            if (!t.customItems.empty()) {
                uint64_t ch = HashCustomItems(t.customItems);
                if (!c.appliedCustom || c.appliedCustomHash != ch) {
                    scarlett::abi::SyncVehicleCustomItems(
                        base, c.handle, t.customItems.data(), t.customItems.size());
                    c.appliedCustom = true;
                    c.appliedCustomHash = ch;
                    c.appliedSirenParts = false;
                }
            } else if (t.preset != 0 && c.appliedPreset != t.preset &&
                       scarlett::abi::ElapsedMs(nowMs, c.lastPresetTryMs) >= 2000ULL) {
                c.lastPresetTryMs = nowMs;
                if (scarlett::abi::ApplyVehiclePreset(base, c.handle, t.preset)) {
                    c.appliedPreset = t.preset;
                    c.appliedSirenParts = false;
                }
            }
            if (wantSiren &&
                (!c.appliedSirenParts ||
                 scarlett::abi::ElapsedMs(nowMs, c.lastSirenPartsMs) >= 2000ULL)) {
                scarlett::abi::ApplyVehicleSirenParts(base, c.handle);
                c.appliedSirenParts = true;
                c.lastSirenPartsMs = nowMs;
            }
            ++it;
        }
    }

    void TickFollowerPedsFastUnlocked(uintptr_t base, scarlett::abi::NativeHandle localPed, ULONGLONG nowMs) {
        for (auto it = followerPeds_.begin(); it != followerPeds_.end();) {
            FollowerPedClone& c = it->second;
            if (!c.handle.IsValid() || !scarlett::abi::DoesEntityExist(base, c.handle)) {
                it = followerPeds_.erase(it);
                continue;
            }
            if (c.fadingOut) {
                ULONGLONG el = (nowMs >= c.fadeOutStartMs) ? (nowMs - c.fadeOutStartMs) : 0ULL;
                if (el >= kFadeDurationMs) {
                    scarlett::trace::GlobalSyncTrace().Emit(
                        "amb_ped", "despawn", hostId_, c.target.model64, it->first,
                        c.target.x, c.target.y, c.target.z,
                        "reason=fade_complete ageMs=" + std::to_string(el));
                    scarlett::abi::SafeDeletePed(base, c.handle);
                    it = followerPeds_.erase(it);
                    continue;
                }
                int32_t alpha = 255 - static_cast<int32_t>((el * 207ULL) / kFadeDurationMs);
                if (alpha < 48) alpha = 48;
                scarlett::abi::SetEntityAlpha(base, c.handle, alpha, false);
                ++it;
                continue;
            }
            if (!c.fadeInComplete) {
                ULONGLONG el = (nowMs >= c.spawnMs) ? (nowMs - c.spawnMs) : 0ULL;
                if (el >= kFadeDurationMs) {
                    scarlett::abi::ResetEntityAlpha(base, c.handle);
                    c.fadeInComplete = true;
                } else if (el >= 50ULL) {
                    int32_t alpha = 64 + static_cast<int32_t>(((el - 50ULL) * 191ULL) / (kFadeDurationMs - 50ULL));
                    if (alpha > 255) alpha = 255;
                    scarlett::abi::SetEntityAlpha(base, c.handle, alpha, false);
                }
            }

            const AmbPedSnapshot& t = c.target;
            if ((t.flags & 1u) != 0) {
                if (!c.deadApplied) {
                    scarlett::abi::SetEntityHealth(base, c.handle, 0);
                    c.deadApplied = true;
                }
                ++it;
                continue;
            }

            if (!t.outfitItems.empty() && nowMs >= c.lastOutfitApplyMs) {
                uint64_t outfitHash = HashOutfitItems(t.outfitItems);
                if (c.appliedOutfitHash != outfitHash) {
                    if (c.outfitAttemptHash != outfitHash) {
                        c.outfitAttemptHash = outfitHash;
                        c.outfitAttempts = 0;
                    }
                    if (c.outfitAttempts < 3) {
                        c.lastOutfitApplyMs = nowMs + 500ULL;
                        if (scarlett::abi::ApplyPedOutfitItems(base, c.handle, t.outfitItems)) {
                            c.appliedOutfitHash = outfitHash;
                            c.outfitAttempts = 3;
                            char outfitBuf[96];
                            std::snprintf(outfitBuf, sizeof(outfitBuf), "items=%zu", t.outfitItems.size());
                            scarlett::trace::GlobalSyncTrace().Emit(
                                "amb_ped", "outfit_apply", hostId_, t.model64, it->first,
                                t.x, t.y, t.z, outfitBuf);
                        } else {
                            ++c.outfitAttempts;
                        }
                    }
                }
            }

            if ((t.flags & 0x10u) != 0 && t.vehAmbId == 0) {
                if (!c.appliedFlee && localPed.IsValid()) {
                    scarlett::abi::TaskFleePed(base, c.handle, localPed, 0, 0);
                    c.appliedFlee = true;
                }
                ++it;
                continue;
            }
            c.appliedFlee = false;

            if (t.scenario != 0 && t.vehAmbId == 0) {
                if (c.appliedScenario != t.scenario) {
                    scarlett::abi::TaskStartScenarioInPlace(base, c.handle, t.scenario);
                    c.appliedScenario = t.scenario;
                }
                ++it;
                continue;
            }
            c.appliedScenario = 0;

            if ((t.flags & 2u) != 0 && t.vehAmbId != 0) {
                auto itV = followerVehs_.find(t.vehAmbId);
                if (itV != followerVehs_.end() && itV->second.handle.IsValid()) {
                    if (!c.seatedInVeh || c.seatedVehAmbId != t.vehAmbId) {
                        int32_t chosenSeat = -99;
                        if (t.seat >= -1 && t.seat <= 3 &&
                            scarlett::abi::IsVehicleSeatFree(base, itV->second.handle, t.seat)) {
                            chosenSeat = t.seat;
                        } else if (scarlett::abi::IsVehicleSeatFree(base, itV->second.handle, -1)) {
                            chosenSeat = -1;
                        } else {
                            for (int32_t s = 0; s <= 3; ++s) {
                                if (scarlett::abi::IsVehicleSeatFree(base, itV->second.handle, s)) {
                                    chosenSeat = s;
                                    break;
                                }
                            }
                        }
                        if (chosenSeat >= -1) {
                            scarlett::abi::SetPedIntoVehicle(base, c.handle, itV->second.handle, chosenSeat);
                            scarlett::abi::ClearPedTasksImmediately(base, c.handle);
                            c.seatedInVeh = true;
                            c.seatedVehAmbId = t.vehAmbId;
                        }
                    }
                    ++it;
                    continue;
                }
            }

            c.seatedInVeh = false;
            c.seatedVehAmbId = 0;

            float dtRx = (nowMs >= t.rxMs)
                ? (std::max)(0.0f, (std::min)(0.25f, static_cast<float>(nowMs - t.rxMs) / 1000.0f))
                : 0.0f;
            float tx = t.x + t.vx * dtRx;
            float ty = t.y + t.vy * dtRx;
            float tz = t.z + t.vz * dtRx;

            scarlett::abi::Vec3 cur = scarlett::abi::GetEntityCoords(base, c.handle, false);
            float dx = tx - cur.x;
            float dy = ty - cur.y;
            float dz = tz - cur.z;
            float distSq = dx * dx + dy * dy + dz * dz;
            const bool targetFresh = scarlett::abi::ElapsedMs(nowMs, t.rxMs) < 300ULL;
            const bool inSmoothRecovery = (nowMs < c.smoothRecoveryUntilMs);
            if (distSq > 16.0f && !inSmoothRecovery && targetFresh) {
                if (scarlett::abi::ElapsedMs(nowMs, c.lastSnapLogMs) >= 1000ULL) {
                    c.lastSnapLogMs = nowMs;
                    char snapBuf[192];
                    std::snprintf(
                        snapBuf,
                        sizeof(snapBuf),
                        "[amb-ped] snap ambId=0x%X dist=%.2fm ageMs=%llu recovery=%d",
                        it->first,
                        std::sqrt(distSq),
                        static_cast<unsigned long long>(scarlett::abi::ElapsedMs(nowMs, t.rxMs)),
                        inSmoothRecovery ? 1 : 0);
                    scarlett::trace::GlobalSyncTrace().Emit(
                        "amb_ped", "snap", hostId_, t.model64, it->first,
                        t.x, t.y, t.z, snapBuf);
                }
                scarlett::abi::SetEntityCoordsNoOffset(base, c.handle, tx, ty, tz);
                scarlett::abi::SetEntityHeading(base, c.handle, t.hdg);
            } else if (targetFresh) {
                float speed2d = std::sqrt(t.vx * t.vx + t.vy * t.vy);
                if (speed2d > 0.35f) {
                    if (scarlett::abi::ElapsedMs(nowMs, c.lastGaitMs) >= 350ULL) {
                        c.lastGaitMs = nowMs;
                        float blend = (speed2d > 3.2f) ? 2.0f : 1.0f;
                        scarlett::abi::TaskGoStraightToCoord(base, c.handle, tx, ty, tz, blend, 1200, t.hdg, false);
                    }
                } else if (distSq > 0.35f) {
                    scarlett::abi::SetEntityCoordsNoOffset(base, c.handle,
                        cur.x + dx * 0.25f, cur.y + dy * 0.25f, cur.z + dz * 0.25f);
                    scarlett::abi::SetEntityHeading(base, c.handle, t.hdg);
                }
            }
            ++it;
        }
    }

    void ProbeFollowerHitsUnlocked(
        uintptr_t base,
        scarlett::abi::NativeHandle localPed,
        scarlett::abi::NativeHandle localVehicle,
        uint32_t localWeaponHash,
        const std::string& selfId,
        ULONGLONG nowMs,
        std::vector<std::string>& outUdpPackets) {
        (void)nowMs;
        for (auto& kv : followerPeds_) {
            FollowerPedClone& c = kv.second;
            if (c.fadingOut || c.deadApplied || !c.handle.IsValid() ||
                !scarlett::abi::DoesEntityExist(base, c.handle)) {
                continue;
            }
            bool hitByPed = scarlett::abi::HasEntityBeenDamagedByEntity(base, c.handle, localPed, true, true);
            bool hitByVeh = localVehicle.IsValid() &&
                scarlett::abi::HasEntityBeenDamagedByEntity(base, c.handle, localVehicle, true, true);
            if (!hitByPed && !hitByVeh) continue;

            scarlett::abi::ClearEntityLastDamageEntity(base, c.handle);
            int32_t curHp = scarlett::abi::GetEntityHealth(base, c.handle);
            bool deadNow = (curHp <= 0) || scarlett::abi::IsPedDeadOrDying(base, c.handle);
            int32_t dmg = (c.lastObservedHp > curHp) ? (c.lastObservedHp - (std::max)(0, curHp)) : 35;
            if (dmg < 10) dmg = 25;
            c.lastObservedHp = (std::max)(0, curHp);
            if (deadNow) c.deadApplied = true;

            char pkt[128];
            std::snprintf(pkt, sizeof(pkt), "AMB_HIT:%s|P|%x|%d|0x%08x|%u",
                selfId.c_str(), c.target.ambId, dmg, localWeaponHash, deadNow ? 1u : 0u);
            outUdpPackets.push_back(pkt);
        }

        for (auto& kv : followerVehs_) {
            FollowerVehClone& v = kv.second;
            if (v.fadingOut || !v.handle.IsValid() || !scarlett::abi::DoesEntityExist(base, v.handle)) {
                continue;
            }
            bool hitByLocal = scarlett::abi::HasEntityBeenDamagedByEntity(base, v.handle, localPed, true, true) ||
                (localVehicle.IsValid() && scarlett::abi::HasEntityBeenDamagedByEntity(base, v.handle, localVehicle, true, true));

            uint8_t curTyres = 0;
            for (int32_t w = 0; w < 8; ++w) {
                if (scarlett::abi::IsVehicleTyreBurst(base, v.handle, w, false)) {
                    curTyres |= static_cast<uint8_t>(1u << w);
                }
            }
            uint8_t newTyres = static_cast<uint8_t>(curTyres & ~v.probeTyreMask);
            int32_t curEng = static_cast<int32_t>(scarlett::abi::GetVehicleEngineHealth(base, v.handle));
            int32_t engDrop = (v.probeEngHp > curEng + 60) ? (v.probeEngHp - curEng) : 0;

            if ((hitByLocal && (engDrop > 0 || newTyres != 0)) || newTyres != 0) {
                scarlett::abi::ClearEntityLastDamageEntity(base, v.handle);
                v.probeTyreMask = curTyres;
                v.probeEngHp = curEng;
                char pkt[128];
                std::snprintf(pkt, sizeof(pkt), "AMB_HIT:%s|V|%x|%d|0|%u",
                    selfId.c_str(), v.target.ambId, engDrop, static_cast<unsigned int>(newTyres));
                outUdpPackets.push_back(pkt);
            } else if (hitByLocal) {
                scarlett::abi::ClearEntityLastDamageEntity(base, v.handle);
            }
        }
    }
};

}  // namespace scarlett::ambient
