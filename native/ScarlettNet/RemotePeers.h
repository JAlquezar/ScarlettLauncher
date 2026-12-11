// SPDX-License-Identifier: Apache-2.0
// Clean-room 3D remote peer ped lifecycle manager for ScarlettNet.asi v2.3.
#pragma once

#include "GameAbi.h"
#include "NametagOverlay.h"
#include "NativeI18n.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <map>
#include <mutex>
#include <string>
#include <vector>

namespace scarlett::peers {

enum class SpawnStage {
    Idle,
    WaitingSpawn,
    Active,
    DeadRespawnWait,
};

struct RemotePeer {
    std::string id;
    std::string displayName;
    float targetX = 0.0f;
    float targetY = 0.0f;
    float targetZ = 0.0f;
    float targetHeadingRad = 0.0f;
    float velX = 0.0f;
    float velY = 0.0f;
    float velZ = 0.0f;
    uint64_t vehModel = 0;
    uint64_t requestedModel64 = 0;
    uint64_t activeModel64 = 0;
    int32_t wantedLevel = 0;
    ULONGLONG lastPacketMs = 0;

    SpawnStage stage = SpawnStage::Idle;
    uint64_t asyncTaskPtr = 0;
    float spawnX = 0.0f;
    float spawnY = 0.0f;
    float spawnZ = 0.0f;
    ULONGLONG spawnReqMs = 0;
    ULONGLONG deadSinceMs = 0;
    ULONGLONG lastTaskMs = 0;
    ULONGLONG nextRetryMs = 0;
    ULONGLONG lastDiagLogMs = 0;
    ULONGLONG lastW2sDiagMs = 0;
    int w2sDiagCount = 0;
    float lastTaskTargetX = 0.0f;
    float lastTaskTargetY = 0.0f;
    float lastTaskTargetZ = 0.0f;
    int32_t cachedMaxHealth = 200;
    int32_t blipHandle = 0;
    bool blipIsCoord = false;
    bool avoidSampling = false;
    scarlett::abi::NativeHandle ped{};

    // Phase 5 (v2.12.0): OneSync-style prediction, vehicles and wardrobe/weapon sync.
    float packetVelX = 0.0f;
    float packetVelY = 0.0f;
    float packetVelZ = 0.0f;
    bool hasWireVelocity = false;
    float quatW = 1.0f;
    float quatX = 0.0f;
    float quatY = 0.0f;
    float quatZ = 0.0f;
    int32_t seat = scarlett::abi::kNoSeat;
    uint32_t vehNetId = 0;
    uint32_t weaponHash = 0;
    uint32_t givenWeaponHash = 0;
    uint32_t appliedWeaponHash = 0;
    int32_t syncedHealth = 200;
    scarlett::abi::NativeHandle vehicle{};
    bool vehicleIsShared = false;
    uint64_t vehicleModel = 0;
    uint64_t vehSpawnTask = 0;
    ULONGLONG vehSpawnMs = 0;
    bool vehSpawnQueued = false;
    int32_t appliedSeat = scarlett::abi::kNoSeat;
    ULONGLONG lastSeatApplyMs = 0;
    float renderX = 0.0f;
    float renderY = 0.0f;
    float renderZ = 0.0f;
    float renderHdg = 0.0f;
    float lastRenderMs = 0.0f;
    bool hasRender = false;
    bool vehicleNeedsRespawn = false;
    bool vehModelRejected = false;
    uint64_t vehModelRejectedFor = 0;
    bool appliedInvincible = false;

    // Phase 6 (v2.14.0): Full rotation/velocity, combat damage sync, armor & outfit sync.
    float rotPitch = 0.0f;
    float rotRoll = 0.0f;
    float rotYaw = 0.0f;
    bool hasRot3 = false;
    bool isShooting = false;
    int32_t armour = 0;
    int32_t lastObservedHp = 0;
    ULONGLONG lastHitSentMs = 0;
    ULONGLONG lastModelChangeMs = 0;
    ULONGLONG lastWeaponGiveMs = 0;
    uint32_t pendingOutfitHash = 0;
    uint32_t appliedOutfitHash = 0;
    float renderPitch = 0.0f;
    float renderRoll = 0.0f;
    float renderYaw = 0.0f;
};

struct PeerSyncSample {
    std::string id;
    std::string displayName;
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    float headingRad = 0.0f;
    float velX = 0.0f;
    float velY = 0.0f;
    float velZ = 0.0f;
    float quatW = 1.0f;
    float quatX = 0.0f;
    float quatY = 0.0f;
    float quatZ = 0.0f;
    uint64_t vehModel = 0;
    uint64_t pedModel = 0;
    int32_t wantedLevel = 0;
    int32_t seat = scarlett::abi::kNoSeat;
    uint32_t vehNetId = 0;
    uint32_t weaponHash = 0;
    int32_t health = 200;
    bool hasWireVelocity = false;
    bool hasVehicleFields = false;
    float rotPitch = 0.0f;
    float rotRoll = 0.0f;
    float rotYaw = 0.0f;
    bool hasRot3 = false;
    bool isShooting = false;
    int32_t armour = 0;
    ULONGLONG nowMs = 0;
};

struct PeerHitOut {
    std::string victimId;
    uint32_t weaponHash = 0;
    int32_t damage = 0;
};

struct PeerEvent {
    std::string kind;
    std::string text;
    bool broadcastUdp = false;
};

class RemotePeerManager {
public:
    static constexpr size_t kMaxRemotePeers = 32;
    static constexpr ULONGLONG kPeerTimeoutMs = 12000;
    static constexpr float kSpawnRangeMeters = 250.0f;

    void OnSyncPacket(const PeerSyncSample& s) {
        if (s.id.empty() || !std::isfinite(s.x) || !std::isfinite(s.y) || !std::isfinite(s.z)) {
            return;
        }
        std::lock_guard<std::mutex> lock(mu_);
        auto it = peers_.find(s.id);
        if (it == peers_.end()) {
            if (peers_.size() >= kMaxRemotePeers) {
                return;
            }
            RemotePeer peer{};
            peer.id = s.id;
            peer.displayName = ResolveDisplayName(s.id, s.displayName);
            peer.targetX = s.x;
            peer.targetY = s.y;
            peer.targetZ = s.z;
            peer.targetHeadingRad = std::isfinite(s.headingRad) ? s.headingRad : 0.0f;
            peer.vehModel = s.vehModel;
            peer.requestedModel64 = s.pedModel;
            peer.wantedLevel = (std::max)(0, (std::min)(5, s.wantedLevel));
            peer.lastPacketMs = s.nowMs;
            if (s.hasWireVelocity) {
                peer.packetVelX = s.velX;
                peer.packetVelY = s.velY;
                peer.packetVelZ = s.velZ;
                peer.hasWireVelocity = true;
                ClampPeerVelocity(peer);
            }
            ApplyExtraFields(peer, s);
            peers_.emplace(s.id, peer);
            pendingEvents_.push_back(PeerEvent{"join", peer.displayName, false});
            char syncLog[224];
            std::snprintf(
                syncLog,
                sizeof(syncLog),
                "Remote peer syncing via UDP: %s at (%.1f, %.1f, %.1f)",
                s.id.c_str(),
                s.x,
                s.y,
                s.z);
            pendingLogs_.push_back(syncLog);
            return;
        }

        RemotePeer& existing = it->second;
        if (!s.displayName.empty()) {
            existing.displayName = s.displayName;
        }
        if (s.pedModel != 0) {
            existing.requestedModel64 = s.pedModel;
        }
        if (s.hasWireVelocity) {
            existing.packetVelX = s.velX;
            existing.packetVelY = s.velY;
            existing.packetVelZ = s.velZ;
            existing.hasWireVelocity = true;
            ClampPeerVelocity(existing);
        } else if (s.nowMs > existing.lastPacketMs) {
            float dt = static_cast<float>(s.nowMs - existing.lastPacketMs) / 1000.0f;
            if (dt >= 0.015f && dt <= 1.0f) {
                float vx = (s.x - existing.targetX) / dt;
                float vy = (s.y - existing.targetY) / dt;
                float vz = (s.z - existing.targetZ) / dt;
                existing.packetVelX = existing.packetVelX * 0.55f + vx * 0.45f;
                existing.packetVelY = existing.packetVelY * 0.55f + vy * 0.45f;
                existing.packetVelZ = existing.packetVelZ * 0.55f + vz * 0.45f;
                ClampPeerVelocity(existing);
            } else if (dt > 1.0f) {
                existing.packetVelX = 0.0f;
                existing.packetVelY = 0.0f;
                existing.packetVelZ = 0.0f;
            }
        }
        existing.wantedLevel = (std::max)(0, (std::min)(5, s.wantedLevel));
        existing.targetX = s.x;
        existing.targetY = s.y;
        existing.targetZ = s.z;
        existing.targetHeadingRad = std::isfinite(s.headingRad) ? s.headingRad : existing.targetHeadingRad;
        ApplyExtraFields(existing, s);
        existing.lastPacketMs = s.nowMs;
    }

