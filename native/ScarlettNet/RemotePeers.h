// SPDX-License-Identifier: Apache-2.0
// Clean-room 3D remote peer ped lifecycle manager for ScarlettNet.asi v2.2.
#pragma once

#include "GameAbi.h"
#include "NametagOverlay.h"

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
    uint64_t vehModel = 0;
    uint64_t requestedModel64 = 0;
    uint64_t activeModel64 = 0;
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
    float lastTaskTargetX = 0.0f;
    float lastTaskTargetY = 0.0f;
    float lastTaskTargetZ = 0.0f;
    int32_t cachedMaxHealth = 200;
    scarlett::abi::NativeHandle ped{};
};

class RemotePeerManager {
public:
    static constexpr size_t kMaxRemotePeers = 32;
    static constexpr ULONGLONG kPeerTimeoutMs = 12000;
    static constexpr float kSpawnRangeMeters = 250.0f;

    void OnSyncPacket(
        const std::string& peerId,
        float x,
        float y,
        float z,
        float headingRad,
        uint64_t vehModel,
        ULONGLONG nowMs,
        uint64_t pedModel64 = 0,
        const std::string& displayName = "") {
        if (peerId.empty() || !std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z)) {
            return;
        }
        std::lock_guard<std::mutex> lock(mu_);
        auto it = peers_.find(peerId);
        if (it == peers_.end()) {
            if (peers_.size() >= kMaxRemotePeers) {
                return;
            }
            RemotePeer peer{};
            peer.id = peerId;
            peer.displayName = ResolveDisplayName(peerId, displayName);
            peer.targetX = x;
            peer.targetY = y;
            peer.targetZ = z;
            peer.targetHeadingRad = std::isfinite(headingRad) ? headingRad : 0.0f;
            peer.vehModel = vehModel;
            peer.requestedModel64 = pedModel64;
            peer.lastPacketMs = nowMs;
            peers_.emplace(peerId, peer);
            char syncLog[224];
            std::snprintf(
                syncLog,
                sizeof(syncLog),
                "Remote peer syncing via UDP: %s at (%.1f, %.1f, %.1f)",
                peerId.c_str(),
                x,
                y,
                z);
            pendingLogs_.push_back(syncLog);
            return;
        }

