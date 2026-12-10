// SPDX-License-Identifier: Apache-2.0
// Clean-room 3D remote peer ped lifecycle manager for ScarlettNet.asi v2.1.
#pragma once

#include "GameAbi.h"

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
};

struct RemotePeer {
    std::string id;
    float targetX = 0.0f;
    float targetY = 0.0f;
    float targetZ = 0.0f;
    float targetHeadingRad = 0.0f;
    uint64_t vehModel = 0;
    ULONGLONG lastPacketMs = 0;

    SpawnStage stage = SpawnStage::Idle;
    float spawnX = 0.0f;
    float spawnY = 0.0f;
    float spawnZ = 0.0f;
    ULONGLONG spawnReqMs = 0;
    ULONGLONG lastTaskMs = 0;
    ULONGLONG nextRetryMs = 0;
    ULONGLONG lastDiagLogMs = 0;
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
        ULONGLONG nowMs) {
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
            peer.targetX = x;
            peer.targetY = y;
            peer.targetZ = z;
            peer.targetHeadingRad = std::isfinite(headingRad) ? headingRad : 0.0f;
            peer.vehModel = vehModel;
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

        it->second.targetX = x;
        it->second.targetY = y;
        it->second.targetZ = z;
        it->second.targetHeadingRad = std::isfinite(headingRad) ? headingRad : it->second.targetHeadingRad;
        it->second.vehModel = vehModel;
        it->second.lastPacketMs = nowMs;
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
        int32_t pedTaskTypeId) {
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

            TickSinglePeer(base, localPed, localPos, fallbackPedModel64, nowMs, pedTaskTypeId, peer);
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
    bool IsHandleOwnedUnlocked(scarlett::abi::NativeHandle h, const std::string& excludeId) const {
        for (const auto& kv : peers_) {
            if (kv.first != excludeId && kv.second.ped.IsValid() && kv.second.ped == h) {
                return true;
            }
        }
        return false;
    }

    void TickSinglePeer(
        uintptr_t base,
        scarlett::abi::NativeHandle localPed,
        scarlett::abi::Vec3 localPos,
        uint64_t model64,
        ULONGLONG nowMs,
        int32_t pedTaskTypeId,
        RemotePeer& peer) {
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
            if (model64 == 0) {
                char msg[192];
                std::snprintf(msg, sizeof(msg), "Peer %s waiting: local ped model hash is 0", peer.id.c_str());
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
            scarlett::abi::RequestModel64(base, model64);
            if (!scarlett::abi::HasModelLoaded64(base, model64)) {
                char msg[192];
                std::snprintf(
                    msg,
                    sizeof(msg),
                    "Peer %s waiting for model 0x%llX to finish loading",
                    peer.id.c_str(),
                    static_cast<unsigned long long>(model64));
                logThrottled(msg);
                return;
            }
            uint64_t asyncReq = scarlett::abi::CreatePedOutfitAsync(
                base, model64, peer.targetX, peer.targetY, peer.targetZ, peer.targetHeadingRad, pedTaskTypeId);
            if (asyncReq == 0) {
                char msg[256];
                std::snprintf(
                    msg,
                    sizeof(msg),
                    "Peer %s CreatePedOutfitAsync returned 0 (typeId=%d, model=0x%llX, pos=(%.1f, %.1f, %.1f))",
                    peer.id.c_str(),
                    pedTaskTypeId,
                    static_cast<unsigned long long>(model64),
                    peer.targetX,
                    peer.targetY,
                    peer.targetZ);
                logThrottled(msg);
                peer.nextRetryMs = nowMs + 2000;
                return;
            }
            peer.spawnX = peer.targetX;
            peer.spawnY = peer.targetY;
            peer.spawnZ = peer.targetZ;
            peer.spawnReqMs = nowMs;
            peer.stage = SpawnStage::WaitingSpawn;
            char hexBuf[256];
            std::snprintf(
                hexBuf,
                sizeof(hexBuf),
                "Queued 3D ped spawn for %s (typeId=%d, async=0x%llX, pos=(%.1f, %.1f, %.1f))",
                peer.id.c_str(),
                pedTaskTypeId,
                static_cast<unsigned long long>(asyncReq),
                peer.targetX,
                peer.targetY,
                peer.targetZ);
            pendingLogs_.push_back(hexBuf);
            return;
        }

        if (peer.stage == SpawnStage::WaitingSpawn) {
            scarlett::abi::NativeHandle candidate{};
            bool ok = scarlett::abi::GetClosestPed(base, peer.spawnX, peer.spawnY, peer.spawnZ, 4.5f, candidate);
            if (!ok) {
                ok = scarlett::abi::GetClosestPed(base, peer.targetX, peer.targetY, peer.targetZ, 4.5f, candidate);
            }
            if (ok && candidate.IsValid() && candidate != localPed && !IsHandleOwnedUnlocked(candidate, peer.id)) {
                scarlett::abi::SetEntityAsMissionEntity(base, candidate, true, true);
                scarlett::abi::SetEntityInvincible(base, candidate, true);
                scarlett::abi::SetBlockingOfNonTemporaryEvents(base, candidate, true);
                scarlett::abi::SetEntityHeading(base, candidate, peer.targetHeadingRad);
                peer.ped = candidate;
                peer.stage = SpawnStage::Active;
                peer.lastTaskMs = 0;
                char spawnBuf[192];
                std::snprintf(
                    spawnBuf,
                    sizeof(spawnBuf),
                    "Spawned 3D ped for remote peer: %s (handle=0x%llX:0x%llX)",
                    peer.id.c_str(),
                    static_cast<unsigned long long>(candidate.lo),
                    static_cast<unsigned long long>(candidate.hi));
                pendingLogs_.push_back(spawnBuf);
                return;
            }
            if (nowMs - peer.spawnReqMs > 4000) {
                peer.stage = SpawnStage::Idle;
                peer.nextRetryMs = nowMs + 3000;
                pendingLogs_.push_back("3D ped spawn timeout for " + peer.id + " (retrying)");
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

        scarlett::abi::Vec3 cur = scarlett::abi::GetEntityCoords(base, peer.ped, true);
        float dx = peer.targetX - cur.x;
        float dy = peer.targetY - cur.y;
        float dz = peer.targetZ - cur.z;
        float dist2d = std::sqrt(dx * dx + dy * dy);
        float dist3d = std::sqrt(dx * dx + dy * dy + dz * dz);

        if (dist3d > 12.0f || std::fabs(dz) > 4.0f) {
            scarlett::abi::SetEntityCoordsNoOffset(base, peer.ped, peer.targetX, peer.targetY, peer.targetZ);
            scarlett::abi::SetEntityHeading(base, peer.ped, peer.targetHeadingRad);
            peer.lastTaskMs = nowMs;
            return;
        }

        if (dist2d >= 0.35f) {
            if (nowMs - peer.lastTaskMs >= 250) {
                float speed = (dist2d > 3.5f) ? 2.5f : 1.35f;
                scarlett::abi::TaskGoStraightToCoord(
                    base, peer.ped, peer.targetX, peer.targetY, peer.targetZ, speed, 2000, peer.targetHeadingRad);
                peer.lastTaskMs = nowMs;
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