    int32_t GetMaxRemoteWantedLevel(std::string& outSourceName) {
        std::lock_guard<std::mutex> lock(mu_);
        int32_t bestNonBot = 0;
        std::string bestNonBotName;
        int32_t bestAny = 0;
        std::string bestAnyName;
        for (const auto& kv : peers_) {
            int32_t w = kv.second.wantedLevel;
            if (w <= 0) continue;
            bool isBot = (kv.first.rfind("scarlett-bot", 0) == 0);
            if (!isBot && w > bestNonBot) {
                bestNonBot = w;
                bestNonBotName = kv.second.displayName;
            }
            if (w > bestAny) {
                bestAny = w;
                bestAnyName = kv.second.displayName;
            }
        }
        if (bestNonBot > 0) {
            outSourceName = bestNonBotName;
            return bestNonBot;
        }
        outSourceName = bestAnyName;
        return bestAny;
    }

    bool HasPendingSpawns() {
        std::lock_guard<std::mutex> lock(mu_);
        for (const auto& kv : peers_) {
            if (kv.second.stage == SpawnStage::Idle) return true;
        }
        return false;
    }

    bool OwnsPed(const scarlett::abi::NativeHandle& h) {
        if (!h.IsValid()) return false;
        std::lock_guard<std::mutex> lock(mu_);
        for (const auto& kv : peers_) {
            if (kv.second.ped == h) return true;
        }
        return false;
    }

    // Executes strictly on the RAGE 9 script thread (inside SEH RunGuarded).
    void Tick(
        uintptr_t base,
        scarlett::abi::NativeHandle localPed,
        scarlett::abi::Vec3 localPos,
        const std::string& localPlayerName,
        uint64_t fallbackPedModel64,
        ULONGLONG nowMs,
        int32_t pedTaskTypeId,
        std::vector<scarlett::ui::NametagItem>& outNametags,
        bool pvpAllowed = true,
        scarlett::abi::NativeHandle localVehicle = {},
        uint32_t localVehNetId = 0,
        uint32_t localWeaponHash = 0,
        bool localShootingOrRecentFire = false) {
        outNametags.clear();
        std::lock_guard<std::mutex> lock(mu_);

        for (auto it = peers_.begin(); it != peers_.end();) {
            RemotePeer& peer = it->second;
            if (nowMs - peer.lastPacketMs > kPeerTimeoutMs) {
                if (peer.blipHandle != 0) {
                    scarlett::abi::RemoveBlip(base, peer.blipHandle);
                }
                if (peer.vehicle.IsValid() && !peer.vehicleIsShared) {
                    scarlett::abi::SafeDeleteVehicle(base, peer.vehicle);
                }
                if (peer.ped.IsValid()) {
                    scarlett::abi::SafeDeletePed(base, peer.ped);
                }
                pendingEvents_.push_back(PeerEvent{"leave", peer.displayName, false});
                pendingLogs_.push_back("Despawned remote peer (timeout): " + peer.id);
                it = peers_.erase(it);
                continue;
            }

            TickSinglePeer(
                base, localPed, localPos, localPlayerName, fallbackPedModel64, nowMs, pedTaskTypeId,
                peer, outNametags, pvpAllowed, localVehicle, localVehNetId, localWeaponHash, localShootingOrRecentFire);
            ++it;
        }
    }

    void OnOutfitPacket(const std::string& peerId, uint32_t itemHash) {
        if (peerId.empty() || itemHash == 0) return;
        std::lock_guard<std::mutex> lock(mu_);
        auto it = peers_.find(peerId);
        if (it == peers_.end()) return;
        it->second.pendingOutfitHash = itemHash;
        it->second.appliedOutfitHash = 0;
    }

    scarlett::abi::NativeHandle FindPeerPedById(const std::string& peerId) {
        std::lock_guard<std::mutex> lock(mu_);
        auto it = peers_.find(peerId);
        return (it != peers_.end()) ? it->second.ped : scarlett::abi::NativeHandle{};
    }

    uint32_t TryFindOwnedVehicleNetId(const scarlett::abi::NativeHandle& veh) {
        if (!veh.IsValid()) return 0;
        std::lock_guard<std::mutex> lock(mu_);
        for (const auto& kv : peers_) {
            if (!kv.second.vehicleIsShared && kv.second.vehNetId != 0 && kv.second.vehicle == veh) {
                return kv.second.vehNetId;
            }
        }
        return 0;
    }

    void DrainOutgoingHits(std::vector<PeerHitOut>& out) {
        std::lock_guard<std::mutex> lock(mu_);
        if (pendingHits_.empty()) return;
        out.insert(out.end(), pendingHits_.begin(), pendingHits_.end());
        pendingHits_.clear();
    }

    bool FindNearbyDownedPeer(
        const scarlett::abi::Vec3& localPos,
        float maxDistMeters,
        std::string& outPeerId,
        std::string& outDisplayName) {
        std::lock_guard<std::mutex> lock(mu_);
        float bestDistSq = maxDistMeters * maxDistMeters;
        bool found = false;
        for (const auto& kv : peers_) {
            const RemotePeer& p = kv.second;
            if (p.stage != SpawnStage::DeadRespawnWait || !p.ped.IsValid()) continue;
            float dx = p.targetX - localPos.x;
            float dy = p.targetY - localPos.y;
            float dz = p.targetZ - localPos.z;
            float dSq = dx * dx + dy * dy + dz * dz;
            if (dSq <= bestDistSq) {
                bestDistSq = dSq;
                outPeerId = kv.first;
                outDisplayName = p.displayName;
                found = true;
            }
        }
        return found;
    }

    bool RevivePeerImmediate(uintptr_t base, const std::string& peerId, std::string& outName) {
        std::lock_guard<std::mutex> lock(mu_);
        auto it = peers_.find(peerId);
        if (it == peers_.end() || it->second.stage != SpawnStage::DeadRespawnWait) {
            return false;
        }
        RemotePeer& peer = it->second;
        outName = peer.displayName;
        if (peer.ped.IsValid() && scarlett::abi::DoesEntityExist(base, peer.ped)) {
            scarlett::abi::ResurrectPed(base, peer.ped);
            int32_t hp = (peer.cachedMaxHealth > 0) ? peer.cachedMaxHealth : 200;
            scarlett::abi::SetEntityHealth(base, peer.ped, hp);
            scarlett::abi::ClearPedTasksImmediately(base, peer.ped);
            peer.stage = SpawnStage::Active;
            peer.deadSinceMs = 0;
        } else {
            peer.stage = SpawnStage::Idle;
            peer.nextRetryMs = 0;
        }
        pendingLogs_.push_back("Revived remote peer: " + outName);
        return true;
    }