        RemotePeer& existing = it->second;
        if (!displayName.empty()) {
            existing.displayName = displayName;
        }
        if (pedModel64 != 0) {
            existing.requestedModel64 = pedModel64;
        }
        existing.targetX = x;
        existing.targetY = y;
        existing.targetZ = z;
        existing.targetHeadingRad = std::isfinite(headingRad) ? headingRad : existing.targetHeadingRad;
        existing.vehModel = vehModel;
        existing.lastPacketMs = nowMs;
    }

    bool HasPendingSpawns() {
        std::lock_guard<std::mutex> lock(mu_);
        for (const auto& kv : peers_) {
            if (kv.second.stage == SpawnStage::Idle) return true;
        }
        return false;
    }

    // Executes strictly on the RAGE 9 script thread (inside SEH RunGuarded).
    void Tick(
        uintptr_t base,
        scarlett::abi::NativeHandle localPed,
        scarlett::abi::Vec3 localPos,
        uint64_t fallbackPedModel64,
        ULONGLONG nowMs,
        int32_t pedTaskTypeId,
        std::vector<scarlett::ui::NametagItem>& outNametags) {
        outNametags.clear();
        std::lock_guard<std::mutex> lock(mu_);

        for (auto it = peers_.begin(); it != peers_.end();) {
            RemotePeer& peer = it->second;
            if (nowMs - peer.lastPacketMs > kPeerTimeoutMs) {
                if (peer.ped.IsValid()) {
                    scarlett::abi::SafeDeletePed(base, peer.ped);
                }
                pendingLogs_.push_back("Despawned remote peer (timeout): " + peer.id);
                it = peers_.erase(it);
                continue;
            }

            TickSinglePeer(base, localPed, localPos, fallbackPedModel64, nowMs, pedTaskTypeId, peer, outNametags);
            ++it;
        }
    }

    void CleanupAll(uintptr_t base) {
        std::lock_guard<std::mutex> lock(mu_);
        for (auto& kv : peers_) {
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

    bool IsHandleOwnedUnlocked(scarlett::abi::NativeHandle h, const std::string& excludeId) const {
        for (const auto& kv : peers_) {
            if (kv.first != excludeId && kv.second.ped.IsValid() && kv.second.ped == h) {
                return true;
            }
        }
        return false;
    }

    uint64_t SampleDistinctNearbyPedModel(
        uintptr_t base,
        scarlett::abi::NativeHandle localPed,
        scarlett::abi::Vec3 localPos,
        uint64_t localModel64) const {
        static constexpr float kOffsets[8][2] = {
            {18.0f, 0.0f}, {-18.0f, 0.0f}, {0.0f, 18.0f}, {0.0f, -18.0f},
            {32.0f, 32.0f}, {-32.0f, 32.0f}, {32.0f, -32.0f}, {-32.0f, -32.0f},
        };
        for (const auto& off : kOffsets) {
            scarlett::abi::NativeHandle npc{};
            if (!scarlett::abi::GetClosestPed(base, localPos.x + off[0], localPos.y + off[1], localPos.z, 25.0f, npc)) {
                continue;
            }
            if (!npc.IsValid() || npc == localPed || IsHandleOwnedUnlocked(npc, "")) continue;
            uint64_t m = scarlett::abi::GetEntityModel(base, npc);
            if (m != 0 && m != localModel64) return m;
        }
        return 0;
    }

    void BindSpawnedPed(
        uintptr_t base,
        scarlett::abi::NativeHandle candidate,
        const char* viaMethod,
        RemotePeer& peer) {
        scarlett::abi::SetEntityAsMissionEntity(base, candidate, true, true);
        scarlett::abi::SetEntityInvincible(base, candidate, false);
        scarlett::abi::SetBlockingOfNonTemporaryEvents(base, candidate, true);
        scarlett::abi::SetEntityHeading(base, candidate, peer.targetHeadingRad);

        int32_t hp = scarlett::abi::GetEntityHealth(base, candidate);
        int32_t maxHp = scarlett::abi::GetPedMaxHealth(base, candidate);
        peer.cachedMaxHealth = (maxHp > 0) ? maxHp : ((hp > 0) ? hp : 200);
        peer.ped = candidate;
        peer.asyncTaskPtr = 0;
        peer.stage = SpawnStage::Active;
        peer.lastTaskMs = 0;
        peer.lastTaskTargetX = 0.0f;
        peer.lastTaskTargetY = 0.0f;
        peer.lastTaskTargetZ = 0.0f;

        char spawnBuf[256];
        std::snprintf(
            spawnBuf,
            sizeof(spawnBuf),
            "Spawned 3D ped for %s (via %s, handle=0x%llX:0x%llX, model=0x%llX, hp=%d/%d)",
            peer.displayName.c_str(),
            viaMethod,
            static_cast<unsigned long long>(candidate.lo),
            static_cast<unsigned long long>(candidate.hi),
            static_cast<unsigned long long>(peer.activeModel64),
            hp,
            peer.cachedMaxHealth);
        pendingLogs_.push_back(spawnBuf);
    }

    void TickSinglePeer(
        uintptr_t base,
        scarlett::abi::NativeHandle localPed,
        scarlett::abi::Vec3 localPos,
        uint64_t fallbackPedModel64,
        ULONGLONG nowMs,
        int32_t pedTaskTypeId,
        RemotePeer& peer,
        std::vector<scarlett::ui::NametagItem>& outNametags) {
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

            if (peer.requestedModel64 == 0 && peer.activeModel64 == 0) {
                uint64_t sampled = SampleDistinctNearbyPedModel(base, localPed, localPos, fallbackPedModel64);
                if (sampled != 0) {
                    peer.activeModel64 = sampled;
                    char mBuf[224];
                    std::snprintf(
                        mBuf,
                        sizeof(mBuf),
                        "Selected distinct ped model 0x%llX for %s (sampled from nearby NPC)",
                        static_cast<unsigned long long>(sampled),
                        peer.displayName.c_str());
                    pendingLogs_.push_back(mBuf);
                }
            }

            uint64_t useModel = (peer.requestedModel64 != 0)
                ? peer.requestedModel64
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
                    BindSpawnedPed(base, candidate, "Task<Ped>", peer);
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
                    BindSpawnedPed(base, fb, "GetClosestPed", peer);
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
            peer.ped = scarlett::abi::NativeHandle{};
            peer.stage = SpawnStage::Idle;
            peer.nextRetryMs = nowMs + 1000;
            return;
        }

        int32_t hp = scarlett::abi::GetEntityHealth(base, peer.ped);
        if (scarlett::abi::IsPedDeadOrDying(base, peer.ped) || hp <= 0) {
            peer.stage = SpawnStage::DeadRespawnWait;
            peer.deadSinceMs = nowMs;
            pendingLogs_.push_back("Remote peer killed: " + peer.displayName + " (respawning in 4s)");
            return;
        }

        scarlett::abi::Vec3 cur = scarlett::abi::GetEntityCoords(base, peer.ped, true);
        float ldx = cur.x - localPos.x;
        float ldy = cur.y - localPos.y;
        float ldz = cur.z - localPos.z;
        float distToLocal = std::sqrt(ldx * ldx + ldy * ldy + ldz * ldz);
        if (distToLocal <= 80.0f) {
            float sx = 0.0f;
            float sy = 0.0f;
            if (scarlett::abi::GetScreenCoordFromWorldCoord(base, cur.x, cur.y, cur.z + 1.05f, sx, sy)) {
                float maxHp = static_cast<float>((std::max)(1, peer.cachedMaxHealth));
                float hpPct = (std::max)(0.0f, (std::min)(1.0f, static_cast<float>(hp) / maxHp));
                outNametags.push_back(scarlett::ui::NametagItem{peer.displayName, sx, sy, distToLocal, hpPct, false});
            }
        }

        float dx = peer.targetX - cur.x;
        float dy = peer.targetY - cur.y;
        float dz = peer.targetZ - cur.z;
        float dist2d = std::sqrt(dx * dx + dy * dy);
        float dist3d = std::sqrt(dx * dx + dy * dy + dz * dz);

        if (dist3d > 12.0f || std::fabs(dz) > 4.0f) {
            scarlett::abi::SetEntityCoordsNoOffset(base, peer.ped, peer.targetX, peer.targetY, peer.targetZ);
            scarlett::abi::SetEntityHeading(base, peer.ped, peer.targetHeadingRad);
            peer.lastTaskMs = nowMs;
            peer.lastTaskTargetX = peer.targetX;
            peer.lastTaskTargetY = peer.targetY;
            peer.lastTaskTargetZ = peer.targetZ;
            return;
        }

        if (dist2d >= 0.45f) {
            float tdx = peer.targetX - peer.lastTaskTargetX;
            float tdy = peer.targetY - peer.lastTaskTargetY;
            float targetMoved = std::sqrt(tdx * tdx + tdy * tdy);
            if (targetMoved >= 0.5f || (nowMs - peer.lastTaskMs >= 750)) {
                float speed = (dist2d > 3.5f) ? 2.5f : 1.35f;
                scarlett::abi::TaskGoStraightToCoord(
                    base, peer.ped, peer.targetX, peer.targetY, peer.targetZ, speed, 2000, peer.targetHeadingRad);
                peer.lastTaskMs = nowMs;
                peer.lastTaskTargetX = peer.targetX;
                peer.lastTaskTargetY = peer.targetY;
                peer.lastTaskTargetZ = peer.targetZ;
            }
            if (dist3d > 2.2f) {
                scarlett::abi::SetEntityCoordsNoOffset(
                    base, peer.ped, cur.x + dx * 0.35f, cur.y + dy * 0.35f, cur.z + dz * 0.35f);
            }
        } else {
            scarlett::abi::SetEntityHeading(base, peer.ped, peer.targetHeadingRad);
        }
    }

    std::mutex mu_;
    std::map<std::string, RemotePeer> peers_;
    std::vector<std::string> pendingLogs_;
};

}  // namespace scarlett::peers