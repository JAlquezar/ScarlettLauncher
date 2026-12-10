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

    void OnSyncPacket(
        const std::string& peerId,
        float x,
        float y,
        float z,
        float headingRad,
        uint64_t vehModel,
        ULONGLONG nowMs,
        uint64_t pedModel64 = 0,
        const std::string& displayName = "",
        int32_t wantedLevel = 0) {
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
            peer.wantedLevel = (std::max)(0, (std::min)(5, wantedLevel));
            peer.lastPacketMs = nowMs;
            peers_.emplace(peerId, peer);
            pendingEvents_.push_back(PeerEvent{"join", peer.displayName, false});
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
        if (nowMs > existing.lastPacketMs) {
            float dt = static_cast<float>(nowMs - existing.lastPacketMs) / 1000.0f;
            if (dt >= 0.015f && dt <= 1.0f) {
                float vx = (x - existing.targetX) / dt;
                float vy = (y - existing.targetY) / dt;
                float vz = (z - existing.targetZ) / dt;
                float spd = std::sqrt(vx * vx + vy * vy);
                if (spd > 12.0f && spd > 0.001f) {
                    float scale = 12.0f / spd;
                    vx *= scale;
                    vy *= scale;
                }
                existing.velX = existing.velX * 0.55f + vx * 0.45f;
                existing.velY = existing.velY * 0.55f + vy * 0.45f;
                existing.velZ = existing.velZ * 0.55f + vz * 0.45f;
            } else if (dt > 1.0f) {
                existing.velX = 0.0f;
                existing.velY = 0.0f;
                existing.velZ = 0.0f;
            }
        }
        existing.wantedLevel = (std::max)(0, (std::min)(5, wantedLevel));
        existing.targetX = x;
        existing.targetY = y;
        existing.targetZ = z;
        existing.targetHeadingRad = std::isfinite(headingRad) ? headingRad : existing.targetHeadingRad;
        existing.vehModel = vehModel;
        existing.lastPacketMs = nowMs;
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
        std::vector<scarlett::ui::NametagItem>& outNametags) {
        outNametags.clear();
        std::lock_guard<std::mutex> lock(mu_);

        for (auto it = peers_.begin(); it != peers_.end();) {
            RemotePeer& peer = it->second;
            if (nowMs - peer.lastPacketMs > kPeerTimeoutMs) {
                if (peer.blipHandle != 0) {
                    scarlett::abi::RemoveBlip(base, peer.blipHandle);
                }
                if (peer.ped.IsValid()) {
                    scarlett::abi::SafeDeletePed(base, peer.ped);
                }
                pendingEvents_.push_back(PeerEvent{"leave", peer.displayName, false});
                pendingLogs_.push_back("Despawned remote peer (timeout): " + peer.id);
                it = peers_.erase(it);
                continue;
            }

            TickSinglePeer(base, localPed, localPos, localPlayerName, fallbackPedModel64, nowMs, pedTaskTypeId, peer, outNametags);
            ++it;
        }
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
        scarlett::abi::SetBlockingOfNonTemporaryEvents(base, candidate, true);
        scarlett::abi::SetEntityHeading(base, candidate, peer.targetHeadingRad);

        peer.cachedMaxHealth = (maxHp > 0) ? maxHp : ((hp > 0) ? hp : 200);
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
            peer.ped = scarlett::abi::NativeHandle{};
            peer.stage = SpawnStage::Idle;
            peer.nextRetryMs = nowMs + 1000;
            return;
        }

        int32_t hp = scarlett::abi::GetEntityHealth(base, peer.ped);
        if (scarlett::abi::IsPedDeadOrDying(base, peer.ped) || hp <= 0) {
            peer.stage = SpawnStage::DeadRespawnWait;
            peer.deadSinceMs = nowMs;
            std::string killer = localPlayerName.empty() ? scarlett::i18n::Tr("Player", "Jugador") : localPlayerName;
            pendingEvents_.push_back(PeerEvent{"kill", killer + "|" + peer.displayName, true});
            pendingLogs_.push_back("Remote peer killed: " + peer.displayName + " (respawning in 4s)");
            return;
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
            float sx = 0.0f;
            float sy = 0.0f;
            bool w2sOk = scarlett::abi::GetScreenCoordFromWorldCoord(base, cur.x, cur.y, cur.z + 1.05f, sx, sy);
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
                outNametags.push_back(scarlett::ui::NametagItem{peer.displayName, sx, sy, distToLocal, hpPct, false});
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
            float goalX = peer.targetX + peer.velX * 0.30f;
            float goalY = peer.targetY + peer.velY * 0.30f;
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
};

}  // namespace scarlett::peers