    void BuildScoreboardRows(
        const std::string& localName,
        int32_t localWanted,
        const scarlett::abi::Vec3& localPos,
        std::vector<scarlett::ui::ScoreboardRow>& outRows) {
        outRows.clear();
        scarlett::ui::ScoreboardRow selfRow{};
        selfRow.name = localName.empty() ? scarlett::i18n::Tr("You", "T\xC3\xBA") : localName;
        selfRow.detail = scarlett::i18n::Tr("You (Local)", "T\xC3\xBA (Local)");
        selfRow.wantedLevel = localWanted;
        selfRow.isSelf = true;
        outRows.push_back(std::move(selfRow));

        std::lock_guard<std::mutex> lock(mu_);
        for (const auto& kv : peers_) {
            const RemotePeer& p = kv.second;
            float dx = p.targetX - localPos.x;
            float dy = p.targetY - localPos.y;
            float dz = p.targetZ - localPos.z;
            float dist = std::sqrt(dx * dx + dy * dy + dz * dz);
            char det[64];
            if (p.stage == SpawnStage::DeadRespawnWait) {
                std::snprintf(det, sizeof(det), scarlett::i18n::Tr("KO \xC2\xB7 %.0fm", "Ca\xC3\xAD" "do \xC2\xB7 %.0fm"), dist);
            } else {
                std::snprintf(det, sizeof(det), "%.0fm", dist);
            }
            scarlett::ui::ScoreboardRow row{};
            row.name = p.displayName;
            row.detail = det;
            row.wantedLevel = p.wantedLevel;
            row.isBot = (kv.first.rfind("scarlett-bot", 0) == 0);
            row.dead = (p.stage == SpawnStage::DeadRespawnWait);
            outRows.push_back(std::move(row));
        }
    }

    void DrainEvents(std::vector<PeerEvent>& out) {
        std::lock_guard<std::mutex> lock(mu_);
        if (pendingEvents_.empty()) return;
        out.insert(out.end(), pendingEvents_.begin(), pendingEvents_.end());
        pendingEvents_.clear();
    }

    void CleanupAll(uintptr_t base) {
        std::lock_guard<std::mutex> lock(mu_);
        for (auto& kv : peers_) {
            if (kv.second.blipHandle != 0) {
                scarlett::abi::RemoveBlip(base, kv.second.blipHandle);
            }
            if (kv.second.vehicle.IsValid() && !kv.second.vehicleIsShared) {
                scarlett::abi::SafeDeleteVehicle(base, kv.second.vehicle);
            }
            if (kv.second.ped.IsValid()) {
                scarlett::abi::SafeDeletePed(base, kv.second.ped);
            }
        }
        peers_.clear();
        pendingLogs_.push_back("Cleared all remote 3D peer peds.");
    }

    void DrainLogs(std::vector<std::string>& out) {
        std::lock_guard<std::mutex> lock(mu_);
        if (pendingLogs_.empty()) return;
        out.insert(out.end(), pendingLogs_.begin(), pendingLogs_.end());
        pendingLogs_.clear();
    }

private:
    static std::string ResolveDisplayName(const std::string& peerId, const std::string& incoming) {
        if (!incoming.empty()) return incoming;
        if (peerId.rfind("scarlett-bot", 0) == 0) return "ScarlettBot";
        return (peerId.size() > 14) ? peerId.substr(0, 14) : peerId;
    }

    static float WrapRadians(float value) {
        constexpr float kTwoPi = 6.28318530718f;
        while (value > 3.14159265359f) value -= kTwoPi;
        while (value < -3.14159265359f) value += kTwoPi;
        return value;
    }

    static bool IsFinite3(float x, float y, float z) {
        return std::isfinite(x) && std::isfinite(y) && std::isfinite(z);
    }

    static void ClampPeerVelocity(RemotePeer& peer) {
        if (!IsFinite3(peer.packetVelX, peer.packetVelY, peer.packetVelZ)) {
            peer.packetVelX = 0.0f;
            peer.packetVelY = 0.0f;
            peer.packetVelZ = 0.0f;
            return;
        }
        constexpr float kMaxPredictSpeed = 80.0f;  // m/s
        float speed = std::sqrt(
            peer.packetVelX * peer.packetVelX +
            peer.packetVelY * peer.packetVelY +
            peer.packetVelZ * peer.packetVelZ);
        if (speed > kMaxPredictSpeed && speed > 0.001f) {
            float scale = kMaxPredictSpeed / speed;
            peer.packetVelX *= scale;
            peer.packetVelY *= scale;
            peer.packetVelZ *= scale;
        }
    }

    static void ApplyExtraFields(RemotePeer& peer, const PeerSyncSample& s) {
        if (IsFinite3(s.quatX, s.quatY, s.quatZ) && std::isfinite(s.quatW)) {
            peer.quatW = s.quatW;
            peer.quatX = s.quatX;
            peer.quatY = s.quatY;
            peer.quatZ = s.quatZ;
        }
        peer.weaponHash = s.weaponHash;
        if (s.health >= 0) {
            peer.syncedHealth = s.health;
        }
        peer.isShooting = s.isShooting;
        peer.armour = s.armour;
        if (s.hasRot3 && IsFinite3(s.rotPitch, s.rotRoll, s.rotYaw)) {
            peer.rotPitch = s.rotPitch;
            peer.rotRoll = s.rotRoll;
            peer.rotYaw = s.rotYaw;
            peer.hasRot3 = true;
        }
        if (!s.hasVehicleFields) {
            return;
        }
        if (s.vehModel != peer.vehModel || s.vehNetId != peer.vehNetId) {
            peer.vehicleNeedsRespawn = true;
        }
        if (s.seat != peer.seat) {
            peer.appliedSeat = scarlett::abi::kNoSeat;
        }
        peer.seat = s.seat;
        peer.vehNetId = s.vehNetId;
        peer.vehModel = s.vehModel;
    }

    static void ApplyPeerWeapon(uintptr_t base, int32_t pedTaskTypeId, ULONGLONG nowMs, RemotePeer& peer) {
        if (!peer.ped.IsValid() || peer.weaponHash == 0) {
            return;
        }
        if (peer.weaponHash == peer.appliedWeaponHash && scarlett::abi::HasPedGotWeapon(base, peer.ped, peer.weaponHash)) {
            return;
        }
        if (!scarlett::abi::IsWeaponValid(base, peer.weaponHash)) {
            peer.appliedWeaponHash = peer.weaponHash;
            return;
        }
        if (scarlett::abi::HasPedGotWeapon(base, peer.ped, peer.weaponHash)) {
            scarlett::abi::SetCurrentPedWeapon(base, peer.ped, peer.weaponHash, true);
            peer.givenWeaponHash = peer.weaponHash;
            peer.appliedWeaponHash = peer.weaponHash;
            return;
        }
        if (pedTaskTypeId >= 0 && (peer.givenWeaponHash != peer.weaponHash || (nowMs - peer.lastWeaponGiveMs >= 1000))) {
            uint64_t task = scarlett::abi::GiveWeaponToPedAsync(base, peer.ped, peer.weaponHash, 120, pedTaskTypeId);
            peer.lastWeaponGiveMs = nowMs;
            if (task != 0) {
                peer.givenWeaponHash = peer.weaponHash;
            }
        }
    }

    static void ApplyPeerOutfit(uintptr_t base, RemotePeer& peer) {
        if (!peer.ped.IsValid() || peer.pendingOutfitHash == 0 || peer.pendingOutfitHash == peer.appliedOutfitHash) {
            return;
        }
        int step = 0;
        uint32_t fillRc = 0;
        bool ok = scarlett::abi::DressPedLiveItem(base, peer.ped, peer.pendingOutfitHash, step, fillRc);
        if (!ok) {
            uint32_t coll = scarlett::abi::RequestOutfitCollection(base);
            if (scarlett::abi::IsValidOutfitCollection(coll)) {
                scarlett::abi::CopyPedOutfitToCollection(base, peer.ped, coll);
                if (scarlett::abi::InsertOutfitCollectionItem(base, coll, peer.pendingOutfitHash)) {
                    ok = scarlett::abi::ForceApplyOutfitAndOverridesFromCollection(base, coll, peer.ped);
                    if (!ok) {
                        ok = scarlett::abi::ForceApplyOutfitFromCollection(base, coll, peer.ped);
                    }
                }
                scarlett::abi::ReleaseOutfitCollection(base, coll);
            }
        }
        peer.appliedOutfitHash = peer.pendingOutfitHash;
    }

    scarlett::abi::NativeHandle FindSharedVehicleUnlocked(
        uint32_t vehNetId,
        const std::string& excludeId,
        scarlett::abi::NativeHandle localVehicle,
        uint32_t localVehNetId) const {
        if (vehNetId == 0) return scarlett::abi::NativeHandle{};
        if (localVehicle.IsValid() && localVehNetId == vehNetId) {
            return localVehicle;
        }
        for (const auto& kv : peers_) {
            if (kv.first != excludeId &&
                kv.second.vehNetId == vehNetId &&
                kv.second.vehicle.IsValid() &&
                !kv.second.vehicleIsShared) {
                return kv.second.vehicle;
            }
        }
        return scarlett::abi::NativeHandle{};
    }

    static scarlett::abi::Vec3 ResolveNametagAnchor(
        uintptr_t base,
        const RemotePeer& peer,
        const scarlett::abi::Vec3& feet) {
        scarlett::abi::Vec3 bone = scarlett::abi::GetPedBoneCoords(
            base, peer.ped, scarlett::abi::kBoneHead, 0.0f, 0.0f, 0.0f);
        bool boneOk = IsFinite3(bone.x, bone.y, bone.z) &&
            std::fabs(bone.x - feet.x) < 3.0f &&
            std::fabs(bone.y - feet.y) < 3.0f &&
            std::fabs(bone.z - feet.z) < 3.0f &&
            bone.z > (feet.z - 0.30f);
        if (boneOk) {
            return scarlett::abi::Vec3{bone.x, bone.y, bone.z, 0.0f};
        }
        return scarlett::abi::Vec3{feet.x, feet.y, feet.z + 1.05f, 0.0f};
    }

    // Phase 5: spawns/streams one vehicle entity per remote peer, seats the ped and
    // interpolates position/heading with capped dead-reckoning (OneSync-style prediction).
    bool TickPeerVehicle(
        uintptr_t base,
        const scarlett::abi::Vec3& localPos,
        ULONGLONG nowMs,
        int32_t pedTaskTypeId,
        RemotePeer& peer,
        std::vector<scarlett::ui::NametagItem>& outNametags,
        scarlett::abi::NativeHandle localVehicle,
        uint32_t localVehNetId) {
        if (peer.seat < 0 || peer.vehModel == 0) {
            if (peer.vehicle.IsValid() && !peer.vehicleIsShared) {
                scarlett::abi::SafeDeleteVehicle(base, peer.vehicle);
            }
            peer.vehicle = scarlett::abi::NativeHandle{};
            peer.vehicleIsShared = false;
            peer.vehSpawnTask = 0;
            peer.vehSpawnQueued = false;
            peer.appliedSeat = scarlett::abi::kNoSeat;
            peer.hasRender = false;
            return false;
        }

        // A rejected model stays on foot until the peer switches vehicle model.
        if (peer.vehModelRejectedFor != 0 && peer.vehModelRejectedFor == peer.vehModel) {
            peer.seat = scarlett::abi::kNoSeat;
            peer.hasRender = false;
            return false;
        }

        if (peer.vehicleNeedsRespawn) {
            peer.vehicleNeedsRespawn = false;
            if (peer.vehicle.IsValid() && !peer.vehicleIsShared) {
                scarlett::abi::SafeDeleteVehicle(base, peer.vehicle);
            }
            peer.vehicle = scarlett::abi::NativeHandle{};
            peer.vehicleIsShared = false;
            peer.vehSpawnTask = 0;
            peer.vehSpawnQueued = false;
            peer.appliedSeat = scarlett::abi::kNoSeat;
            peer.hasRender = false;
        }

        if (peer.vehicle.IsValid() && !scarlett::abi::DoesEntityExist(base, peer.vehicle)) {
            peer.vehicle = scarlett::abi::NativeHandle{};
            peer.vehicleIsShared = false;
            peer.vehSpawnTask = 0;
            peer.vehSpawnQueued = false;
            peer.appliedSeat = scarlett::abi::kNoSeat;
            peer.hasRender = false;
        }

        if (!peer.vehicle.IsValid() && peer.seat >= 0 && peer.vehNetId != 0) {
            scarlett::abi::NativeHandle sharedVeh = FindSharedVehicleUnlocked(
                peer.vehNetId, peer.id, localVehicle, localVehNetId);
            if (sharedVeh.IsValid() && scarlett::abi::DoesEntityExist(base, sharedVeh)) {
                peer.vehicle = sharedVeh;
                peer.vehicleIsShared = true;
                peer.vehSpawnTask = 0;
                peer.vehSpawnQueued = false;
                peer.appliedSeat = scarlett::abi::kNoSeat;
                peer.hasRender = false;
            }
        }

        if (!peer.vehicle.IsValid()) {
            float dx = peer.targetX - localPos.x;
            float dy = peer.targetY - localPos.y;
            float dist2d = std::sqrt(dx * dx + dy * dy);
            if (dist2d > kSpawnRangeMeters || pedTaskTypeId < 0) {
                return true;
            }
            if (peer.vehSpawnTask == 0) {
                if (nowMs < peer.nextRetryMs) {
                    return true;
                }
                if (!scarlett::abi::IsModelInCdImage64(base, peer.vehModel)) {
                    peer.vehModelRejectedFor = peer.vehModel;
                    if (!peer.vehModelRejected) {
                        peer.vehModelRejected = true;
                        char rejBuf[224];
                        std::snprintf(
                            rejBuf,
                            sizeof(rejBuf),
                            "Remote vehicle model 0x%llX for %s is not in CD image; rendering on foot",
                            static_cast<unsigned long long>(peer.vehModel),
                            peer.displayName.c_str());
                        pendingLogs_.push_back(rejBuf);
                    }
                    peer.seat = scarlett::abi::kNoSeat;
                    peer.vehModel = 0;
                    peer.vehNetId = 0;
                    return false;
                }
                scarlett::abi::RequestModel64(base, peer.vehModel);
                if (!scarlett::abi::HasModelLoaded64(base, peer.vehModel)) {
                    return true;
                }
                uint64_t task = scarlett::abi::CreateVehicleAsync(
                    base,
                    peer.vehModel,
                    peer.targetX,
                    peer.targetY,
                    peer.targetZ,
                    peer.targetHeadingRad,
                    pedTaskTypeId);
                if (task != 0) {
                    peer.vehSpawnTask = task;
                    peer.vehSpawnQueued = true;
                    peer.vehSpawnMs = nowMs;
                    char qBuf[224];
                    std::snprintf(
                        qBuf,
                        sizeof(qBuf),
                        "Queued remote vehicle for %s (model=0x%llX, task=0x%llX, seat=%d)",
                        peer.displayName.c_str(),
                        static_cast<unsigned long long>(peer.vehModel),
                        static_cast<unsigned long long>(task),
                        peer.seat);
                    pendingLogs_.push_back(qBuf);
                } else {
                    peer.nextRetryMs = nowMs + 2000;
                }
                return true;
            }

            scarlett::abi::NativeHandle ent{};
            uint8_t state = 0;
            if (scarlett::abi::ReadCompletedPedTask(base, peer.vehSpawnTask, ent, state) && ent.IsValid()) {
                scarlett::abi::SetEntityAsMissionEntity(base, ent, true, true);
                peer.vehicle = ent;
                peer.vehSpawnTask = 0;
                peer.vehSpawnQueued = false;
                peer.appliedSeat = scarlett::abi::kNoSeat;
                peer.hasRender = false;
                char okBuf[240];
                std::snprintf(
                    okBuf,
                    sizeof(okBuf),
                    "Spawned remote vehicle for %s (model=0x%llX, handle=0x%llX:0x%llX, seat=%d)",
                    peer.displayName.c_str(),
                    static_cast<unsigned long long>(peer.vehModel),
                    static_cast<unsigned long long>(ent.lo),
                    static_cast<unsigned long long>(ent.hi),
                    peer.seat);
                pendingLogs_.push_back(okBuf);
            } else if (state == 6 || state == 7 || (nowMs - peer.vehSpawnMs > 6000)) {
                peer.vehSpawnTask = 0;
                peer.vehSpawnQueued = false;
                peer.nextRetryMs = nowMs + 2000;
                pendingLogs_.push_back("Remote vehicle spawn failed for " + peer.displayName + " (retrying)");
            }
            return true;
        }

        int32_t nativeSeat = (peer.seat == 0) ? -1 : (peer.seat - 1);
        bool needsSeat = (peer.appliedSeat != peer.seat);
        if (!needsSeat && (nowMs - peer.lastSeatApplyMs > 3000)) {
            needsSeat = !scarlett::abi::IsPedInAnyVehicle(base, peer.ped);
        }
        if (needsSeat) {
            scarlett::abi::SetPedIntoVehicle(base, peer.ped, peer.vehicle, nativeSeat);
            peer.appliedSeat = peer.seat;
            peer.lastSeatApplyMs = nowMs;
        }

        if (peer.vehicleIsShared) {
            scarlett::abi::Vec3 vehPos = scarlett::abi::GetEntityCoords(base, peer.vehicle, true);
            peer.renderX = vehPos.x;
            peer.renderY = vehPos.y;
            peer.renderZ = vehPos.z;
            peer.hasRender = true;
        } else {
            float age = (std::max)(0.0f, (std::min)(0.25f, static_cast<float>(nowMs - peer.lastPacketMs) / 1000.0f));
            float targetX = peer.targetX + peer.packetVelX * age;
            float targetY = peer.targetY + peer.packetVelY * age;
            float targetZ = peer.targetZ + peer.packetVelZ * age;

            float dt = (peer.lastRenderMs > 0.0f)
                ? (static_cast<float>(nowMs) - peer.lastRenderMs) / 1000.0f
                : 0.05f;
            dt = (std::max)(0.001f, (std::min)(0.10f, dt));
            peer.lastRenderMs = static_cast<float>(nowMs);

            float gap = std::fabs(targetX - peer.renderX) + std::fabs(targetY - peer.renderY) + std::fabs(targetZ - peer.renderZ);
            if (!peer.hasRender || gap > 20.0f) {
                peer.renderX = targetX;
                peer.renderY = targetY;
                peer.renderZ = targetZ;
                peer.renderHdg = peer.targetHeadingRad;
                peer.renderPitch = peer.rotPitch;
                peer.renderRoll = peer.rotRoll;
                peer.renderYaw = peer.rotYaw;
                peer.hasRender = true;
            } else {
                float alpha = 1.0f - std::exp(-dt * 9.0f);
                peer.renderX += (targetX - peer.renderX) * alpha;
                peer.renderY += (targetY - peer.renderY) * alpha;
                peer.renderZ += (targetZ - peer.renderZ) * alpha;
                float rotAlpha = 1.0f - std::exp(-dt * 12.0f);
                float headingDelta = WrapRadians(peer.targetHeadingRad - peer.renderHdg);
                peer.renderHdg = WrapRadians(peer.renderHdg + headingDelta * rotAlpha);
                peer.renderPitch += (peer.rotPitch - peer.renderPitch) * rotAlpha;
                peer.renderRoll += (peer.rotRoll - peer.renderRoll) * rotAlpha;
                peer.renderYaw += (peer.rotYaw - peer.renderYaw) * rotAlpha;
            }

            float speed = std::sqrt(
                peer.packetVelX * peer.packetVelX +
                peer.packetVelY * peer.packetVelY +
                peer.packetVelZ * peer.packetVelZ);
            float posErr = std::sqrt(
                (peer.renderX - peer.targetX) * (peer.renderX - peer.targetX) +
                (peer.renderY - peer.targetY) * (peer.renderY - peer.targetY) +
                (peer.renderZ - peer.targetZ) * (peer.renderZ - peer.targetZ));
            if (speed > 0.20f || posErr > 0.35f) {
                scarlett::abi::SetEntityCoordsNoOffset(base, peer.vehicle, peer.renderX, peer.renderY, peer.renderZ);
            }
            if (peer.hasRot3 && (std::fabs(peer.renderPitch) > 0.5f || std::fabs(peer.renderRoll) > 0.5f || speed > 0.35f)) {
                scarlett::abi::SetEntityRotation(base, peer.vehicle, peer.renderPitch, peer.renderRoll, peer.renderYaw, 2);
            } else {
                float currentHdg = scarlett::abi::GetEntityHeading(base, peer.vehicle);
                if (std::fabs(WrapRadians(peer.renderHdg - currentHdg)) > 0.01f) {
                    scarlett::abi::SetEntityHeading(base, peer.vehicle, peer.renderHdg);
                }
            }
            if (speed > 0.35f) {
                scarlett::abi::SetEntityVelocity(base, peer.vehicle, peer.packetVelX, peer.packetVelY, peer.packetVelZ);
            }
        }

        if (peer.blipHandle != 0 && peer.blipIsCoord) {
            scarlett::abi::SetBlipCoords(base, peer.blipHandle, peer.renderX, peer.renderY, peer.renderZ);
        }

        float ldx = peer.renderX - localPos.x;
        float ldy = peer.renderY - localPos.y;
        float ldz = peer.renderZ - localPos.z;
        float distToLocal = std::sqrt(ldx * ldx + ldy * ldy + ldz * ldz);
        if (distToLocal <= 120.0f) {
            float sx = 0.0f;
            float sy = 0.0f;
            float anchorZ = peer.renderZ + (peer.seat == 0 ? 1.6f : 1.5f);
            bool w2sOk = scarlett::abi::GetScreenCoordFromWorldCoord(
                base, peer.renderX, peer.renderY, anchorZ, sx, sy);
            if (w2sOk) {
                float maxHp = static_cast<float>((std::max)(1, peer.cachedMaxHealth));
                float hpPct = (std::max)(0.0f, (std::min)(1.0f, static_cast<float>(peer.syncedHealth) / maxHp));
                outNametags.push_back(scarlett::ui::NametagItem{
                    peer.displayName, sx, sy, distToLocal, hpPct, false, peer.isShooting, peer.armour});
            }
        }
        return true;
    }

    bool IsHandleOwnedUnlocked(scarlett::abi::NativeHandle h, const std::string& excludeId) const {
        for (const auto& kv : peers_) {
            if (kv.first != excludeId && kv.second.ped.IsValid() && kv.second.ped == h) {
                return true;
            }
        }
        return false;
    }

    static constexpr uint64_t kProtagonistJasonModel = 0xFBF1DAE41545B75DULL;
    static constexpr uint64_t kVerifiedHumanModels[3] = {
        0x3D4B2FC9141785F8ULL,
        0xAC9A0A25B567AAB7ULL,
        0x3B629271B16A085EULL,
    };

    static bool IsProtagonistOrLocal(uint64_t m, uint64_t localModel64) {
        return m == 0 || m == localModel64 || m == kProtagonistJasonModel;
    }

    static uint64_t PickVerifiedHumanFallback(
        uintptr_t base,
        const std::string& peerId,
        uint64_t localModel64) {
        uint64_t h = 1469598103934665603ULL;
        for (unsigned char c : peerId) {
            h ^= c;
            h *= 1099511628211ULL;
        }
        size_t startIdx = static_cast<size_t>(h % 3ULL);
        for (size_t i = 0; i < 3; ++i) {
            uint64_t m = kVerifiedHumanModels[(startIdx + i) % 3];
            if (!IsProtagonistOrLocal(m, localModel64) && scarlett::abi::IsModelInCdImage64(base, m)) {
                return m;
            }
        }
        return 0;
    }

    uint64_t SampleDistinctNearbyPedModel(
        uintptr_t base,
        scarlett::abi::NativeHandle localPed,
        scarlett::abi::Vec3 localPos,
        uint64_t localModel64) const {
        static constexpr float kOffsets[12][2] = {
            {18.0f, 0.0f}, {-18.0f, 0.0f}, {0.0f, 18.0f}, {0.0f, -18.0f},
            {32.0f, 32.0f}, {-32.0f, 32.0f}, {32.0f, -32.0f}, {-32.0f, -32.0f},
            {55.0f, 0.0f}, {-55.0f, 0.0f}, {0.0f, 55.0f}, {0.0f, -55.0f},
        };
        for (const auto& off : kOffsets) {
            scarlett::abi::NativeHandle npc{};
            if (!scarlett::abi::GetClosestPed(base, localPos.x + off[0], localPos.y + off[1], localPos.z, 35.0f, npc)) {
                continue;
            }
            if (!npc.IsValid() || npc == localPed || IsHandleOwnedUnlocked(npc, "")) continue;
            // Filter out wildlife / iguanas (maxHp <= 50) and protagonist clones.
            int32_t maxHp = scarlett::abi::GetPedMaxHealth(base, npc);
            int32_t hp = scarlett::abi::GetEntityHealth(base, npc);
            if (maxHp < 100 || hp < 80) continue;
            uint64_t m = scarlett::abi::GetEntityModel(base, npc);
            if (!IsProtagonistOrLocal(m, localModel64)) return m;
        }
        return 0;
    }

    void BindSpawnedPed(
        uintptr_t base,
        scarlett::abi::NativeHandle candidate,
        const char* viaMethod,
        uint64_t localModel64,
        ULONGLONG nowMs,
        RemotePeer& peer) {
        int32_t hp = scarlett::abi::GetEntityHealth(base, candidate);
        int32_t maxHp = scarlett::abi::GetPedMaxHealth(base, candidate);
        uint64_t actualModel = scarlett::abi::GetEntityModel(base, candidate);
        bool nonHuman = (peer.requestedModel64 == 0 && maxHp > 0 && maxHp < 100);
        uint64_t verifiedFb = PickVerifiedHumanFallback(base, peer.id, localModel64);
        bool clonedSelf = (IsProtagonistOrLocal(actualModel, localModel64) || IsProtagonistOrLocal(peer.activeModel64, localModel64))
                          && (verifiedFb != 0);
        if (nonHuman || clonedSelf) {
            char rejBuf[256];
            std::snprintf(
                rejBuf,
                sizeof(rejBuf),
                "Rejected %s ped model 0x%llX (maxHp=%d) for %s -> using verified human fallback 0x%llX",
                nonHuman ? "non-human" : "protagonist-clone",
                static_cast<unsigned long long>(actualModel != 0 ? actualModel : peer.activeModel64),
                maxHp,
                peer.displayName.c_str(),
                static_cast<unsigned long long>(verifiedFb));
            pendingLogs_.push_back(rejBuf);
            scarlett::abi::SafeDeletePed(base, candidate);
            peer.activeModel64 = verifiedFb;
            peer.avoidSampling = true;
            peer.asyncTaskPtr = 0;
            peer.stage = SpawnStage::Idle;
            peer.nextRetryMs = nowMs + 300;
            return;
        }

        scarlett::abi::SetEntityAsMissionEntity(base, candidate, true, true);
        scarlett::abi::SetEntityInvincible(base, candidate, false);
        scarlett::abi::SetEntityCanBeDamaged(base, candidate, true);
        scarlett::abi::SetBlockingOfNonTemporaryEvents(base, candidate, true);
        scarlett::abi::SetEntityHeading(base, candidate, peer.targetHeadingRad);

        peer.cachedMaxHealth = (maxHp > 0) ? maxHp : ((hp > 0) ? hp : 200);
        peer.lastObservedHp = (hp > 0) ? hp : peer.cachedMaxHealth;
        peer.appliedInvincible = false;
        peer.lastModelChangeMs = nowMs;
        peer.ped = candidate;
        peer.asyncTaskPtr = 0;
        peer.stage = SpawnStage::Active;
        peer.lastTaskMs = 0;
        peer.w2sDiagCount = 0;
        peer.lastW2sDiagMs = 0;
        peer.lastTaskTargetX = 0.0f;
        peer.lastTaskTargetY = 0.0f;
        peer.lastTaskTargetZ = 0.0f;
        peer.blipHandle = scarlett::abi::BlipAddForEntity(base, scarlett::abi::kBlipStyleDebugPink, candidate);
        peer.blipIsCoord = false;
        if (peer.blipHandle == 0) {
            peer.blipHandle = scarlett::abi::BlipAddForCoords(
                base, scarlett::abi::kBlipStyleDebugPink, peer.targetX, peer.targetY, peer.targetZ);
            peer.blipIsCoord = (peer.blipHandle != 0);
        }

        char spawnBuf[280];
        std::snprintf(
            spawnBuf,
            sizeof(spawnBuf),
            "Spawned 3D ped for %s (via %s, handle=0x%llX:0x%llX, model=0x%llX, hp=%d/%d, blip=%d)",
            peer.displayName.c_str(),
            viaMethod,
            static_cast<unsigned long long>(candidate.lo),
            static_cast<unsigned long long>(candidate.hi),
            static_cast<unsigned long long>(peer.activeModel64),
            hp,
            peer.cachedMaxHealth,
            peer.blipHandle);
        pendingLogs_.push_back(spawnBuf);
    }

    void TickSinglePeer(
        uintptr_t base,
        scarlett::abi::NativeHandle localPed,
        scarlett::abi::Vec3 localPos,
        const std::string& localPlayerName,
        uint64_t fallbackPedModel64,
        ULONGLONG nowMs,
        int32_t pedTaskTypeId,
        RemotePeer& peer,
        std::vector<scarlett::ui::NametagItem>& outNametags,
        bool pvpAllowed,
        scarlett::abi::NativeHandle localVehicle,
        uint32_t localVehNetId,
        uint32_t localWeaponHash,
        bool localShootingOrRecentFire) {
        if (peer.stage == SpawnStage::Idle) {
            auto logThrottled = [&](const char* msg) {
                if (nowMs - peer.lastDiagLogMs >= 4000) {
                    peer.lastDiagLogMs = nowMs;
                    pendingLogs_.push_back(msg);
                }
            };
            float dx = peer.targetX - localPos.x;
            float dy = peer.targetY - localPos.y;
            float dist2d = std::sqrt(dx * dx + dy * dy);
            if (pedTaskTypeId < 0) {
                char msg[192];
                std::snprintf(msg, sizeof(msg), "Peer %s waiting for matching Task<Ped> scrProgram", peer.id.c_str());
                logThrottled(msg);
                return;
            }
            if (dist2d > kSpawnRangeMeters) {
                char msg[256];
                std::snprintf(
                    msg,
                    sizeof(msg),
                    "Peer %s out of range (%.1fm > %.0fm): peer=(%.1f, %.1f, %.1f) local=(%.1f, %.1f, %.1f)",
                    peer.id.c_str(),
                    dist2d,
                    kSpawnRangeMeters,
                    peer.targetX,
                    peer.targetY,
                    peer.targetZ,
                    localPos.x,
                    localPos.y,
                    localPos.z);
                logThrottled(msg);
                return;
            }
            if (nowMs < peer.nextRetryMs) {
                return;
            }

            uint64_t reqModel = IsProtagonistOrLocal(peer.requestedModel64, fallbackPedModel64)
                ? 0ULL
                : peer.requestedModel64;

            if (reqModel == 0 && IsProtagonistOrLocal(peer.activeModel64, fallbackPedModel64)) {
                uint64_t chosen = 0;
                if (!peer.avoidSampling) {
                    chosen = SampleDistinctNearbyPedModel(base, localPed, localPos, fallbackPedModel64);
                    if (chosen != 0) {
                        peer.activeModel64 = chosen;
                        char mBuf[224];
                        std::snprintf(
                            mBuf,
                            sizeof(mBuf),
                            "Selected distinct ped model 0x%llX for %s (sampled from nearby NPC)",
                            static_cast<unsigned long long>(chosen),
                            peer.displayName.c_str());
                        pendingLogs_.push_back(mBuf);
                    }
                }
                if (chosen == 0) {
                    uint64_t verifiedFb = PickVerifiedHumanFallback(base, peer.id, fallbackPedModel64);
                    if (verifiedFb != 0) {
                        peer.activeModel64 = verifiedFb;
                        char fBuf[224];
                        std::snprintf(
                            fBuf,
                            sizeof(fBuf),
                            "Selected verified human fallback model 0x%llX for %s (never cloning protagonist)",
                            static_cast<unsigned long long>(verifiedFb),
                            peer.displayName.c_str());
                        pendingLogs_.push_back(fBuf);
                    }
                }
            }

            uint64_t useModel = (reqModel != 0)
                ? reqModel
                : (peer.activeModel64 != 0 ? peer.activeModel64 : fallbackPedModel64);
            if (useModel == 0) {
                char msg[192];
                std::snprintf(msg, sizeof(msg), "Peer %s waiting: local ped model hash is 0", peer.id.c_str());
                logThrottled(msg);
                return;
            }

            scarlett::abi::RequestModel64(base, useModel);
            if (!scarlett::abi::HasModelLoaded64(base, useModel)) {
                char msg[192];
                std::snprintf(
                    msg,
                    sizeof(msg),
                    "Peer %s waiting for model 0x%llX to finish loading",
                    peer.id.c_str(),
                    static_cast<unsigned long long>(useModel));
                logThrottled(msg);
                return;
            }
            uint64_t asyncReq = scarlett::abi::CreatePedOutfitAsync(
                base, useModel, peer.targetX, peer.targetY, peer.targetZ, peer.targetHeadingRad, pedTaskTypeId);
            if (asyncReq == 0) {
                char msg[256];
                std::snprintf(
                    msg,
                    sizeof(msg),
                    "Peer %s CreatePedOutfitAsync returned 0 (typeId=%d, model=0x%llX, pos=(%.1f, %.1f, %.1f))",
                    peer.id.c_str(),
                    pedTaskTypeId,
                    static_cast<unsigned long long>(useModel),
                    peer.targetX,
                    peer.targetY,
                    peer.targetZ);
                logThrottled(msg);
                peer.nextRetryMs = nowMs + 2000;
                return;
            }
            peer.activeModel64 = useModel;
            peer.asyncTaskPtr = asyncReq;
            peer.spawnX = peer.targetX;
            peer.spawnY = peer.targetY;
            peer.spawnZ = peer.targetZ;
            peer.spawnReqMs = nowMs;
            peer.stage = SpawnStage::WaitingSpawn;
            char hexBuf[256];
            std::snprintf(
                hexBuf,
                sizeof(hexBuf),
                "Queued 3D ped spawn for %s (typeId=%d, model=0x%llX, async=0x%llX, pos=(%.1f, %.1f, %.1f))",
                peer.displayName.c_str(),
                pedTaskTypeId,
                static_cast<unsigned long long>(useModel),
                static_cast<unsigned long long>(asyncReq),
                peer.targetX,
                peer.targetY,
                peer.targetZ);
            pendingLogs_.push_back(hexBuf);
            return;
        }

        if (peer.stage == SpawnStage::WaitingSpawn) {
            scarlett::abi::NativeHandle candidate{};
            uint8_t taskState = 0;
            if (scarlett::abi::ReadCompletedPedTask(base, peer.asyncTaskPtr, candidate, taskState)) {
                if (candidate.IsValid() &&
                    candidate != localPed &&
                    !IsHandleOwnedUnlocked(candidate, peer.id) &&
                    scarlett::abi::DoesEntityExist(base, candidate)) {
                    BindSpawnedPed(base, candidate, "Task<Ped>", fallbackPedModel64, nowMs, peer);
                    return;
                }
            }
            if (taskState == 6 || taskState == 7) {
                char failBuf[192];
                std::snprintf(
                    failBuf,
                    sizeof(failBuf),
                    "3D ped async task failed for %s (state=%u, retrying)",
                    peer.displayName.c_str(),
                    static_cast<unsigned int>(taskState));
                pendingLogs_.push_back(failBuf);
                peer.asyncTaskPtr = 0;
                peer.stage = SpawnStage::Idle;
                peer.nextRetryMs = nowMs + 3000;
                return;
            }

            if (nowMs - peer.spawnReqMs >= 1500) {
                scarlett::abi::NativeHandle fb{};
                bool ok = scarlett::abi::GetClosestPed(base, peer.spawnX, peer.spawnY, peer.spawnZ, 6.0f, fb);
                if (!ok) {
                    ok = scarlett::abi::GetClosestPed(base, peer.targetX, peer.targetY, peer.targetZ, 6.0f, fb);
                }
                if (ok &&
                    fb.IsValid() &&
                    fb != localPed &&
                    !IsHandleOwnedUnlocked(fb, peer.id) &&
                    scarlett::abi::GetEntityModel(base, fb) == peer.activeModel64) {
                    BindSpawnedPed(base, fb, "GetClosestPed", fallbackPedModel64, nowMs, peer);
                    return;
                }
            }

            if (nowMs - peer.spawnReqMs > 8000) {
                char toBuf[192];
                std::snprintf(
                    toBuf,
                    sizeof(toBuf),
                    "3D ped spawn timeout for %s (taskState=%u, retrying)",
                    peer.displayName.c_str(),
                    static_cast<unsigned int>(taskState));
                pendingLogs_.push_back(toBuf);
                peer.asyncTaskPtr = 0;
                peer.stage = SpawnStage::Idle;
                peer.nextRetryMs = nowMs + 3000;
            }
            return;
        }

        if (peer.stage == SpawnStage::DeadRespawnWait) {
            if (!scarlett::abi::DoesEntityExist(base, peer.ped) || (nowMs - peer.deadSinceMs >= 4000)) {
                if (peer.blipHandle != 0) {
                    scarlett::abi::RemoveBlip(base, peer.blipHandle);
                }
                if (peer.ped.IsValid()) {
                    scarlett::abi::SafeDeletePed(base, peer.ped);
                }
                peer.stage = SpawnStage::Idle;
                peer.nextRetryMs = nowMs + 500;
                return;
            }
            scarlett::abi::Vec3 cur = scarlett::abi::GetEntityCoords(base, peer.ped, false);
            float ldx = cur.x - localPos.x;
            float ldy = cur.y - localPos.y;
            float ldz = cur.z - localPos.z;
            float distToLocal = std::sqrt(ldx * ldx + ldy * ldy + ldz * ldz);
            if (distToLocal <= 80.0f) {
                float sx = 0.0f;
                float sy = 0.0f;
                if (scarlett::abi::GetScreenCoordFromWorldCoord(base, cur.x, cur.y, cur.z + 0.7f, sx, sy)) {
                    outNametags.push_back(scarlett::ui::NametagItem{peer.displayName, sx, sy, distToLocal, 0.0f, true});
                }
            }
            return;
        }

        // SpawnStage::Active
        if (!scarlett::abi::DoesEntityExist(base, peer.ped)) {
            if (peer.blipHandle != 0) {
                scarlett::abi::RemoveBlip(base, peer.blipHandle);
            }
            if (peer.vehicle.IsValid() && !peer.vehicleIsShared) {
                scarlett::abi::SafeDeleteVehicle(base, peer.vehicle);
            }
            peer.ped = scarlett::abi::NativeHandle{};
            peer.vehicle = scarlett::abi::NativeHandle{};
            peer.vehicleIsShared = false;
            peer.givenWeaponHash = 0;
            peer.appliedWeaponHash = 0;
            peer.hasRender = false;
            peer.stage = SpawnStage::Idle;
            peer.nextRetryMs = nowMs + 1000;
            return;
        }

        int32_t hp = scarlett::abi::GetEntityHealth(base, peer.ped);
        if (peer.syncedHealth <= 0 || scarlett::abi::IsPedDeadOrDying(base, peer.ped) || hp <= 0) {
            if (hp > 0 && peer.syncedHealth <= 0) {
                scarlett::abi::SetEntityHealth(base, peer.ped, 0);
            }
            peer.stage = SpawnStage::DeadRespawnWait;
            peer.deadSinceMs = nowMs;
            peer.lastObservedHp = 0;
            std::string killer = localPlayerName.empty() ? scarlett::i18n::Tr("Player", "Jugador") : localPlayerName;
            pendingEvents_.push_back(PeerEvent{"kill", killer + "|" + peer.displayName, true});
            pendingLogs_.push_back("Remote peer killed: " + peer.displayName + " (respawning in 4s)");
            if (peer.vehicle.IsValid() && !peer.vehicleIsShared) {
                scarlett::abi::SafeDeleteVehicle(base, peer.vehicle);
            }
            peer.vehicle = scarlett::abi::NativeHandle{};
            peer.vehicleIsShared = false;
            peer.givenWeaponHash = 0;
            peer.appliedWeaponHash = 0;
            peer.hasRender = false;
            return;
        }

        const bool wantInvincible = !pvpAllowed;
        if (peer.appliedInvincible != wantInvincible) {
            scarlett::abi::SetEntityInvincible(base, peer.ped, wantInvincible);
            scarlett::abi::SetEntityCanBeDamaged(base, peer.ped, !wantInvincible);
            peer.appliedInvincible = wantInvincible;
        }

        // Live character morph sync: if peer switched ped model on another client, respawn cleanly with the new model.
        if (peer.requestedModel64 != 0 &&
            peer.requestedModel64 != peer.activeModel64 &&
            !IsProtagonistOrLocal(peer.requestedModel64, fallbackPedModel64) &&
            (nowMs - peer.lastModelChangeMs >= 2500) &&
            scarlett::abi::IsModelInCdImage64(base, peer.requestedModel64)) {
            if (peer.blipHandle != 0) scarlett::abi::RemoveBlip(base, peer.blipHandle);
            if (peer.vehicle.IsValid() && !peer.vehicleIsShared) scarlett::abi::SafeDeleteVehicle(base, peer.vehicle);
            scarlett::abi::SafeDeletePed(base, peer.ped);
            peer.vehicle = scarlett::abi::NativeHandle{};
            peer.vehicleIsShared = false;
            peer.givenWeaponHash = 0;
            peer.appliedWeaponHash = 0;
            peer.activeModel64 = peer.requestedModel64;
            peer.lastModelChangeMs = nowMs;
            peer.stage = SpawnStage::Idle;
            peer.nextRetryMs = nowMs + 100;
            pendingLogs_.push_back("Morphing remote peer " + peer.displayName + " to synced character model");
            return;
        }

        // Combat damage detection & authoritative health reconciliation
        scarlett::abi::Vec3 pedCheckPos = scarlett::abi::GetEntityCoords(base, peer.ped, true);
        float cdx = pedCheckPos.x - localPos.x;
        float cdy = pedCheckPos.y - localPos.y;
        float cdz = pedCheckPos.z - localPos.z;
        float combatDist = std::sqrt(cdx * cdx + cdy * cdy + cdz * cdz);
        if (pvpAllowed && peer.lastObservedHp > 0 && hp < peer.lastObservedHp && combatDist <= 250.0f) {
            if (localShootingOrRecentFire || combatDist <= 4.5f || localWeaponHash != 0) {
                int32_t dmg = (std::max)(1, (std::min)(200, peer.lastObservedHp - hp));
                pendingHits_.push_back(PeerHitOut{peer.id, localWeaponHash, dmg});
                peer.lastHitSentMs = nowMs;
            }
        } else if ((!pvpAllowed || (nowMs - peer.lastHitSentMs >= 1200)) &&
                   peer.syncedHealth > 0 &&
                   std::abs(peer.syncedHealth - hp) > 10 &&
                   peer.syncedHealth <= peer.cachedMaxHealth + 200) {
            scarlett::abi::SetEntityHealth(base, peer.ped, peer.syncedHealth);
            hp = peer.syncedHealth;
        }
        peer.lastObservedHp = hp;

        ApplyPeerWeapon(base, pedTaskTypeId, nowMs, peer);
        ApplyPeerOutfit(base, peer);

        if (peer.seat >= 0 && peer.vehModel != 0) {
            if (TickPeerVehicle(base, localPos, nowMs, pedTaskTypeId, peer, outNametags, localVehicle, localVehNetId)) {
                return;
            }
        }

        if (peer.vehicle.IsValid()) {
            if (!peer.vehicleIsShared) {
                scarlett::abi::SafeDeleteVehicle(base, peer.vehicle);
            }
            peer.vehicle = scarlett::abi::NativeHandle{};
            peer.vehicleIsShared = false;
            peer.hasRender = false;
            peer.appliedSeat = scarlett::abi::kNoSeat;
        }

        scarlett::abi::Vec3 cur = scarlett::abi::GetEntityCoords(base, peer.ped, true);
        if (peer.blipHandle != 0 && peer.blipIsCoord) {
            scarlett::abi::SetBlipCoords(base, peer.blipHandle, cur.x, cur.y, cur.z);
        }
        float ldx = cur.x - localPos.x;
        float ldy = cur.y - localPos.y;
        float ldz = cur.z - localPos.z;
        float distToLocal = std::sqrt(ldx * ldx + ldy * ldy + ldz * ldz);
        if (distToLocal <= 80.0f) {
            scarlett::abi::Vec3 anchor = ResolveNametagAnchor(base, peer, cur);
            float sx = 0.0f;
            float sy = 0.0f;
            bool w2sOk = scarlett::abi::GetScreenCoordFromWorldCoord(
                base, anchor.x, anchor.y, anchor.z, sx, sy);
            if (peer.w2sDiagCount < 2 && (nowMs - peer.lastW2sDiagMs >= 3000)) {
                peer.lastW2sDiagMs = nowMs;
                ++peer.w2sDiagCount;
                char w2sBuf[192];
                std::snprintf(
                    w2sBuf,
                    sizeof(w2sBuf),
                    "W2S check for %s: ok=%d sx=%.3f sy=%.3f dist=%.1fm",
                    peer.displayName.c_str(),
                    w2sOk ? 1 : 0,
                    sx,
                    sy,
                    distToLocal);
                pendingLogs_.push_back(w2sBuf);
            }
            if (w2sOk) {
                float maxHp = static_cast<float>((std::max)(1, peer.cachedMaxHealth));
                float hpPct = (std::max)(0.0f, (std::min)(1.0f, static_cast<float>(hp) / maxHp));
                outNametags.push_back(scarlett::ui::NametagItem{
                    peer.displayName, sx, sy, distToLocal, hpPct, false, peer.isShooting, peer.armour});
            }
        }

        float dx = peer.targetX - cur.x;
        float dy = peer.targetY - cur.y;
        float dz = peer.targetZ - cur.z;
        float dist2d = std::sqrt(dx * dx + dy * dy);
        float dist3d = std::sqrt(dx * dx + dy * dy + dz * dz);

        if (dist3d > 15.0f || std::fabs(dz) > 5.0f) {
            scarlett::abi::SetEntityCoordsNoOffset(base, peer.ped, peer.targetX, peer.targetY, peer.targetZ);
            scarlett::abi::SetEntityHeading(base, peer.ped, peer.targetHeadingRad);
            peer.lastTaskMs = nowMs;
            peer.lastTaskTargetX = peer.targetX;
            peer.lastTaskTargetY = peer.targetY;
            peer.lastTaskTargetZ = peer.targetZ;
            return;
        }

        if (dist2d >= 0.45f) {
            float goalX = peer.targetX + peer.packetVelX * 0.30f;
            float goalY = peer.targetY + peer.packetVelY * 0.30f;
            float goalZ = peer.targetZ;
            float tdx = goalX - peer.lastTaskTargetX;
            float tdy = goalY - peer.lastTaskTargetY;
            float targetMoved = std::sqrt(tdx * tdx + tdy * tdy);
            if (targetMoved >= 0.85f || (nowMs - peer.lastTaskMs >= 900)) {
                float speed = (dist2d < 1.8f) ? 1.0f : ((dist2d < 4.5f) ? 1.85f : 2.8f);
                scarlett::abi::TaskGoStraightToCoord(
                    base, peer.ped, goalX, goalY, goalZ, speed, 3000, peer.targetHeadingRad);
                peer.lastTaskMs = nowMs;
                peer.lastTaskTargetX = goalX;
                peer.lastTaskTargetY = goalY;
                peer.lastTaskTargetZ = goalZ;
            }
        } else {
            float curHdg = scarlett::abi::GetEntityHeading(base, peer.ped);
            float diff = std::fabs(peer.targetHeadingRad - curHdg);
            if (diff > 3.14159265f) diff = 6.2831853f - diff;
            if (diff > 0.15f) {
                scarlett::abi::SetEntityHeading(base, peer.ped, peer.targetHeadingRad);
            }
        }
    }

    std::mutex mu_;
    std::map<std::string, RemotePeer> peers_;
    std::vector<std::string> pendingLogs_;
    std::vector<PeerEvent> pendingEvents_;
    std::vector<PeerHitOut> pendingHits_;
};

}  // namespace scarlett::peers