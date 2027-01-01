// SPDX-License-Identifier: Apache-2.0
// Clean-room 3D remote peer ped lifecycle manager for ScarlettNet.asi v2.25.0.
#pragma once

#include "ModelKey.h"
#include "GameAbi.h"
#include "GameBackend.h"
#include "GameRoom.h"
#include "MapCalls.h"
#include "MapMarks.h"
#include "NameSight.h"
#include "NametagOverlay.h"
#include "NativeI18n.h"
#include "Police.h"
#include "RemotePeerDamage.h"
#include "RemotePeerTypes.h"
#include "SyncTraceLog.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <deque>
#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace scarlett::peers {

class RemotePeerManager {
public:
    static constexpr size_t kMaxRemotePeers = 32;
    static constexpr ULONGLONG kPeerTimeoutMs = 30000;
    static constexpr ULONGLONG kWheelSilentMs = 5000;  // SeatSilentMs of the server
    static constexpr ULONGLONG kDepartedQuarantineMs = 2000;
    static constexpr float kSpawnRangeMeters = 340.0f;
    static constexpr int32_t kDamageProbeHealth = 1000;

    using AdoptAmbientVehFn = std::function<bool(uintptr_t, uint64_t, float, float, float, scarlett::abi::NativeHandle&, uint32_t&)>;
    using EvictDupAmbientFn = std::function<void(uintptr_t, uint64_t, float, float, float, scarlett::abi::NativeHandle, ULONGLONG)>;

    void SetGameBackend(scarlett::backend::IGameBackend* backend) noexcept {
        backend_.store(backend, std::memory_order_release);
    }

    void SetAmbientBridge(AdoptAmbientVehFn adoptFn, EvictDupAmbientFn evictFn) {
        std::lock_guard<std::mutex> lock(mu_);
        adoptAmbientFn_ = std::move(adoptFn);
        evictDupAmbientFn_ = std::move(evictFn);
    }

    /// Answers true when the entity registry takes care of that vehicle. The handle is empty until it exists.
    using ResolveVehicleFn = std::function<bool(uint32_t, scarlett::abi::NativeHandle&)>;
    void SetVehicleRegistry(ResolveVehicleFn fn) {
        std::lock_guard<std::mutex> lock(mu_);
        resolveVehicle_ = std::move(fn);
    }

    /// The local player sits in a vehicle that the previous system created for somebody else.
    bool IsPeerOwnCopy(const scarlett::abi::NativeHandle& veh) const {
        if (!veh.IsValid()) return false;
        std::lock_guard<std::mutex> lock(mu_);
        for (const auto& kv : peers_) if (!kv.second.vehicleIsShared && kv.second.vehicle == veh) return true;
        return false;
    }

    // ---- Full synchronization (LiveSync.h)

    /// With it on, what the characters of this game do to a copy has to be seen, also where players cannot hurt each other.
    void SetFullSync(bool on) { fullSync_.store(on, std::memory_order_relaxed); }

    /// Whether a copy that runs and falls behind is put a few centimetres further on now and then. Only a game shows whether its legs like it.
    void SetCatchUp(bool on) { catchUp_.store(on, std::memory_order_relaxed); }

    /// The copies that are standing in the world, and where their players are now.
    std::vector<live::PeerView> LivePeers(uintptr_t base, ULONGLONG nowMs) const {
        std::vector<live::PeerView> out;
        std::lock_guard<std::mutex> lock(mu_);
        const float longest = adaptiveExtrapMaxSec_.load(std::memory_order_relaxed);
        for (const auto& kv : peers_) {
            const RemotePeer& p = kv.second;
            if (p.stage != SpawnStage::Active || !p.ped.IsValid() || !scarlett::abi::DoesEntityExist(base, p.ped)) continue;
            const ULONGLONG age = p.lastPacketMs != 0 ? scarlett::abi::ElapsedMs(nowMs, p.lastPacketMs) : 0ULL;
            const double ahead = (std::min)(static_cast<double>(longest), age / 1000.0);
            live::PeerView v;
            v.id = p.id;
            v.ped = p.ped;
            v.vehicle = p.vehicle;
            v.alive = p.syncedHealth > 0;
            v.aiming = p.isAiming;
            v.shooting = p.isShooting;
            v.seat = p.seat;
            v.weapon = p.weaponHash;
            v.heading = p.targetHeadingRad;
            if (age < 500ULL) { v.vx = p.packetVelX; v.vy = p.packetVelY; v.vz = p.packetVelZ; }
            v.x = p.targetX + v.vx * ahead;
            v.y = p.targetY + v.vy * ahead;
            v.z = p.targetZ + v.vz * ahead * 0.5;
            out.push_back(std::move(v));
        }
        return out;
    }

    void SetBlast(const scarlett::abi::Vec3& at, ULONGLONG nowMs) {
        std::lock_guard<std::mutex> lock(mu_);
        blastAt_ = at;
        blastMs_ = nowMs;
    }

    /// Who is getting into a vehicle or out of it here, door and all. Only they may say where they are.
    void SetBoards(const std::vector<std::string>& ids) {
        std::lock_guard<std::mutex> lock(mu_);
        for (auto& kv : peers_) kv.second.boards = std::find(ids.begin(), ids.end(), kv.first) != ids.end();
    }

    /// Those copies are taken away and made again in the same place.
    void MakeAgain(const std::vector<std::string>& ids) {
        std::lock_guard<std::mutex> lock(mu_);
        for (const std::string& id : ids) if (const auto it = peers_.find(id); it != peers_.end()) it->second.again = true;
    }

    /// Who was heard in the last frame.
    std::vector<std::string> Speaking() const {
        std::lock_guard<std::mutex> lock(mu_);
        return std::vector<std::string>(speakingIds_.begin(), speakingIds_.end());
    }

    /// A held copy gets no orders from here until it is let go. Then the usual ones begin again.
    void SetHolds(const std::vector<std::pair<std::string, live::Hold>>& holds) {
        std::lock_guard<std::mutex> lock(mu_);
        for (auto& kv : peers_) {
            RemotePeer& p = kv.second;
            live::Hold hold = live::Hold::None;
            for (const auto& h : holds) if (h.first == kv.first) hold = h.second;
            const bool stays = hold == live::Hold::Place && p.hold == live::Hold::Place;
            if (!stays && (hold != live::Hold::None || p.hold != live::Hold::None)) RestFoot(p);
            p.hold = hold;
        }
    }

    /// The copies with the real posture of their player. LiveSync.h already puts them in their place, and here they are only told to
    /// walk: the legs that are seen are those of the posture, and the steps that are heard are those of this game.
    void SetPosed(const std::vector<live::PosedCopy>& posed) {
        std::lock_guard<std::mutex> lock(mu_);
        for (auto& kv : peers_) {
            RemotePeer& p = kv.second;
            const auto it = std::find_if(posed.begin(), posed.end(), [&](const live::PosedCopy& o) { return o.id == kv.first; });
            const bool now = it != posed.end();
            if (now != p.posed) RestFoot(p);
            p.posed = now;
            if (now) { p.posedX = it->x; p.posedY = it->y; p.posedVx = it->vx; p.posedVy = it->vy; }
        }
    }

    void CollectHealth(std::vector<std::pair<std::string, int32_t>>& out) const {
        std::lock_guard<std::mutex> lock(mu_);
        for (const auto& kv : peers_) out.emplace_back(kv.first, kv.second.syncedHealth);
    }

    /// One of the two leads: their clothes are pieces that can be put on one by one.
    static bool IsLead(uint64_t model) { return IsProtagonistModel64(model); }

    static bool IsBotId(const std::string& id) {
        return id.rfind("scarlett-bot", 0) == 0;
    }

    void SetAdaptiveDelayMs(double delayMs) noexcept {
        float clampedSec = static_cast<float>((std::max)(0.06, (std::min)(0.22, delayMs / 1000.0)));
        adaptiveExtrapMaxSec_.store(clampedSec, std::memory_order_relaxed);
    }

    void OnSyncPacket(const PeerSyncSample& s) {
        if (s.id.empty() || !std::isfinite(s.x) || !std::isfinite(s.y) || !std::isfinite(s.z)) {
            return;
        }
        std::lock_guard<std::mutex> lock(mu_);
        if (!departedUntilMs_.empty()) {
            // A datagram that was already on its way must not bring back somebody who left.
            auto gone = departedUntilMs_.find(s.id);
            if (gone != departedUntilMs_.end()) {
                if (s.nowMs < gone->second) return;
                departedUntilMs_.erase(gone);
            }
        }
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
            peer.wantedLevel = std::clamp(s.wantedLevel, 0, scarlett::police::kMostStars);
            peer.lastPacketMs = s.nowMs;
            if (s.hasWireVelocity) {
                peer.packetVelX = s.velX;
                peer.packetVelY = s.velY;
                peer.packetVelZ = s.velZ;
                peer.hasWireVelocity = true;
                ClampPeerVelocity(peer);
            }
            ApplyExtraFields(peer, s, pendingLogs_);
            peers_.emplace(s.id, peer);
            pendingEvents_.push_back(PeerEvent{"join", peer.displayName});
            scarlett::trace::GlobalSyncTrace().Emit(
                "peer", "join", peer.id, s.pedModel, s.vehNetId,
                s.x, s.y, s.z,
                "name=" + peer.displayName + " seat=" + std::to_string(s.seat));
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
        const ULONGLONG gapMs = (existing.lastPacketMs != 0)
            ? scarlett::abi::ElapsedMs(s.nowMs, existing.lastPacketMs)
            : 0ULL;
        const bool stalled = existing.lastPacketMs != 0 && gapMs >= 220ULL;
        if (stalled) {
            // A packet gap is not a teleport: allow the client to catch up smoothly for
            // a time proportional to the outage instead of snapping backwards.
            const ULONGLONG recoveryMs = (std::max)(320ULL, (std::min)(1500ULL, gapMs * 2ULL));
            existing.smoothRecoveryUntilMs = s.nowMs + recoveryMs;
        }
        const float jumpDist2d = std::hypot(s.x - existing.targetX, s.y - existing.targetY);
        const float jumpDistZ = std::fabs(s.z - existing.targetZ);
        // Only a large jump received on a fresh packet is treated as a teleport. A jump
        // after a packet stall is almost always dead-reckoning catching up and must not
        // trigger a hard snap (that is the visible rubber-banding).
        const bool freshEnoughForTeleport = existing.lastPacketMs == 0 || gapMs < 250ULL;
        const bool isTeleportJump = freshEnoughForTeleport &&
            (jumpDist2d > 10.0f || jumpDistZ > 5.0f);
        if (isTeleportJump) {
            existing.packetVelX = 0.0f;
            existing.packetVelY = 0.0f;
            existing.packetVelZ = 0.0f;
            existing.hasSmoothFoot = false;
            existing.needsImmediateTaskClear = true;
            existing.vehicleNeedsSnap = true;
            existing.idleSinceMs = s.nowMs;
        }
        if (!s.displayName.empty()) {
            existing.displayName = s.displayName;
        }
        if (s.pedModel != 0 && s.pedModel != existing.requestedModel64) {
            char modelBuf[192];
            std::snprintf(
                modelBuf,
                sizeof(modelBuf),
                "[peer-model] %s requested pedModel 0x%llX -> 0x%llX",
                existing.displayName.c_str(),
                static_cast<unsigned long long>(existing.requestedModel64),
                static_cast<unsigned long long>(s.pedModel));
            pendingLogs_.push_back(modelBuf);
            scarlett::trace::GlobalSyncTrace().Emit(
                "peer_ped", "model_req", existing.id, s.pedModel, s.vehNetId,
                s.x, s.y, s.z, modelBuf);
            existing.requestedModel64 = s.pedModel;
            existing.loggedPedModelInvalid = false;
        } else if (s.pedModel != 0) {
            existing.requestedModel64 = s.pedModel;
        }
        if (s.hasWireVelocity && !isTeleportJump) {
            existing.packetVelX = s.velX;
            existing.packetVelY = s.velY;
            existing.packetVelZ = s.velZ;
            existing.hasWireVelocity = true;
            ClampPeerVelocity(existing);
        } else if (!isTeleportJump && s.nowMs > existing.lastPacketMs) {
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
        existing.wantedLevel = std::clamp(s.wantedLevel, 0, scarlett::police::kMostStars);
        existing.targetX = s.x;
        existing.targetY = s.y;
        existing.targetZ = s.z;
        existing.targetHeadingRad = std::isfinite(s.headingRad) ? s.headingRad : existing.targetHeadingRad;
        ApplyExtraFields(existing, s, pendingLogs_);
        existing.lastPacketMs = s.nowMs;
    }

    void OnShotPacket(
        const std::string& peerId,
        float sx,
        float sy,
        float sz,
        float ex,
        float ey,
        float ez,
        uint32_t wpnHash,
        ULONGLONG nowMs) {
        if (peerId.empty() || !IsFinite3(sx, sy, sz) || !IsFinite3(ex, ey, ez)) {
            return;
        }
        std::lock_guard<std::mutex> lock(mu_);
        auto it = peers_.find(peerId);
        if (it == peers_.end()) return;
        RemotePeer& peer = it->second;
        if (peer.pendingShots.size() >= 4) {
            peer.pendingShots.erase(peer.pendingShots.begin());
        }
        peer.pendingShots.push_back(PendingRemoteShot{sx, sy, sz, ex, ey, ez, wpnHash, nowMs});
    }

    std::string GetPeerDisplayName(const std::string& peerId) {
        if (peerId.empty()) return "";
        std::lock_guard<std::mutex> lock(mu_);
        auto it = peers_.find(peerId);
        if (it != peers_.end() && !it->second.displayName.empty()) {
            return it->second.displayName;
        }
        return ResolveDisplayName(peerId, "");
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
            bool isBot = IsBotId(kv.first);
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

    /// The server removed this player: the next tick deletes the ped, the blip and the vehicle.
    void MarkDeparted(const std::string& peerId, ULONGLONG nowMs) {
        std::lock_guard<std::mutex> lock(mu_);
        for (auto it = departedUntilMs_.begin(); it != departedUntilMs_.end();) {
            it = nowMs >= it->second ? departedUntilMs_.erase(it) : std::next(it);
        }
        departedUntilMs_[peerId] = nowMs + kDepartedQuarantineMs;
        auto it = peers_.find(peerId);
        if (it != peers_.end()) it->second.departed = true;
    }

    /// Our level already matches what the others had: do not offer it again.
    void SettleSharedWanted(int32_t level) {
        std::lock_guard<std::mutex> lock(mu_);
        for (auto& kv : peers_) {
            if (kv.second.wantedLevel <= level) kv.second.wantedShare.Settle(kv.second.wantedLevel);
        }
    }

    int32_t GetAccompliceWantedLevel(
        const scarlett::abi::Vec3& localPos,
        uint32_t localVehNetId,
        int32_t localWanted,
        std::string& outSourceName,
        bool& outSharedVehicle) {
        std::lock_guard<std::mutex> lock(mu_);
        int32_t bestNonBot = 0;
        std::string bestNonBotName;
        bool bestNonBotSameVeh = false;
        int32_t bestAny = 0;
        std::string bestAnyName;
        bool bestAnySameVeh = false;

        for (auto& kv : peers_) {
            RemotePeer& p = kv.second;
            const bool sameVeh = (localVehNetId != 0 && p.vehNetId == localVehNetId && p.seat >= 0);
            const float dx = p.targetX - localPos.x;
            const float dy = p.targetY - localPos.y;
            const float dz = p.targetZ - localPos.z;
            const float dist = std::sqrt(dx * dx + dy * dy + dz * dz);
            const bool isBot = IsBotId(kv.first);
            const float maxRange = isBot ? 35.0f : 60.0f;
            const bool inRange = sameVeh || dist <= maxRange;
            const bool farAway = !sameVeh && dist > maxRange + scarlett::rules::WantedShare::kForgetMarginMeters;
            if (p.wantedShare.Offer(p.wantedLevel, inRange, farAway, localWanted) <= 0) continue;

            if (!isBot && p.wantedLevel > bestNonBot) {
                bestNonBot = p.wantedLevel;
                bestNonBotName = p.displayName;
                bestNonBotSameVeh = sameVeh;
            }
            if (p.wantedLevel > bestAny) {
                bestAny = p.wantedLevel;
                bestAnyName = p.displayName;
                bestAnySameVeh = sameVeh;
            }
        }
        if (bestNonBot > 0) {
            outSourceName = bestNonBotName;
            outSharedVehicle = bestNonBotSameVeh;
            return bestNonBot;
        }
        outSourceName = bestAnyName;
        outSharedVehicle = bestAnySameVeh;
        return bestAny;
    }

    /// Something is being created right now. A far player who does not exist here yet does not count.
    bool HasTaskInFlight() const {
        std::lock_guard<std::mutex> lock(mu_);
        for (const auto& kv : peers_) if (kv.second.asyncTaskPtr != 0 || kv.second.vehSpawnTask != 0) return true;
        return false;
    }

    bool HasPendingAsyncWork() {
        std::lock_guard<std::mutex> lock(mu_);
        for (const auto& kv : peers_) {
            const RemotePeer& p = kv.second;
            if (p.stage == SpawnStage::Idle ||
                p.stage == SpawnStage::WaitingSpawn ||
                p.asyncTaskPtr != 0 ||
                p.vehSpawnTask != 0 ||
                p.vehSpawnQueued) {
                return true;
            }
            if (p.stage == SpawnStage::Active && p.ped.IsValid()) {
                if (p.seat >= 0 && p.vehModel != 0 && !peerNeedsNoVehicle(p) &&
                    !p.vehicle.IsValid() && !p.vehicleIsShared && !InRegistryUnlocked(p.vehNetId)) {
                    return true;
                }
                if (p.hand.WantsToGive(p.weaponHash)) {
                    return true;
                }
            }
        }
        return false;
    }

    static bool peerNeedsNoVehicle(const RemotePeer& p) {
        return p.vehModelRejectedFor != 0 && p.vehModelRejectedFor == p.vehModel;
    }

    bool HasPendingSpawns() {
        return HasPendingAsyncWork();
    }

    void OnVehicleDamagePacket(
        const std::string& peerId,
        uint32_t vehNetId,
        int32_t engHp,
        int32_t bodyHp,
        uint8_t tyreMask,
        uint8_t doorMask,
        uint8_t winMask,
        const uint8_t* deformZones = nullptr,
        const char* src = "legacy") {
        if (peerId.empty()) return;
        std::lock_guard<std::mutex> lock(mu_);
        auto apply = [&](RemotePeer& p) {
            if (vehNetId != 0 && p.vehNetId != 0 && vehNetId != p.vehNetId) return;
            bool significant = !p.hasVehDamage ||
                p.dmgTyreMask != tyreMask ||
                p.dmgDoorMask != doorMask ||
                p.dmgWinMask != winMask ||
                std::abs(p.dmgEngHp - engHp) > 100 ||
                std::abs(p.dmgBodyHp - bodyHp) > 100;
            p.dmgEngHp = engHp;
            p.dmgBodyHp = bodyHp;
            p.dmgTyreMask = tyreMask;
            p.dmgDoorMask = doorMask;
            p.dmgWinMask = winMask;
            if (deformZones != nullptr) {
                std::memcpy(p.dmgDeformZones, deformZones, sizeof(p.dmgDeformZones));
            }
            p.hasVehDamage = true;
            if (significant) {
                char rxBuf[200];
                std::snprintf(
                    rxBuf,
                    sizeof(rxBuf),
                    "[veh-dmg-rx] src=%s peer=%s netId=0x%08X eng=%d body=%d tyres=0x%02X doors=0x%02X wins=0x%02X",
                    src ? src : "legacy",
                    p.displayName.c_str(),
                    vehNetId != 0 ? vehNetId : p.vehNetId,
                    engHp,
                    bodyHp,
                    static_cast<unsigned int>(tyreMask),
                    static_cast<unsigned int>(doorMask),
                    static_cast<unsigned int>(winMask));
                pendingLogs_.push_back(rxBuf);
                scarlett::trace::GlobalSyncTrace().Emit(
                    "veh_dmg", "rx", p.id, p.vehModel, vehNetId != 0 ? vehNetId : p.vehNetId,
                    p.targetX, p.targetY, p.targetZ, rxBuf);
            }
        };
        auto it = peers_.find(peerId);
        if (it != peers_.end()) {
            apply(it->second);
            return;
        }
        if (vehNetId != 0) {
            for (auto& kv : peers_) {
                if (kv.second.vehNetId == vehNetId) {
                    apply(kv.second);
                }
            }
        }
    }

    void CollectActiveEntityHandles(std::vector<scarlett::abi::NativeHandle>& outHandles) const {
        std::lock_guard<std::mutex> lock(mu_);
        for (const auto& kv : peers_) {
            if (kv.second.ped.IsValid()) outHandles.push_back(kv.second.ped);
            if (kv.second.vehicle.IsValid()) outHandles.push_back(kv.second.vehicle);
        }
    }

    static std::string FormatWorldTagLabel(
        const std::string& displayName,
        float distToLocal,
        bool dead,
        bool shooting,
        bool speaking) {
        std::string safeName = displayName.empty() ? "Player" : displayName;
        char buf[96];
        const char* micPfx = speaking ? "[MIC] " : "";
        const char* shootSfx = shooting ? " [!]" : "";
        if (dead) {
            std::snprintf(buf, sizeof(buf), "%s [KO]", safeName.c_str());
        } else if (distToLocal < 10.0f) {
            std::snprintf(buf, sizeof(buf), "%s%s %.1fm%s", micPfx, safeName.c_str(), distToLocal, shootSfx);
        } else {
            std::snprintf(buf, sizeof(buf), "%s%s %.0fm%s", micPfx, safeName.c_str(), distToLocal, shootSfx);
        }
        return std::string(buf);
    }

    void CollectSpeakerPositions(std::vector<std::tuple<std::string, float, float, float>>& out) const {
        out.clear();
        std::lock_guard<std::mutex> lock(mu_);
        for (const auto& kv : peers_) {
            out.emplace_back(kv.first, kv.second.targetX, kv.second.targetY, kv.second.targetZ);
        }
    }

    void CollectWorldTagSnapshots(
        uintptr_t base,
        const scarlett::abi::Vec3& localPos,
        const std::unordered_set<std::string>& speakingIds,
        std::vector<WorldTagSnapshot>& out) const {
        out.clear();
        if (studioIsolated_) return;
        std::lock_guard<std::mutex> lock(mu_);
        for (const auto& kv : peers_) {
            const RemotePeer& p = kv.second;
            const bool inVeh = (p.seat >= 0 && p.vehicle.IsValid() && scarlett::abi::DoesEntityExist(base, p.vehicle));
            const float maxRange = static_cast<float>(sight::NameChoices::kMost);
            float wx = p.targetX;
            float wy = p.targetY;
            float wz = p.targetZ + 1.15f;
            if (inVeh && p.hasRender) {
                wx = p.renderX;
                wy = p.renderY;
                wz = p.renderZ + (p.seat == 0 ? 1.6f : 1.5f);
            } else if (p.stage == SpawnStage::Active && p.ped.IsValid() && scarlett::abi::DoesEntityExist(base, p.ped)) {
                scarlett::abi::Vec3 feet = scarlett::abi::GetEntityCoords(base, p.ped, true);
                scarlett::abi::Vec3 anchor = ResolveNametagAnchor(base, p, feet);
                wx = anchor.x;
                wy = anchor.y;
                wz = anchor.z;
            } else if (p.stage == SpawnStage::DeadRespawnWait && p.ped.IsValid() && scarlett::abi::DoesEntityExist(base, p.ped)) {
                scarlett::abi::Vec3 cur = scarlett::abi::GetEntityCoords(base, p.ped, false);
                wx = cur.x;
                wy = cur.y;
                wz = cur.z + 0.7f;
            }
            const float distToLocal = std::sqrt(
                (wx - localPos.x) * (wx - localPos.x) +
                (wy - localPos.y) * (wy - localPos.y) +
                (wz - localPos.z) * (wz - localPos.z));
            if (distToLocal > maxRange || !sight_.InRange(distToLocal, inVeh) || !sight_.Shows(p.id, GetTickCount64())) continue;

            const bool isDead = (p.stage == SpawnStage::DeadRespawnWait) || (p.syncedHealth <= 0);
            const bool isSpeaking = speakingIds.count(p.id) != 0;
            const float maxHp = static_cast<float>((std::max)(1, p.cachedMaxHealth));
            WorldTagSnapshot tag{};
            tag.id = p.id;
            tag.label = FormatWorldTagLabel(p.displayName, distToLocal, isDead, p.isShooting, isSpeaking);
            tag.wx = wx;
            tag.wy = wy;
            tag.wz = wz;
            tag.healthFrac = isDead ? 0.0f : (std::max)(0.0f, (std::min)(1.0f, static_cast<float>(p.syncedHealth) / maxHp));
            tag.armourFrac = isDead ? 0.0f : (std::max)(0.0f, (std::min)(1.0f, static_cast<float>(p.armour) / 100.0f));
            tag.dead = isDead;
            tag.speaking = isSpeaking;
            out.push_back(std::move(tag));
        }
    }

    sight::NameChoices Names() const { std::lock_guard<std::mutex> lock(mu_); return sight_.Choices(); }
    void ChooseNames(const sight::NameChoices& c) { std::lock_guard<std::mutex> lock(mu_); sight_.Choose(c); }

    /// Who is behind a wall has no name over the head. In the thread of the game, once in each frame.
    void LookForWalls(uintptr_t base, const scarlett::abi::NativeHandle& ped, const scarlett::abi::NativeHandle& vehicle, ULONGLONG nowMs) {
        if (studioIsolated_) return;
        std::lock_guard<std::mutex> lock(mu_);
        scarlett::abi::Vec3 eye{};
        sight_.Tick(nowMs, [&](const std::string& id) {
            const auto it = peers_.find(id);
            if (it == peers_.end()) return sight::Line::Unknown;
            const RemotePeer& p = it->second;
            const bool aboard = p.seat >= 0 && p.vehicle.IsValid() && p.hasRender;
            scarlett::abi::Vec3 head{p.renderX, p.renderY, p.renderZ + 0.9f, 0.0f};
            if (!aboard) {
                if (!p.ped.IsValid() || !scarlett::abi::DoesEntityExist(base, p.ped)) return sight::Line::Unknown;
                head = ResolveNametagAnchor(base, p, scarlett::abi::GetEntityCoords(base, p.ped, true));
                head.z -= 0.36f;
            }
            if (eye.x == 0.0f && eye.y == 0.0f) eye = scarlett::abi::GetGameplayCamCoord(base);
            if (!IsFinite3(head.x, head.y, head.z) || !IsFinite3(eye.x, eye.y, eye.z)) return sight::Line::Unknown;
            scarlett::abi::Vec3 at{};
            scarlett::abi::NativeHandle what{};
            const int met = scarlett::abi::FirstInTheWay(base, eye, head, vehicle.IsValid() ? vehicle : ped, at, what);
            if (met < 0) return sight::Line::Unknown;
            if (met == 0) return sight::Line::Clear;
            if (what.IsValid()) {
                if (what == ped || what == vehicle) return sight::Line::Clear;
                // Another player who crosses is not a wall.
                for (const auto& other : peers_) if (what == other.second.ped || (aboard && what == p.vehicle)) return sight::Line::Clear;
            }
            const float dx = at.x - head.x, dy = at.y - head.y, dz = at.z - head.z;
            return dx * dx + dy * dy + dz * dz < sight::kHeadRoom * sight::kHeadRoom ? sight::Line::Clear : sight::Line::Blocked;
        });
    }

    /// The mark of each player on the map. The change is made in the next frame.
    void SetBlipsWanted(bool wanted) { blipsWanted_.store(wanted); }

    void SetSpeakingPeerIds(std::unordered_set<std::string> ids) {
        std::lock_guard<std::mutex> lock(mu_);
        speakingIds_ = std::move(ids);
    }

    void SetStudioIsolation(bool isolated) {
        studioIsolated_ = isolated;
    }

    void TrySubmitPendingSpawnsOnMatchingProgram(
        uintptr_t base,
        scarlett::abi::NativeHandle localPed,
        const scarlett::abi::Vec3& localPos,
        uint64_t fallbackPedModel64,
        ULONGLONG nowMs,
        int32_t pedTaskTypeId,
        bool allowNewSpawns = true) {
        if (!base || !localPed.IsValid() || pedTaskTypeId < 0) return;
        std::lock_guard<std::mutex> lock(mu_);
        for (auto& kv : peers_) {
            RemotePeer& peer = kv.second;
            if (peer.stage == SpawnStage::Idle) {
                float dx = peer.targetX - localPos.x;
                float dy = peer.targetY - localPos.y;
                float dist2d = std::sqrt(dx * dx + dy * dy);
                if (allowNewSpawns && !HasInFlightSpawnTaskUnlocked() &&
                    dist2d <= kSpawnRangeMeters && nowMs >= peer.nextRetryMs) {
                    TryQueuePedSpawnUnlocked(base, localPos, fallbackPedModel64, nowMs, pedTaskTypeId, peer, false);
                }
            } else if (peer.stage == SpawnStage::Active && peer.ped.IsValid()) {
                if (allowNewSpawns && !HasInFlightSpawnTaskUnlocked() &&
                    peer.seat >= 0 && peer.vehModel != 0 && !peer.vehicle.IsValid() &&
                    !peer.vehicleIsShared && !peer.vehicleNeedsRespawn && !InRegistryUnlocked(peer.vehNetId) &&
                    peer.vehSpawnTask == 0 && nowMs >= peer.nextRetryMs &&
                    (peer.vehModelRejectedFor == 0 || peer.vehModelRejectedFor != peer.vehModel)) {
                    float dx = peer.targetX - localPos.x;
                    float dy = peer.targetY - localPos.y;
                    float dist2d = std::sqrt(dx * dx + dy * dy);
                    if (dist2d <= kSpawnRangeMeters) {
                        scarlett::abi::NativeHandle adopted{};
                        uint32_t adoptedAmbId = 0;
                        if (adoptAmbientFn_ &&
                            adoptAmbientFn_(base, peer.vehModel, peer.targetX, peer.targetY, peer.targetZ, adopted, adoptedAmbId) &&
                            adopted.IsValid()) {
                            (void)adoptedAmbId;
                            CompleteVehicleSpawnUnlocked(base, peer, adopted, "AmbientAdopt");
                            scarlett::abi::NativeHandle curLocalVeh{};
                            int32_t curLocalSeat = scarlett::abi::kNativeNoSeat;
                            if (scarlett::abi::IsPedInAnyVehicle(base, localPed)) {
                                curLocalVeh = scarlett::abi::GetVehiclePedIsIn(base, localPed);
                                curLocalSeat = scarlett::abi::GetSeatPedIsUsing(base, localPed);
                            }
                            ApplyVehicleSeatingAndProtectionUnlocked(base, nowMs, peer, localPed, curLocalVeh, curLocalSeat);
                        } else {
                            TryQueueVehicleSpawnUnlocked(base, nowMs, pedTaskTypeId, peer);
                        }
                    }
                }
                if (peer.hold != live::Hold::Body) ApplyPeerWeapon(base, pedTaskTypeId, nowMs, peer);
            }
        }
    }

    bool OwnsPed(const scarlett::abi::NativeHandle& h) {
        if (!h.IsValid()) return false;
        std::lock_guard<std::mutex> lock(mu_);
        for (const auto& kv : peers_) {
            if (kv.second.ped == h) return true;
        }
        return false;
    }

    bool OwnsEntity(const scarlett::abi::NativeHandle& h) const {
        if (!h.IsValid()) return false;
        std::lock_guard<std::mutex> lock(mu_);
        for (const auto& kv : peers_) {
            if (kv.second.ped == h || kv.second.vehicle == h) return true;
        }
        return false;
    }

    // Executes strictly on the RAGE 9 script thread (inside SEH RunGuarded), ~60 Hz.
    void PollPendingAsyncFast(
        uintptr_t base,
        scarlett::abi::NativeHandle localPed,
        scarlett::abi::NativeHandle localVehicle,
        uint64_t fallbackPedModel64,
        int32_t localNativeSeat,
        ULONGLONG nowMs,
        const std::vector<scarlett::abi::NativeHandle>& excludedHandles = {}) {
        if (!base || !localPed.IsValid()) return;
        std::lock_guard<std::mutex> lock(mu_);
        PumpOrphanVehiclesUnlocked(base, nowMs, localPed, localVehicle, excludedHandles);

        for (auto& kv : peers_) {
            RemotePeer& peer = kv.second;
            if (peer.stage == SpawnStage::WaitingSpawn && peer.asyncTaskPtr != 0) {
                scarlett::abi::NativeHandle candidate{};
                uint8_t taskState = 0;
                if (scarlett::abi::ReadCompletedPedTask(base, peer.asyncTaskPtr, candidate, taskState)) {
                    if (candidate.IsValid() &&
                        candidate != localPed &&
                        candidate != localVehicle &&
                        !ContainsHandle(excludedHandles, candidate) &&
                        !IsHandleOwnedUnlocked(candidate, peer.id) &&
                        !IsVehicleOwnedUnlocked(candidate, peer.id) &&
                        scarlett::abi::DoesEntityExist(base, candidate)) {
                        if (ValidateSpawnedPedCandidateUnlocked(base, candidate, peer, nowMs)) {
                            BindSpawnedPed(base, localPed, candidate, "Task<Ped>@60Hz", fallbackPedModel64, nowMs, peer);
                        }
                    } else {
                        peer.asyncTaskPtr = 0;
                        peer.stage = SpawnStage::Idle;
                        peer.nextRetryMs = nowMs + 350;
                    }
                    continue;
                }
                if (taskState > peer.pedSpawnPeakState) {
                    peer.pedSpawnPeakState = taskState;
                }
                const bool pedGcSwept =
                    (peer.pedSpawnPeakState != 0 && taskState == 0) ||
                    (taskState == 0 && scarlett::abi::ElapsedMs(nowMs, peer.spawnReqMs) >= 2200ULL);
                if (taskState == 6 || taskState == 7 || pedGcSwept) {
                    scarlett::abi::NativeHandle fb{};
                    bool ok = scarlett::abi::GetClosestPed(base, peer.spawnX, peer.spawnY, peer.spawnZ, 5.0f, fb);
                    if (!ok) {
                        ok = scarlett::abi::GetClosestPed(base, peer.targetX, peer.targetY, peer.targetZ, 5.0f, fb);
                    }
                    if (ok &&
                        fb.IsValid() &&
                        fb != localPed &&
                        fb != localVehicle &&
                        !ContainsHandle(excludedHandles, fb) &&
                        !IsHandleOwnedUnlocked(fb, peer.id) &&
                        !IsVehicleOwnedUnlocked(fb, peer.id) &&
                        scarlett::abi::IsModelAPed64(base, peer.activeModel64) &&
                        scarlett::abi::GetEntityModel(base, fb) == peer.activeModel64) {
                        AbandonPedSpawnTaskUnlocked(peer, nowMs);
                        BindSpawnedPed(base, localPed, fb, "GetClosestPed@60Hz", fallbackPedModel64, nowMs, peer);
                        continue;
                    }
                    char failBuf[192];
                    std::snprintf(
                        failBuf,
                        sizeof(failBuf),
                        "3D ped async task %s for %s (state=%u, peak=%u, retrying)",
                        pedGcSwept ? "gc-swept" : "failed",
                        peer.displayName.c_str(),
                        static_cast<unsigned int>(taskState),
                        static_cast<unsigned int>(peer.pedSpawnPeakState));
                    pendingLogs_.push_back(failBuf);
                    AbandonPedSpawnTaskUnlocked(peer, nowMs);
                    peer.pedSpawnPeakState = 0;
                    peer.stage = SpawnStage::Idle;
                    peer.nextRetryMs = nowMs + (pedGcSwept ? 250ULL : 1200ULL);
                }
            } else if (peer.stage == SpawnStage::Active &&
                       peer.ped.IsValid() &&
                       peer.seat >= 0 &&
                       peer.vehModel != 0 &&
                       !peer.vehicle.IsValid() &&
                       peer.vehSpawnTask != 0) {
                scarlett::abi::NativeHandle ent{};
                uint8_t state = 0;
                if (scarlett::abi::ReadCompletedPedTask(base, peer.vehSpawnTask, ent, state) && ent.IsValid()) {
                    if (ent != localVehicle &&
                        ent != localPed &&
                        !ContainsHandle(excludedHandles, ent) &&
                        !IsVehicleOwnedUnlocked(ent, peer.id) &&
                        !IsHandleOwnedUnlocked(ent, peer.id) &&
                        scarlett::abi::DoesEntityExist(base, ent)) {
                        if (ValidateSpawnedVehicleCandidateUnlocked(base, ent, peer, nowMs)) {
                            CompleteVehicleSpawnUnlocked(base, peer, ent, "Task<Vehicle>@60Hz");
                            ApplyVehicleSeatingAndProtectionUnlocked(base, nowMs, peer, localPed, localVehicle, localNativeSeat);
                        }
                    } else {
                        peer.vehSpawnTask = 0;
                        peer.vehSpawnQueued = false;
                        peer.vehSpawnPeakState = 0;
                        peer.nextRetryMs = nowMs + 250;
                    }
                } else {
                    if (state > peer.vehSpawnPeakState) {
                        peer.vehSpawnPeakState = state;
                    }
                    const bool vehGcSwept =
                        (peer.vehSpawnPeakState != 0 && state == 0) ||
                        (state == 0 && scarlett::abi::ElapsedMs(nowMs, peer.vehSpawnMs) >= 2200ULL);
                    if (state == 6 || state == 7 || vehGcSwept) {
                        scarlett::abi::NativeHandle nearbyVeh = scarlett::abi::GetClosestVehicle(
                            base, peer.vehSpawnX, peer.vehSpawnY, peer.vehSpawnZ, 5.0f, peer.vehModel, 71);
                        if (!nearbyVeh.IsValid()) {
                            nearbyVeh = scarlett::abi::GetClosestVehicle(
                                base, peer.targetX, peer.targetY, peer.targetZ, 5.0f, peer.vehModel, 71);
                        }
                        if (nearbyVeh.IsValid() &&
                            nearbyVeh != localVehicle &&
                            nearbyVeh != localPed &&
                            !ContainsHandle(excludedHandles, nearbyVeh) &&
                            !IsVehicleOwnedUnlocked(nearbyVeh, peer.id) &&
                            !IsHandleOwnedUnlocked(nearbyVeh, peer.id) &&
                            scarlett::abi::DoesEntityExist(base, nearbyVeh) &&
                            scarlett::abi::IsModelAVehicle64(base, peer.vehModel) &&
                            scarlett::abi::GetEntityModel(base, nearbyVeh) == peer.vehModel) {
                            scarlett::abi::NativeHandle curDrv = scarlett::abi::GetPedInVehicleSeat(base, nearbyVeh, -1);
                            if (!curDrv.IsValid() || !IsHandleOwnedUnlocked(curDrv, peer.id)) {
                                AbandonVehSpawnTaskUnlocked(peer, nowMs);
                                CompleteVehicleSpawnUnlocked(base, peer, nearbyVeh, "GetClosestVehicle@60Hz");
                                ApplyVehicleSeatingAndProtectionUnlocked(base, nowMs, peer, localPed, localVehicle, localNativeSeat);
                                continue;
                            }
                        }
                        AbandonVehSpawnTaskUnlocked(peer, nowMs);
                        peer.vehSpawnPeakState = 0;
                        peer.nextRetryMs = nowMs + (vehGcSwept ? 250ULL : 1200ULL);
                        pendingLogs_.push_back("Remote vehicle async " + std::string(vehGcSwept ? "gc-swept" : "failed") + " for " + peer.displayName + " (retrying)");
                    }
                }
            }
        }
    }

    // Executes strictly on the RAGE 9 script thread (inside SEH RunGuarded), ~60 Hz.
    void TickVisualsFast(
        uintptr_t base,
        const scarlett::abi::Vec3& localPos,
        ULONGLONG nowMs,
        std::vector<scarlett::ui::NametagItem>& outNametags) {
        outNametags.clear();
        if (studioIsolated_) return;
        std::lock_guard<std::mutex> lock(mu_);
        for (auto& kv : peers_) {
            RemotePeer& peer = kv.second;
            if (peer.stage == SpawnStage::DeadRespawnWait) {
                if (peer.ped.IsValid() && scarlett::abi::DoesEntityExist(base, peer.ped)) {
                    scarlett::abi::Vec3 cur = scarlett::abi::GetEntityCoords(base, peer.ped, false);
                    float ldx = cur.x - localPos.x;
                    float ldy = cur.y - localPos.y;
                    float ldz = cur.z - localPos.z;
                    float distToLocal = std::sqrt(ldx * ldx + ldy * ldy + ldz * ldz);
                    if (sight_.InRange(distToLocal, false)) {
                        float sx = 0.0f;
                        float sy = 0.0f;
                        if (scarlett::abi::GetScreenCoordFromWorldCoord(base, cur.x, cur.y, cur.z + 0.7f, sx, sy) && sight_.Shows(peer.id, nowMs)) {
                            outNametags.push_back(scarlett::ui::NametagItem{peer.displayName, sx, sy, distToLocal, 0.0f, true});
                        }
                    }
                }
                continue;
            }

            if (peer.stage != SpawnStage::Active || !peer.ped.IsValid()) {
                continue;
            }
            if (!scarlett::abi::DoesEntityExist(base, peer.ped)) {
                continue;
            }

            if (peer.seat >= 0 && peer.vehicle.IsValid() && scarlett::abi::DoesEntityExist(base, peer.vehicle)) {
                UpdateVehicleVisualFast(base, localPos, nowMs, peer, outNametags);
                continue;
            }

            if (PulledOutUnlocked(base, nowMs, peer) || peer.boards) continue;
            if (peer.seat < 0 && scarlett::abi::IsPedInAnyVehicle(base, peer.ped)) {
                scarlett::abi::ClearPedTasksImmediately(base, peer.ped);
                scarlett::abi::SetEntityCoordsNoOffset(
                    base, peer.ped, peer.targetX, peer.targetY, peer.targetZ + 0.15f);
            }

            UpdateFootVisualFast(base, localPos, nowMs, peer, outNametags);
        }
    }

    bool EnforceLocalPassengerSeat(
        uintptr_t base,
        scarlett::abi::NativeHandle localPed,
        scarlett::abi::NativeHandle localVeh,
        bool cameFromPassengerSeat,
        ULONGLONG nowMs,
        std::string& outDriverName) {
        if (!base || !localPed.IsValid() || !localVeh.IsValid()) return false;
        std::lock_guard<std::mutex> lock(mu_);
        for (const auto& kv : peers_) {
            const RemotePeer& p = kv.second;
            if (p.stage != SpawnStage::Active || p.seat != 0 || LeavesWheel(p, nowMs)) continue;
            // In a registered vehicle the server decides who drives. Only the game moving us over by itself is undone.
            if (p.vehicleIsShared && !(p.vehicleFromRegistry && cameFromPassengerSeat)) continue;
            if (!p.vehicle.IsValid() || p.vehicle != localVeh) continue;
            if (scarlett::abi::GetSeatPedIsUsing(base, localPed) != -1) return false;

            int32_t freeSeat = scarlett::abi::kNativeNoSeat;
            int32_t maxPass = scarlett::abi::GetVehicleMaxNumberOfPassengers(base, localVeh);
            for (int32_t s = 0; s < maxPass; ++s) {
                scarlett::abi::NativeHandle occ = scarlett::abi::GetPedInVehicleSeat(base, localVeh, s);
                if (!occ.IsValid() || scarlett::abi::IsVehicleSeatFree(base, localVeh, s)) {
                    freeSeat = s;
                    break;
                }
            }
            if (freeSeat < 0) return false;

            scarlett::abi::TaskWarpPedIntoVehicle(base, localPed, localVeh, freeSeat);
            if (p.ped.IsValid() && scarlett::abi::DoesEntityExist(base, p.ped)) {
                scarlett::abi::SetPedIntoVehicle(base, p.ped, localVeh, -1);
            }
            outDriverName = p.displayName;
            return true;
        }
        return false;
    }

    // Executes strictly on the RAGE 9 script thread (inside SEH RunGuarded), ~30 Hz.
    void Tick(
        uintptr_t base,
        scarlett::abi::NativeHandle localPed,
        scarlett::abi::Vec3 localPos,
        const std::string& localPlayerName,
        uint64_t fallbackPedModel64,
        ULONGLONG nowMs,
        int32_t pedTaskTypeId,
        bool pvpAllowed = true,
        scarlett::abi::NativeHandle localVehicle = {},
        uint32_t localVehNetId = 0,
        uint32_t localWeaponHash = 0,
        bool localShootingOrRecentFire = false,
        int32_t localNativeSeat = scarlett::abi::kNativeNoSeat,
        bool allowNewSpawns = true,
        const std::vector<scarlett::abi::NativeHandle>& excludedHandles = {}) {
        std::lock_guard<std::mutex> lock(mu_);

        if (prevLocalVehicle_.IsValid() && !localVehicle.IsValid()) {
            recentLocalExitVeh_ = prevLocalVehicle_;
            localExitGraceUntilMs_ = nowMs + 250ULL;
        }
        prevLocalVehicle_ = localVehicle;

        PumpOrphanVehiclesUnlocked(base, nowMs, localPed, localVehicle, excludedHandles);

        if (blipsWanted_.load() != blipsShown_) {
            blipsShown_ = !blipsShown_;
            for (auto& kv : peers_) {
                RemotePeer& peer = kv.second;
                if (blipsShown_ && peer.blipHandle == 0 && peer.ped.IsValid()) AddBlipUnlocked(base, peer, peer.ped);
                if (blipsShown_ || peer.blipHandle == 0) continue;
                scarlett::abi::RemoveBlip(base, peer.blipHandle);
                peer.blipHandle = 0;
                peer.blipIsCoord = false;
            }
        }

        for (auto it = peers_.begin(); it != peers_.end();) {
            RemotePeer& peer = it->second;
            if (peer.departed || scarlett::abi::ElapsedMs(nowMs, peer.lastPacketMs) > kPeerTimeoutMs) {
                const char* why = peer.departed ? "left" : "timeout";
                if (peer.blipHandle != 0) {
                    scarlett::abi::RemoveBlip(base, peer.blipHandle);
                }
                AbandonPedSpawnTaskUnlocked(peer, nowMs);
                DetachPedAndReleaseVehicleUnlocked(base, peer, localVehicle, nowMs, true);
                if (peer.ped.IsValid()) {
                    scarlett::abi::SafeDeletePed(base, peer.ped);
                }
                // The feed line comes from the server (EVENT:leave), so it is not repeated here.
                pendingLogs_.push_back(std::string("Despawned remote peer (") + why + "): " + peer.id);
                scarlett::trace::GlobalSyncTrace().Emit(
                    "peer", peer.departed ? "left_despawn" : "timeout_despawn", peer.id, peer.activeModel64, peer.vehNetId,
                    peer.targetX, peer.targetY, peer.targetZ,
                    "name=" + peer.displayName + " lastPacketAgeMs=" +
                        std::to_string(scarlett::abi::ElapsedMs(nowMs, peer.lastPacketMs)));
                it = peers_.erase(it);
                continue;
            }

            TickSinglePeer(
                base, localPed, localPos, localPlayerName, fallbackPedModel64, nowMs, pedTaskTypeId,
                peer, pvpAllowed, localVehicle, localVehNetId, localWeaponHash, localShootingOrRecentFire,
                localNativeSeat, allowNewSpawns, excludedHandles);
            if (scarlett::abi::ElapsedMs(nowMs, peer.lastStateLogMs) >= 5000ULL) {
                peer.lastStateLogMs = nowMs;
                char hbBuf[320];
                std::snprintf(
                    hbBuf,
                    sizeof(hbBuf),
                    "[peer-hb] %s stage=%d model=0x%llX seat=%d vehNetId=0x%08X vehModel=0x%llX "
                    "ageMs=%llu tgt=(%.1f,%.1f,%.1f) spd=%.2f footMode=%d aim=%d shoot=%d "
                    "armed=%d recovery=%d",
                    peer.displayName.c_str(),
                    static_cast<int>(peer.stage),
                    static_cast<unsigned long long>(peer.activeModel64),
                    peer.seat,
                    peer.vehNetId,
                    static_cast<unsigned long long>(peer.vehModel),
                    static_cast<unsigned long long>(
                        scarlett::abi::ElapsedMs(nowMs, peer.lastPacketMs)),
                    peer.targetX,
                    peer.targetY,
                    peer.targetZ,
                    std::sqrt(
                        peer.packetVelX * peer.packetVelX +
                        peer.packetVelY * peer.packetVelY),
                    static_cast<int>(peer.footTaskMode),
                    peer.isAiming ? 1 : 0,
                    peer.isShooting ? 1 : 0,
                    peer.weaponHash != 0 && peer.weaponHash != 0xA2719263U &&
                        peer.weaponHash != 0x5595784FU ? 1 : 0,
                    nowMs < peer.smoothRecoveryUntilMs ? 1 : 0);
                pendingLogs_.push_back(hbBuf);
                scarlett::trace::GlobalSyncTrace().Emit(
                    "peer_hb", "state", peer.id, peer.activeModel64, peer.vehNetId,
                    peer.targetX, peer.targetY, peer.targetZ, hbBuf);
            }
            ++it;
        }
    }

    void OnOutfitPacket(const std::string& peerId, const std::string& itemsCsv) {
        if (peerId.empty() || itemsCsv.empty()) return;
        std::vector<uint32_t> parsed;
        size_t start = 0;
        while (start <= itemsCsv.size() && parsed.size() < 24) {
            size_t comma = itemsCsv.find(',', start);
            std::string tok = (comma == std::string::npos) ? itemsCsv.substr(start) : itemsCsv.substr(start, comma - start);
            uint32_t h = static_cast<uint32_t>(std::strtoul(tok.c_str(), nullptr, 0));
            if (h != 0) parsed.push_back(h);
            if (comma == std::string::npos) break;
            start = comma + 1;
        }
        if (parsed.empty()) return;

        std::lock_guard<std::mutex> lock(mu_);
        UpdateCachedOutfitUnlocked(peerId, 0ULL, parsed);
    }

    void OnAppearanceNode(const std::string& peerId, uint64_t pedModel64, const std::vector<uint32_t>& items, const std::vector<uint64_t>& worn) {
        if (peerId.empty()) return;
        std::lock_guard<std::mutex> lock(mu_);
        Worn& known = worn_[peerId];
        const bool changed = known.model != pedModel64 || known.keys != worn;
        known = Worn{pedModel64, worn};
        UpdateCachedOutfitUnlocked(peerId, pedModel64, items);
        const auto it = peers_.find(peerId);
        if (changed && it != peers_.end()) SetWornUnlocked(it->second);
    }

    void OnVehicleLookPacket(uint32_t vehNetId, const std::vector<uint32_t>& items, uint32_t preset = 0) {
        if (vehNetId == 0) return;
        std::lock_guard<std::mutex> lock(mu_);
        auto itOld = cachedVehCustomByNetId_.find(vehNetId);
        auto itPresetOld = cachedVehPresetByNetId_.find(vehNetId);
        const bool sameItems = itOld != cachedVehCustomByNetId_.end() && itOld->second == items;
        const bool samePreset = itPresetOld != cachedVehPresetByNetId_.end() && itPresetOld->second == preset;
        if (sameItems && samePreset) {
            return;
        }
        cachedVehCustomByNetId_[vehNetId] = items;
        cachedVehPresetByNetId_[vehNetId] = preset;
        for (auto& kv : peers_) {
            if (kv.second.vehNetId == vehNetId) {
                kv.second.appliedVehLookHash = 0;
                kv.second.appliedVehPreset = 0;
            }
        }
    }

    std::string NameOf(const std::string& peerId) {
        std::lock_guard<std::mutex> lock(mu_);
        const auto it = peers_.find(peerId);
        return it != peers_.end() && !it->second.displayName.empty() ? it->second.displayName : peerId;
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
        for (const auto& kv : peers_) {
            if (kv.second.vehNetId != 0 && kv.second.vehicle == veh) {
                return kv.second.vehNetId;
            }
        }
        return 0;
    }

    /// This player takes that car: whoever drives it here stops holding on to the wheel until then.
    void YieldWheel(uintptr_t base, const scarlett::abi::NativeHandle& veh, ULONGLONG nowMs, ULONGLONG forMs) {
        std::lock_guard<std::mutex> lock(mu_);
        for (auto& kv : peers_) {
            RemotePeer& p = kv.second;
            if (!p.vehicle.IsValid() || p.vehicle != veh || p.seat != 0) continue;
            p.wheelYieldUntilMs = nowMs + forMs;
            HoldWheelUnlocked(base, nowMs, p, false);
            scarlett::abi::SetVehicleIndividualDoorsLocked(base, veh, 0, 1);
            p.appliedDriverDoorLock = 1;
        }
    }

    bool FindDriverOccupiedPeerVehicle(const scarlett::abi::NativeHandle& veh, ULONGLONG nowMs, std::string& outPeerName) {
        if (!veh.IsValid()) return false;
        std::lock_guard<std::mutex> lock(mu_);
        for (const auto& kv : peers_) {
            if (kv.second.vehicle.IsValid() &&
                kv.second.vehicle == veh &&
                kv.second.seat == 0 && !LeavesWheel(kv.second, nowMs) &&
                kv.second.ped.IsValid()) {
                outPeerName = kv.second.displayName;
                return true;
            }
        }
        return false;
    }

    bool FindNearbyPeerVehicleForPassenger(
        uintptr_t base,
        const scarlett::abi::Vec3& localPos,
        float maxDistMeters,
        scarlett::abi::NativeHandle& outVeh,
        std::string& outPeerName,
        uint32_t& outVehNetId) {
        outVeh = scarlett::abi::NativeHandle{};
        outPeerName.clear();
        outVehNetId = 0;
        std::lock_guard<std::mutex> lock(mu_);
        float bestDistSq = maxDistMeters * maxDistMeters;
        bool found = false;
        for (const auto& kv : peers_) {
            const RemotePeer& p = kv.second;
            if (!p.vehicle.IsValid() || p.seat < 0 || !scarlett::abi::DoesEntityExist(base, p.vehicle)) {
                continue;
            }
            scarlett::abi::Vec3 vp = scarlett::abi::GetEntityCoords(base, p.vehicle, true);
            float dx = vp.x - localPos.x;
            float dy = vp.y - localPos.y;
            float dz = vp.z - localPos.z;
            float dSq = dx * dx + dy * dy + dz * dz;
            if (dSq <= bestDistSq) {
                bestDistSq = dSq;
                outVeh = p.vehicle;
                outPeerName = p.displayName;
                outVehNetId = p.vehNetId;
                found = true;
            }
        }
        return found;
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
            ResetDamageProbe(base, peer.ped, peer, GetTickCount64(), true);
            scarlett::abi::ClearPedTasksImmediately(base, peer.ped);
            peer.hasSmoothFoot = false;
            peer.gaitTaskActive = false;
            peer.footTaskMode = FootTaskMode::Idle;
            peer.gaitTier = 0;
            peer.settleIssued = false;
            peer.idleSinceMs = 0;
            peer.footFarSinceMs = 0;
            peer.footFastSinceMs = 0;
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
        std::vector<scarlett::ui::ScoreboardRow>& outRows,
        bool localSpeaking = false) {
        outRows.clear();
        scarlett::ui::ScoreboardRow selfRow{};
        selfRow.name = localName.empty() ? scarlett::i18n::Tr("You", "T\xC3\xBA") : localName;
        selfRow.detail = scarlett::i18n::Tr("You (Local)", "T\xC3\xBA (Local)");
        selfRow.wantedLevel = localWanted;
        selfRow.isSelf = true;
        selfRow.speaking = localSpeaking;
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
            row.isBot = IsBotId(kv.first);
            row.dead = (p.stage == SpawnStage::DeadRespawnWait);
            row.speaking = (speakingIds_.count(kv.first) != 0);
            outRows.push_back(std::move(row));
        }
    }

    void DrainEvents(std::vector<PeerEvent>& out) {
        std::lock_guard<std::mutex> lock(mu_);
        if (pendingEvents_.empty()) return;
        out.insert(out.end(), pendingEvents_.begin(), pendingEvents_.end());
        pendingEvents_.clear();
    }

    void CleanupAll(
        uintptr_t base,
        scarlett::abi::NativeHandle localVehicle = {},
        scarlett::abi::NativeHandle localPed = {}) {
        std::lock_guard<std::mutex> lock(mu_);
        ULONGLONG nowMs = GetTickCount64();
        for (auto& kv : peers_) {
            if (kv.second.blipHandle != 0) {
                scarlett::abi::RemoveBlip(base, kv.second.blipHandle);
            }
            AbandonPedSpawnTaskUnlocked(kv.second, nowMs);
            DetachPedAndReleaseVehicleUnlocked(base, kv.second, localVehicle, nowMs, true);
            if (kv.second.ped.IsValid()) {
                scarlett::abi::SafeDeletePed(base, kv.second.ped);
            }
        }
        PumpOrphanVehiclesUnlocked(base, nowMs + 25000ULL, localPed, localVehicle);
        orphanPedTasks_.clear();
        orphanVehTasks_.clear();
        pendingDeleteVehicles_.clear();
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
        if (IsBotId(peerId)) return "ScarlettBot";
        return (peerId.size() > 14) ? peerId.substr(0, 14) : peerId;
    }

    static float WrapRadians(float value) {
        if (!std::isfinite(value)) return 0.0f;
        constexpr float kPi = 3.14159265359f;
        constexpr float kTwoPi = 6.28318530718f;
        float r = std::fmod(value + kPi, kTwoPi);
        if (r < 0.0f) r += kTwoPi;
        return r - kPi;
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

    static void ApplyExtraFields(RemotePeer& peer, const PeerSyncSample& s, std::vector<std::string>& outLogs) {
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
        peer.isAiming = s.isAiming;
        peer.isSprinting = s.isSprinting;
        if (s.hasAimTarget && IsFinite3(s.aimX, s.aimY, s.aimZ)) {
            peer.aimX = s.aimX;
            peer.aimY = s.aimY;
            peer.aimZ = s.aimZ;
            peer.hasAimTarget = true;
        } else if (!s.isAiming && !s.isShooting) {
            peer.hasAimTarget = false;
        }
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
        if ((peer.vehicle.IsValid() || peer.vehSpawnTask != 0) &&
            (s.vehModel != peer.vehModel || s.vehNetId != peer.vehNetId)) {
            if (!peer.vehicleNeedsRespawn) {
                char rspBuf[224];
                std::snprintf(
                    rspBuf,
                    sizeof(rspBuf),
                    "[peer-veh] Respawn triggered for %s (oldModel=0x%llX oldNet=0x%08X -> newModel=0x%llX newNet=0x%08X)",
                    peer.displayName.c_str(),
                    static_cast<unsigned long long>(peer.vehModel),
                    peer.vehNetId,
                    static_cast<unsigned long long>(s.vehModel),
                    s.vehNetId);
                outLogs.push_back(rspBuf);
                scarlett::trace::GlobalSyncTrace().Emit(
                    "peer_veh", "respawn_req", peer.id, s.vehModel, s.vehNetId,
                    s.x, s.y, s.z, rspBuf);
            }
            peer.vehicleNeedsRespawn = true;
        }
        // A model that this game does not have: it goes on foot, and the seat does not change back and forth every frame.
        const int32_t seat = peer.vehModelRejectedFor != 0 && peer.vehModelRejectedFor == s.vehModel ? scarlett::abi::kNoSeat : s.seat;
        if (seat != peer.seat) {
            char seatBuf[192];
            std::snprintf(
                seatBuf,
                sizeof(seatBuf),
                "[peer-seat] %s seat=%d->%d netId=0x%08X model=0x%llX",
                peer.displayName.c_str(),
                peer.seat,
                seat,
                s.vehNetId,
                static_cast<unsigned long long>(s.vehModel));
            outLogs.push_back(seatBuf);
            scarlett::trace::GlobalSyncTrace().Emit(
                "peer_seat", "change", peer.id, s.vehModel, s.vehNetId,
                s.x, s.y, s.z, seatBuf);
            peer.appliedSeat = scarlett::abi::kNoSeat;
        }
        peer.seat = seat;
        peer.vehNetId = s.vehNetId;
        peer.vehModel = s.vehModel;
        if (s.hasVehDynamics) {
            float st = std::isfinite(s.vehSteer) ? s.vehSteer : 0.0f;
            float fs = std::isfinite(s.vehFwdSpeed) ? s.vehFwdSpeed : 0.0f;
            peer.vehSteer = (std::max)(-1.0f, (std::min)(1.0f, st));
            peer.vehFwdSpeed = (std::max)(-120.0f, (std::min)(120.0f, fs));
            peer.vehFlags = s.vehFlags;
            peer.hasVehDynamics = true;
        } else if (s.seat != 0) {
            // Only the driver owns vehicle dynamics. Passengers and on-foot peers must
            // not overwrite the shared vehicle with stale steering/engine flags.
            peer.vehSteer = 0.0f;
            peer.vehFwdSpeed = 0.0f;
            peer.vehFlags = 0;
            peer.hasVehDynamics = false;
        }
    }

    void ApplyPeerWeapon(uintptr_t base, int32_t pedTaskTypeId, ULONGLONG nowMs, RemotePeer& peer) {
        const bool hurried = peer.isAiming || peer.isShooting || peer.seat >= 0 || !fullSync_.load(std::memory_order_relaxed);
        peer.hand.Step(base, nowMs, peer.ped, peer.weaponHash, hurried, pedTaskTypeId, handHabits_, peer.displayName, pendingLogs_);
    }

    static bool IsProtagonistModel64(uint64_t m) {
        static const uint64_t kPlayerZero = scarlett::abi::MurmurHash3_x64_128_Lo("player_zero");
        static const uint64_t kPlayerOne = scarlett::abi::MurmurHash3_x64_128_Lo("player_one");
        return m != 0 && (m == kProtagonistJasonModel || m == kProtagonistLuciaModel || m == kPlayerZero || m == kPlayerOne);
    }

    /// What its player was last seen wearing, to be put on from the beginning.
    void SetWornUnlocked(RemotePeer& peer) {
        const auto it = worn_.find(peer.id);
        peer.wornKeys = it != worn_.end() ? it->second.keys : std::vector<uint64_t>{};
        peer.wornModel = it != worn_.end() ? it->second.model : 0;
        peer.wornTries = 0;
        peer.wornDone = false;
        peer.wornStripped = false;
        peer.nextOutfitApplyMs = 0;
    }

    /// The bots get any body, except the one that repeats a player: that one says what it wears, and has the body of its player.
    bool AnyBody(const RemotePeer& peer) const {
        const auto it = worn_.find(peer.id);
        return IsBotId(peer.id) && (it == worn_.end() || it->second.keys.empty());
    }

    /// Dresses the copy like its player, looks at what it ended up wearing and tries again if something is missing.
    /// @return whether this is how it is dressed. If not, the list of pieces of the older versions is used.
    static bool WearLikePlayer(uintptr_t base, ULONGLONG nowMs, RemotePeer& peer, std::vector<std::string>& logs) {
        constexpr int kTries = 4;
        if (peer.wornKeys.empty() || !peer.ped.IsValid() || (peer.wornModel != 0 && peer.wornModel != peer.activeModel64)) return false;
        if (peer.wornDone) return false;
        if (peer.spawnedAtMs == 0 || scarlett::abi::ElapsedMs(nowMs, peer.spawnedAtMs) < 900ULL || nowMs < peer.nextOutfitApplyMs) return true;
        const bool lead = IsProtagonistModel64(peer.activeModel64);
        std::vector<uint64_t> has, lacks;
        const bool read = scarlett::abi::CapturePedOutfitItems(base, peer.ped, has) && !has.empty();
        for (uint64_t k : peer.wornKeys) if (std::find(has.begin(), has.end(), k) == has.end()) lacks.push_back(k);
        size_t extra = 0;
        for (uint64_t k : has) if (std::find(peer.wornKeys.begin(), peer.wornKeys.end(), k) == peer.wornKeys.end()) ++extra;
        // Nothing is missing, but it has something that its player took off, or that this body has from the beginning.
        const bool strip = read && lacks.empty() && extra != 0 && !peer.wornStripped;
        const bool right = read && lacks.empty() && !strip;
        char text[256];
        if (right || peer.wornTries >= kTries) {
            peer.wornDone = true;
            peer.pendingOutfitQueue.clear();
            std::string which;
            for (size_t i = 0; i < lacks.size() && i < 6; ++i) { char one[16]; std::snprintf(one, sizeof(one), " 0x%08X", static_cast<uint32_t>(lacks[i])); which += one; }
            std::snprintf(text, sizeof(text), "[peer-outfit] %s wears %zu of %zu pieces, %zu of its own, after %d tries%s%s", peer.displayName.c_str(),
                peer.wornKeys.size() - lacks.size(), peer.wornKeys.size(), extra, peer.wornTries, which.empty() ? "" : "; missing", which.c_str());
            logs.push_back(text);
            // One by one, which is how the clothes of these two were always put on.
            if (!right && lead) for (uint64_t k : lacks) { peer.appliedOutfitSet.erase(static_cast<uint32_t>(k)); peer.pendingOutfitQueue.push_back(k); }
            return false;
        }
        int step = 0;
        uint32_t filled = 0;
        // The way of the leads adds to what they wear. The other one puts on the whole list and nothing else.
        const bool ok = lead && !strip ? scarlett::abi::DressPedLiveKeys(base, peer.ped, peer.wornKeys, step, filled) : scarlett::abi::ApplyPedOutfitItems(base, peer.ped, peer.wornKeys);
        ++peer.wornTries;
        if (strip) peer.wornStripped = true;
        // Pieces that this game had not loaded yet take a while, and asking again too soon begins from nothing.
        peer.nextOutfitApplyMs = nowMs + 1000ULL + 1000ULL * static_cast<ULONGLONG>(peer.wornTries);
        std::snprintf(text, sizeof(text), "[peer-outfit] %s model=0x%llX pieces=%zu missing=%zu extra=%zu try=%d ok=%d step=%d filled=%u", peer.displayName.c_str(),
            static_cast<unsigned long long>(peer.activeModel64), peer.wornKeys.size(), lacks.size(), extra, peer.wornTries, ok ? 1 : 0, step, filled);
        scarlett::trace::GlobalSyncTrace().Emit("peer_outfit", "wear", peer.id, peer.activeModel64, 0U, peer.targetX, peer.targetY, peer.targetZ, text);
        if (!ok) logs.push_back(text);
        return true;
    }

    static void ApplyPeerOutfit(
        uintptr_t base,
        ULONGLONG nowMs,
        RemotePeer& peer,
        std::vector<std::string>& logs) {
        if (!peer.ped.IsValid() || peer.pendingOutfitQueue.empty()) {
            return;
        }
        if (peer.spawnedAtMs == 0 || scarlett::abi::ElapsedMs(nowMs, peer.spawnedAtMs) < 900ULL) {
            return;
        }
        if (nowMs < peer.nextOutfitApplyMs) {
            return;
        }
        if (!IsProtagonistModel64(peer.activeModel64)) {
            if (!peer.loggedOutfitIgnored) {
                peer.loggedOutfitIgnored = true;
                char ignoreBuf[192];
                std::snprintf(
                    ignoreBuf,
                    sizeof(ignoreBuf),
                    "[peer-outfit] %s model=0x%llX is not a protagonist; live outfit items are not applied",
                    peer.displayName.c_str(),
                    static_cast<unsigned long long>(peer.activeModel64));
                logs.push_back(ignoreBuf);
                scarlett::trace::GlobalSyncTrace().Emit(
                    "peer_outfit", "ignored_model", peer.id, peer.activeModel64, 0U,
                    peer.targetX, peer.targetY, peer.targetZ, ignoreBuf);
            }
            peer.pendingOutfitQueue.clear();
            return;
        }
        const uint32_t piece[1][2] = {{static_cast<uint32_t>(peer.pendingOutfitQueue.front()), static_cast<uint32_t>(peer.pendingOutfitQueue.front() >> 32)}};
        const uint32_t itemHash = piece[0][0];
        peer.pendingOutfitQueue.pop_front();
        if (itemHash == 0 || peer.appliedOutfitSet.count(itemHash)) {
            return;
        }
        int step = 0;
        uint32_t fillRc = 0;
        bool ok = scarlett::abi::DressPedLivePieces(base, peer.ped, piece, 1, step, fillRc);
        peer.nextOutfitApplyMs = nowMs + 220ULL;
        peer.appliedOutfitSet.insert(itemHash);
        {
            char outfitBuf[192];
            std::snprintf(
                outfitBuf,
                sizeof(outfitBuf),
                "[peer-outfit] %s item=0x%08X ok=%d step=%d fillRc=0x%X",
                peer.displayName.c_str(),
                itemHash,
                ok ? 1 : 0,
                step,
                fillRc);
            scarlett::trace::GlobalSyncTrace().Emit(
                "peer_outfit", "apply", peer.id, peer.activeModel64, 0U,
                peer.targetX, peer.targetY, peer.targetZ, outfitBuf);
        }
        if (!peer.loggedOutfitApply || !ok) {
            peer.loggedOutfitApply = true;
            char buf[192];
            std::snprintf(buf, sizeof(buf),
                "[peer-outfit] applied item=0x%08X to %s model=0x%llX ok=%d step=%d fillRc=0x%X",
                itemHash, peer.displayName.c_str(),
                static_cast<unsigned long long>(peer.activeModel64), ok ? 1 : 0, step, fillRc);
            logs.push_back(buf);
        }
    }

    static void ProcessPendingShots(uintptr_t base, ULONGLONG nowMs, RemotePeer& peer, const scarlett::abi::Vec3& localPos, bool fullSync) {
        if (peer.pendingShots.empty() || !peer.ped.IsValid()) {
            peer.pendingShots.clear();
            return;
        }
        scarlett::abi::Vec3 pedPos = scarlett::abi::GetEntityCoords(base, peer.ped, true);
        float dx = pedPos.x - localPos.x;
        float dy = pedPos.y - localPos.y;
        float dz = pedPos.z - localPos.z;
        if ((dx * dx + dy * dy + dz * dz) > (150.0f * 150.0f)) {
            peer.pendingShots.clear();
            return;
        }
        for (const PendingRemoteShot& shot : peer.pendingShots) {
            if (scarlett::abi::ElapsedMs(nowMs, shot.rxMs) > 600ULL) continue;
            uint32_t wpn = (shot.weaponHash != 0) ? shot.weaponHash : peer.weaponHash;
            if (wpn == 0 || wpn == 0xA2719263U) continue;
            // What flies and explodes is told by its player, with its own message.
            if (fullSync && !scarlett::game::IsWeaponAGun(base, wpn)) continue;
            scarlett::abi::Vec3 start{shot.sx, shot.sy, shot.sz, 0.0f};
            float sdx = start.x - pedPos.x;
            float sdy = start.y - pedPos.y;
            float sdz = start.z - pedPos.z;
            if ((sdx * sdx + sdy * sdy + sdz * sdz) > 6.25f) {
                start = scarlett::abi::Vec3{pedPos.x, pedPos.y, pedPos.z + 0.55f, 0.0f};
            }
            scarlett::abi::Vec3 end{shot.ex, shot.ey, shot.ez, 0.0f};
            scarlett::abi::ShootSingleBulletBetweenCoordsIgnore(
                base, start, end, 0, wpn, peer.ped, peer.ped);
            peer.shotSeenMs = nowMs;  // its copy fires too, even if no pose said so
        }
        peer.pendingShots.clear();
    }

    scarlett::abi::NativeHandle FindSharedVehicleUnlocked(
        uintptr_t base,
        uint32_t vehNetId,
        uint64_t expectedModel64,
        const std::string& excludeId,
        scarlett::abi::NativeHandle localVehicle,
        uint32_t localVehNetId) const {
        if (vehNetId == 0) return scarlett::abi::NativeHandle{};
        auto matchesModel = [&](const scarlett::abi::NativeHandle& cand) -> bool {
            if (!cand.IsValid() || !scarlett::abi::DoesEntityExist(base, cand)) return false;
            if (expectedModel64 == 0) return true;
            return scarlett::abi::GetEntityModel(base, cand) == expectedModel64;
        };
        if (localVehicle.IsValid() && localVehNetId == vehNetId && matchesModel(localVehicle)) {
            return localVehicle;
        }
        for (const auto& kv : peers_) {
            if (kv.first != excludeId &&
                kv.second.vehNetId == vehNetId &&
                kv.second.vehicle.IsValid() &&
                !kv.second.vehicleIsShared &&
                matchesModel(kv.second.vehicle)) {
                return kv.second.vehicle;
            }
        }
        return scarlett::abi::NativeHandle{};
    }

    static scarlett::abi::Vec3 ResolveNametagAnchor(
        uintptr_t base,
        const RemotePeer& peer,
        const scarlett::abi::Vec3& feet,
        bool* outUsedBone = nullptr,
        float* outBoneDz = nullptr) {
        scarlett::abi::Vec3 bone = scarlett::abi::GetPedBoneCoords(
            base, peer.ped, scarlett::abi::kBoneHead, 0.0f, 0.0f, 0.0f);
        float dz = bone.z - feet.z;
        // Build 1.0.2.1 GetBoneMatrix falls back to pelvis/origin (dz ~= 0) if bone tag fails;
        // require dz >= 0.45m above ped origin before trusting head bone coordinates.
        bool boneOk = IsFinite3(bone.x, bone.y, bone.z) &&
            std::fabs(bone.x - feet.x) < 1.5f &&
            std::fabs(bone.y - feet.y) < 1.5f &&
            dz >= 0.45f &&
            dz <= 1.15f;
        if (outUsedBone) *outUsedBone = boneOk;
        if (outBoneDz) *outBoneDz = std::isfinite(dz) ? dz : 0.0f;
        if (boneOk) {
            return scarlett::abi::Vec3{bone.x, bone.y, bone.z + 0.36f, 0.0f};
        }
        return scarlett::abi::Vec3{feet.x, feet.y, feet.z + 1.18f, 0.0f};
    }

    void RecordW2sDiagnostics(
        RemotePeer& peer,
        bool w2sOk,
        float sx,
        float sy,
        float distToLocal,
        ULONGLONG nowMs,
        int headBone = -1,
        float boneDz = 0.0f) {
        if (w2sOk && !peer.loggedW2sOk) {
            peer.loggedW2sOk = true;
            char okBuf[224];
            std::snprintf(
                okBuf, sizeof(okBuf),
                "W2S OK for %s: sx=%.3f sy=%.3f dist=%.1fm headBone=%d dz=%.2f",
                peer.displayName.c_str(), sx, sy, distToLocal, headBone, boneDz);
            pendingLogs_.push_back(okBuf);
        }
        if (peer.w2sDiagCount < 2 && scarlett::abi::ElapsedMs(nowMs, peer.lastW2sDiagMs) >= 3000ULL) {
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
    }

    void UpdateVehicleVisualFast(
        uintptr_t base,
        const scarlett::abi::Vec3& localPos,
        ULONGLONG nowMs,
        RemotePeer& peer,
        std::vector<scarlett::ui::NametagItem>& outNametags) {
        if (peer.vehicleIsShared ||
            (recentLocalExitVeh_.IsValid() && peer.vehicle == recentLocalExitVeh_ && nowMs < localExitGraceUntilMs_)) {
            scarlett::abi::Vec3 vehPos = scarlett::abi::GetEntityCoords(base, peer.vehicle, true);
            peer.renderX = vehPos.x;
            peer.renderY = vehPos.y;
            peer.renderZ = vehPos.z;
            peer.hasRender = true;
        } else {
            float dt = (peer.lastRenderMs != 0)
                ? static_cast<float>(scarlett::abi::ElapsedMs(nowMs, peer.lastRenderMs)) / 1000.0f
                : 0.016f;
            dt = (std::max)(0.001f, (std::min)(0.10f, dt));
            peer.lastRenderMs = nowMs;

            // 1. Engine, handbrake, headlights/highbeams, siren and brake lights.
            bool wantEngine = peer.hasVehDynamics ? ((peer.vehFlags & kVehFlagEngineOn) != 0) : true;
            bool wantBrake = peer.hasVehDynamics && ((peer.vehFlags & kVehFlagBrake) != 0);
            bool wantHandbrake = peer.hasVehDynamics && ((peer.vehFlags & kVehFlagHandbrake) != 0);
            int32_t wantLightMode = (peer.hasVehDynamics && (peer.vehFlags & kVehFlagHeadlights) != 0) ? live::kLightsOn : live::kLightsOff;
            bool wantHighbeams = peer.hasVehDynamics && ((peer.vehFlags & kVehFlagHighbeams) != 0);
            bool wantSiren = peer.hasVehDynamics && ((peer.vehFlags & kVehFlagSiren) != 0);

            bool statePeriodic = scarlett::abi::ElapsedMs(nowMs, peer.lastVehStateApplyMs) >= 2000ULL;
            if (statePeriodic || peer.appliedEngineOn != wantEngine) {
                scarlett::abi::SetVehicleEngineOn(base, peer.vehicle, wantEngine, true, false);
                peer.appliedEngineOn = wantEngine;
            }
            if (statePeriodic || peer.appliedLightMode != wantLightMode || peer.appliedHighbeams != wantHighbeams) {
                live::ShowLights(base, peer.vehicle, wantLightMode == live::kLightsOn, wantHighbeams, true);
                peer.appliedLightMode = wantLightMode;
                peer.appliedHighbeams = wantHighbeams;
            }
            if (statePeriodic || peer.appliedSiren != wantSiren) {
                scarlett::abi::SetVehicleSiren(base, peer.vehicle, wantSiren);
                peer.appliedSiren = wantSiren;
            }
            if (wantSiren && (statePeriodic || !peer.appliedSirenParts)) {
                scarlett::abi::ApplyVehicleSirenParts(base, peer.vehicle);
                peer.appliedSirenParts = true;
            } else if (!wantSiren) {
                peer.appliedSirenParts = false;
            }
            if (statePeriodic) {
                peer.lastVehStateApplyMs = nowMs;
            }
            if (peer.appliedHandbrake != wantHandbrake || scarlett::abi::ElapsedMs(nowMs, peer.lastVehStateApplyMs) >= 500ULL) {
                scarlett::abi::SetVehicleHandbrake(base, peer.vehicle, wantHandbrake);
                peer.appliedHandbrake = wantHandbrake;
            }
            if (wantBrake) {
                scarlett::abi::SetVehicleBrakeLights(base, peer.vehicle, true);
                peer.appliedBrakeLights = true;
            } else if (peer.appliedBrakeLights) {
                scarlett::abi::SetVehicleBrakeLights(base, peer.vehicle, false);
                peer.appliedBrakeLights = false;
            }

            // 2. Smooth front wheel steering every fast tick (visible while rolling or stopped).
            float targetSteer = peer.hasVehDynamics ? peer.vehSteer : 0.0f;
            float steerAlpha = 1.0f - std::exp(-dt * 18.0f);
            peer.renderSteer += (targetSteer - peer.renderSteer) * steerAlpha;
            scarlett::abi::SetVehicleSteerBias(base, peer.vehicle, peer.renderSteer);

            // 2b. Phase 4 + Layer 1 vehicle damage / tyres / doors / windows / deformation sync.
            scarlett::backend::IGameBackend* curBackend = backend_.load(std::memory_order_acquire);
            detail::ApplyRemoteVehicleDamageUnlocked(base, peer, curBackend, &pendingLogs_);
            detail::AuditRemoteVehicleHealthUnlocked(base, peer, nowMs, curBackend, &pendingLogs_);

            // 3. Physics-assisted position + wheel spin + angular velocity servo.
            const ULONGLONG packetAge = (peer.lastPacketMs != 0)
                ? scarlett::abi::ElapsedMs(nowMs, peer.lastPacketMs)
                : 0ULL;
            float maxExtrap = adaptiveExtrapMaxSec_.load(std::memory_order_relaxed);
            float age = (nowMs >= peer.lastPacketMs)
                ? (std::max)(0.0f, (std::min)(maxExtrap, static_cast<float>(nowMs - peer.lastPacketMs) / 1000.0f))
                : 0.0f;
            // Aim slightly ahead of the newest pose, but never beyond the adaptive cap.
            float leadAge = (std::min)(maxExtrap, age + 0.08f);
            float targetX = peer.targetX + peer.packetVelX * leadAge;
            float targetY = peer.targetY + peer.packetVelY * leadAge;
            float targetZ = peer.targetZ + peer.packetVelZ * leadAge;

            scarlett::abi::Vec3 actualPos = scarlett::abi::GetEntityCoords(base, peer.vehicle, true);
            scarlett::abi::Vec3 actualRot = scarlett::abi::GetEntityRotation(base, peer.vehicle, 2);
            float actualHdg = scarlett::abi::GetEntityHeading(base, peer.vehicle);

            if (!peer.hasRender) {
                peer.renderX = targetX;
                peer.renderY = targetY;
                peer.renderZ = targetZ;
                peer.renderHdg = peer.targetHeadingRad;
                peer.renderPitch = peer.rotPitch;
                peer.renderRoll = peer.rotRoll;
                peer.renderYaw = peer.rotYaw;
            } else {
                float rotAlpha = 1.0f - std::exp(-dt * 18.0f);
                peer.renderHdg = WrapRadians(peer.renderHdg + WrapRadians(peer.targetHeadingRad - peer.renderHdg) * rotAlpha);
                peer.renderPitch = WrapRadians(peer.renderPitch + WrapRadians(peer.rotPitch - peer.renderPitch) * rotAlpha);
                peer.renderRoll = WrapRadians(peer.renderRoll + WrapRadians(peer.rotRoll - peer.renderRoll) * rotAlpha);
                peer.renderYaw = WrapRadians(peer.renderYaw + WrapRadians(peer.rotYaw - peer.renderYaw) * rotAlpha);
            }

            float errX = targetX - actualPos.x;
            float errY = targetY - actualPos.y;
            float errZ = targetZ - actualPos.z;
            float posErr = std::sqrt(errX * errX + errY * errY + errZ * errZ);
            float speed3d = std::sqrt(
                peer.packetVelX * peer.packetVelX +
                peer.packetVelY * peer.packetVelY +
                peer.packetVelZ * peer.packetVelZ);
            float fwdX = -std::sin(actualHdg);
            float fwdY = std::cos(actualHdg);
            float fwdSpeed = peer.hasVehDynamics
                ? peer.vehFwdSpeed
                : (peer.packetVelX * fwdX + peer.packetVelY * fwdY);

            float dp = peer.hasRot3 ? WrapRadians(peer.renderPitch - actualRot.x) : 0.0f;
            float dr = peer.hasRot3 ? WrapRadians(peer.renderRoll - actualRot.y) : 0.0f;
            float dy = peer.hasRot3 ? WrapRadians(peer.renderYaw - actualRot.z) : WrapRadians(peer.renderHdg - actualHdg);
            float maxRotErr = (std::max)(std::fabs(dp), (std::max)(std::fabs(dr), std::fabs(dy)));

            const bool stalePacket = packetAge >= 220ULL;
            const bool inSmoothRecovery = peer.hasRender &&
                ((nowMs < peer.smoothRecoveryUntilMs) || stalePacket);
            const bool hadRender = peer.hasRender;
            const bool forceSnap = peer.vehicleNeedsSnap;
            const float snapDist = 6.0f;
            if (!peer.hasRender || forceSnap ||
                (!inSmoothRecovery && (posErr >= snapDist || std::fabs(errZ) >= 3.0f))) {
                // Hard snap only on initial spawn, teleport, or major collision divergence.
                float lift = (speed3d > 2.0f) ? 0.05f : 0.30f;
                scarlett::abi::SetEntityCoordsNoOffset(base, peer.vehicle, targetX, targetY, targetZ + lift);
                if (peer.hasRot3) {
                    scarlett::abi::SetEntityRotation(base, peer.vehicle, peer.rotPitch, peer.rotRoll, peer.rotYaw, 2);
                } else {
                    scarlett::abi::SetEntityHeading(base, peer.vehicle, peer.targetHeadingRad);
                }
                if (std::fabs(fwdSpeed) > 0.25f) {
                    scarlett::abi::SetVehicleForwardSpeed(base, peer.vehicle, fwdSpeed, false);
                }
                scarlett::abi::SetEntityVelocity(base, peer.vehicle, peer.packetVelX, peer.packetVelY, peer.packetVelZ);
                peer.renderX = targetX;
                peer.renderY = targetY;
                peer.renderZ = targetZ;
                peer.hasRender = true;
                peer.vehicleNeedsSnap = false;
                {
                    char snapBuf[320];
                    const char* why = !hadRender ? "initial" : (forceSnap ? "teleport" : "desync");
                    std::snprintf(
                        snapBuf,
                        sizeof(snapBuf),
                        "[peer-veh] snap %s reason=%s posErr=%.2f errZ=%.2f ageMs=%llu recovery=%d actual=(%.1f,%.1f,%.1f) tvel=(%.1f,%.1f,%.1f)",
                        peer.displayName.c_str(),
                        why,
                        posErr,
                        errZ,
                        static_cast<unsigned long long>(packetAge),
                        inSmoothRecovery ? 1 : 0,
                        actualPos.x, actualPos.y, actualPos.z,
                        peer.packetVelX, peer.packetVelY, peer.packetVelZ);
                    pendingLogs_.push_back(snapBuf);
                    scarlett::trace::GlobalSyncTrace().Emit(
                        "peer_veh", "snap", peer.id, peer.vehModel, peer.vehNetId,
                        targetX, targetY, targetZ, snapBuf);
                }
            } else if (speed3d > 0.30f || std::fabs(fwdSpeed) > 0.30f || posErr > 0.35f || inSmoothRecovery) {
                // Physics-assisted driving: target velocity plus a bounded pull, so the
                // copy's own suspension and wheels keep simulating between snapshots.
                const float pull = 3.0f;
                float corrX = (std::max)(-12.0f, (std::min)(12.0f, errX * pull));
                float corrY = (std::max)(-12.0f, (std::min)(12.0f, errY * pull));
                float corrZ = (std::max)(-6.0f, (std::min)(6.0f, errZ * pull));
                float cmdVx = peer.packetVelX + corrX;
                float cmdVy = peer.packetVelY + corrY;
                float cmdVz = peer.packetVelZ + corrZ;
                if (std::fabs(fwdSpeed) > 0.25f) {
                    scarlett::abi::SetVehicleForwardSpeed(base, peer.vehicle, fwdSpeed, false);
                }
                scarlett::abi::SetEntityVelocity(base, peer.vehicle, cmdVx, cmdVy, cmdVz);

                if (maxRotErr < 0.65f) {
                    float cosH = std::cos(actualHdg);
                    float sinH = std::sin(actualHdg);
                    float wx = (std::max)(-6.0f, (std::min)(6.0f, (dp * cosH - dr * sinH) * 8.0f));
                    float wy = (std::max)(-6.0f, (std::min)(6.0f, (dp * sinH + dr * cosH) * 8.0f));
                    float wz = (std::max)(-6.0f, (std::min)(6.0f, dy * 8.0f));
                    scarlett::abi::SetEntityAngularVelocity(base, peer.vehicle, wx, wy, wz);
                } else if (peer.hasRot3) {
                    scarlett::abi::SetEntityRotation(base, peer.vehicle, peer.renderPitch, peer.renderRoll, peer.renderYaw, 2);
                } else {
                    scarlett::abi::SetEntityHeading(base, peer.vehicle, peer.renderHdg);
                }
                peer.renderX = actualPos.x;
                peer.renderY = actualPos.y;
                peer.renderZ = actualPos.z;
            } else {
                // Parked/settled: avoid coords reset so tires stay planted while wheels steer visually.
                if (std::fabs(dy) > 0.05f) {
                    float wz = (std::max)(-2.0f, (std::min)(2.0f, dy * 4.0f));
                    scarlett::abi::SetEntityAngularVelocity(base, peer.vehicle, 0.0f, 0.0f, wz);
                }
                peer.renderX = actualPos.x;
                peer.renderY = actualPos.y;
                peer.renderZ = actualPos.z;
            }
        }

        if (peer.blipHandle != 0 && peer.blipIsCoord) {
            scarlett::abi::SetBlipCoords(base, peer.blipHandle, peer.renderX, peer.renderY, peer.renderZ);
        }

        float ldx = peer.renderX - localPos.x;
        float ldy = peer.renderY - localPos.y;
        float ldz = peer.renderZ - localPos.z;
        float distToLocal = std::sqrt(ldx * ldx + ldy * ldy + ldz * ldz);
        if (sight_.InRange(distToLocal, true)) {
            float sx = 0.0f;
            float sy = 0.0f;
            float anchorZ = peer.renderZ + (peer.seat == 0 ? 1.6f : 1.5f);
            bool w2sOk = scarlett::abi::GetScreenCoordFromWorldCoord(
                base, peer.renderX, peer.renderY, anchorZ, sx, sy);
            RecordW2sDiagnostics(peer, w2sOk, sx, sy, distToLocal, nowMs);
            if (w2sOk && sight_.Shows(peer.id, nowMs)) {
                float maxHp = static_cast<float>((std::max)(1, peer.cachedMaxHealth));
                float hpPct = (std::max)(0.0f, (std::min)(1.0f, static_cast<float>(peer.syncedHealth) / maxHp));
                outNametags.push_back(scarlett::ui::NametagItem{
                    peer.displayName, sx, sy, distToLocal, hpPct, false, peer.isShooting, peer.armour,
                    speakingIds_.count(peer.id) != 0});
            }
        }
    }

    void UpdateFootVisualFast(
        uintptr_t base,
        const scarlett::abi::Vec3& localPos,
        ULONGLONG nowMs,
        RemotePeer& peer,
        std::vector<scarlett::ui::NametagItem>& outNametags) {
        scarlett::abi::Vec3 cur = scarlett::abi::GetEntityCoords(base, peer.ped, true);
        if (peer.blipHandle != 0 && peer.blipIsCoord) {
            scarlett::abi::SetBlipCoords(base, peer.blipHandle, cur.x, cur.y, cur.z);
        }

        float dt = (peer.lastFootNudgeMs > 0 && nowMs >= peer.lastFootNudgeMs)
            ? (static_cast<float>(nowMs - peer.lastFootNudgeMs) / 1000.0f)
            : 0.016f;
        dt = (std::max)(0.001f, (std::min)(0.10f, dt));
        peer.lastFootNudgeMs = nowMs;

        const ULONGLONG packetAge = (peer.lastPacketMs != 0)
            ? scarlett::abi::ElapsedMs(nowMs, peer.lastPacketMs)
            : 0ULL;
        if (packetAge >= 500ULL) {
            peer.packetVelX = 0.0f;
            peer.packetVelY = 0.0f;
            peer.packetVelZ = 0.0f;
        }

        float maxExtrap = adaptiveExtrapMaxSec_.load(std::memory_order_relaxed);
        float age = (nowMs >= peer.lastPacketMs)
            ? (std::max)(0.0f, (std::min)(maxExtrap, static_cast<float>(nowMs - peer.lastPacketMs) / 1000.0f))
            : 0.0f;
        const float footZOffset = (peer.seat >= 0) ? 0.65f : 0.0f;
        float predX = peer.targetX + peer.packetVelX * age;
        float predY = peer.targetY + peer.packetVelY * age;
        float predZ = peer.targetZ + peer.packetVelZ * (age * 0.5f) + footZOffset;
        float speed2d = std::sqrt(peer.packetVelX * peer.packetVelX + peer.packetVelY * peer.packetVelY);

        const bool hadSmoothFoot = peer.hasSmoothFoot;
        float gap = peer.hasSmoothFoot
            ? std::sqrt(
                (predX - peer.smoothFootX) * (predX - peer.smoothFootX) +
                (predY - peer.smoothFootY) * (predY - peer.smoothFootY) +
                (predZ - peer.smoothFootZ) * (predZ - peer.smoothFootZ))
            : 999.0f;
        if (!peer.hasSmoothFoot || gap > 8.0f || std::fabs(predZ - peer.smoothFootZ) > 3.5f) {
            peer.smoothFootX = predX;
            peer.smoothFootY = predY;
            peer.smoothFootZ = predZ;
            peer.smoothFootHdg = peer.targetHeadingRad;
            peer.hasSmoothFoot = true;
        } else {
            float alpha = 1.0f - std::exp(-dt * 16.0f);
            peer.smoothFootX += (predX - peer.smoothFootX) * alpha;
            peer.smoothFootY += (predY - peer.smoothFootY) * alpha;
            peer.smoothFootZ += (predZ - peer.smoothFootZ) * alpha;
            peer.smoothFootHdg = WrapRadians(
                peer.smoothFootHdg + WrapRadians(peer.targetHeadingRad - peer.smoothFootHdg) * alpha);
        }

        if (peer.posed && peer.hold == live::Hold::None && peer.seat < 0) {
            WalkPosed(base, nowMs, peer, cur);
            ShowFootNametag(base, localPos, nowMs, peer, cur, outNametags);
            return;
        }
        if (peer.hold != live::Hold::None) {
            peer.smoothFootX = cur.x;
            peer.smoothFootY = cur.y;
            peer.smoothFootZ = cur.z;
            peer.needsImmediateTaskClear = false;
            peer.foot.Reset();
            peer.place.Reset();
            peer.runaway.Reset();
            ShowFootNametag(base, localPos, nowMs, peer, cur, outNametags);
            return;
        }
        if (fullSync_.load(std::memory_order_relaxed)) {
            FollowOnFoot(base, nowMs, peer, cur, scarlett::abi::Vec3{predX, predY, predZ, 0.0f}, speed2d, packetAge, !hadSmoothFoot, dt);
            ShowFootNametag(base, localPos, nowMs, peer, cur, outNametags);
            return;
        }

        float errX = predX - cur.x;
        float errY = predY - cur.y;
        float errZ = predZ - cur.z;
        float err2d = std::sqrt(errX * errX + errY * errY);

        if (speed2d < 0.18f) {
            if (peer.idleSinceMs == 0) peer.idleSinceMs = nowMs;
        } else {
            peer.idleSinceMs = 0;
        }

        // The block above may have just initialized hasSmoothFoot. Keep the pre-block
        // value so a truly first snapshot still performs its one-time snap.
        const bool firstSnap = !hadSmoothFoot;
        // A player ped is not teleported for a momentary 4 m gap. That turned the
        // normal order-answer lag into visible jumps. Keep the hard place only for
        // a truly impossible gap and let the sustained-gap policy below decide the
        // ordinary cases (5 m for 1.5 s, 4 m for 0.75 s at speed, 0.6 m for 3 s
        // standing).
        const bool hardDesync = (err2d > 8.0f) || (std::fabs(errZ) > 3.0f);
        const bool stalePacket = packetAge >= 220ULL;
        const bool inSmoothRecovery = (nowMs < peer.smoothRecoveryUntilMs) || stalePacket;
        const bool freshPacket = !stalePacket;
        const bool fastMoving = speed2d > 3.5f && err2d > 4.0f;
        const bool farMoving = speed2d >= 0.5f && err2d > 5.0f;
        if (fastMoving) {
            if (peer.footFastSinceMs == 0) peer.footFastSinceMs = nowMs;
        } else {
            peer.footFastSinceMs = 0;
        }
        if (farMoving) {
            if (peer.footFarSinceMs == 0) peer.footFarSinceMs = nowMs;
        } else {
            peer.footFarSinceMs = 0;
        }
        const bool fastElapsed = (peer.footFastSinceMs != 0) &&
            (scarlett::abi::ElapsedMs(nowMs, peer.footFastSinceMs) >= 750ULL);
        const bool farElapsed = (peer.footFarSinceMs != 0) &&
            (scarlett::abi::ElapsedMs(nowMs, peer.footFarSinceMs) >= 1500ULL);
        const bool idleElapsed = (peer.idleSinceMs != 0) && (scarlett::abi::ElapsedMs(nowMs, peer.idleSinceMs) >= 3000ULL);
        const bool idleSnap = freshPacket && !inSmoothRecovery && (speed2d < 0.15f) && idleElapsed &&
                              !peer.isAiming && !peer.isShooting && (err2d > 0.6f);
        const bool sustainedSnap = freshPacket && !inSmoothRecovery &&
                                   (fastElapsed || farElapsed || idleSnap);

        const bool taskClear = peer.needsImmediateTaskClear;
        const bool allowHardSnap = !inSmoothRecovery || taskClear;
        if (firstSnap || taskClear || (allowHardSnap && (hardDesync || sustainedSnap))) {
            if (firstSnap || taskClear || hardDesync || (!peer.isAiming && !peer.isShooting)) {
                scarlett::abi::ClearPedTasksImmediately(base, peer.ped);
            }
            scarlett::abi::SetEntityVelocity(base, peer.ped, 0.0f, 0.0f, 0.0f);
            scarlett::abi::SetEntityCoordsNoOffset(base, peer.ped, predX, predY, predZ);
            peer.smoothFootX = predX;
            peer.smoothFootY = predY;
            peer.smoothFootZ = predZ;
            peer.hasSmoothFoot = true;
            peer.footTaskMode = FootTaskMode::Idle;
            peer.gaitTier = 0;
            peer.gaitTaskActive = false;
            peer.settleIssued = false;
            peer.needsImmediateTaskClear = false;
            peer.foot.Reset();
            peer.lastAimTaskMs = 0;
            peer.footFarSinceMs = 0;
            peer.footFastSinceMs = 0;
            if ((firstSnap || taskClear || hardDesync || sustainedSnap) &&
                scarlett::abi::ElapsedMs(nowMs, peer.lastRunawayLogMs) >= 2000ULL) {
                peer.lastRunawayLogMs = nowMs;
                const char* why = firstSnap ? "firstSnap" :
                    (taskClear ? "taskClear" :
                        (hardDesync ? "hardDesync" :
                            (fastElapsed ? "fastSnap" : (farElapsed ? "farSnap" : "standSnap"))));
                char snapBuf[256];
                std::snprintf(snapBuf, sizeof(snapBuf),
                    "[peer-foot] snap %s reason=%s err=%.2fm spd=%.2f ageMs=%llu recovery=%d",
                    peer.displayName.c_str(), why, err2d, speed2d,
                    static_cast<unsigned long long>(packetAge), inSmoothRecovery ? 1 : 0);
                pendingLogs_.push_back(snapBuf);
                scarlett::trace::GlobalSyncTrace().Emit(
                    "peer_foot", "snap", peer.id, peer.activeModel64, 0U, predX, predY, predZ, snapBuf);
            }
            cur = scarlett::abi::Vec3{predX, predY, predZ, 0.0f};
        } else {
            peer.smoothFootX = cur.x;
            peer.smoothFootY = cur.y;
            peer.smoothFootZ = cur.z;
            // Per-frame velocity/position correction breaks the gait (the copy slides
            // without legs). Keep only the gentle assist used by v2.5.4 and never call
            // SetEntityCoordsNoOffset during motion.
            if (speed2d >= 0.18f && err2d > 0.65f) {
                scarlett::abi::Vec3 curVel = scarlett::abi::GetEntityVelocity(base, peer.ped);
                float tgtVx = (std::max)(-9.5f, (std::min)(9.5f, peer.packetVelX + errX * 1.8f));
                float tgtVy = (std::max)(-9.5f, (std::min)(9.5f, peer.packetVelY + errY * 1.8f));
                float outVx = curVel.x * 0.55f + tgtVx * 0.45f;
                float outVy = curVel.y * 0.55f + tgtVy * 0.45f;
                float outVz = (std::fabs(errZ) < 1.5f)
                    ? curVel.z
                    : (std::max)(-8.0f, (std::min)(8.0f, peer.packetVelZ + errZ * 2.0f));
                scarlett::abi::SetEntityVelocity(base, peer.ped, outVx, outVy, outVz);
            }
        }

        if (speed2d < 0.18f && !peer.isAiming && !peer.isShooting) TurnOnFoot(base, peer, dt);
        ShowFootNametag(base, localPos, nowMs, peer, cur, outNametags);
    }

    static void TurnOnFoot(uintptr_t base, const RemotePeer& peer, float dt) {
        const float is = scarlett::abi::GetEntityHeading(base, peer.ped), off = WrapRadians(peer.targetHeadingRad - is), most = 8.0f * dt;
        if (std::fabs(off) > 0.05f) scarlett::abi::SetEntityHeading(base, peer.ped, WrapRadians(is + (std::max)(-most, (std::min)(most, off))));
    }

    /// With the full synchronization a copy walks by itself, and it is only put in its place when it cannot get there.
    void FollowOnFoot(uintptr_t base, ULONGLONG nowMs, RemotePeer& peer, scarlett::abi::Vec3& cur, const scarlett::abi::Vec3& to, float speed, ULONGLONG ageMs, bool appeared, float dt) {
        const auto arrive = [&] {
            scarlett::abi::SetEntityCoordsNoOffset(base, peer.ped, to.x, to.y, to.z);
            cur = to;
        };
        peer.hasSmoothFoot = true;
        if (peer.needsImmediateTaskClear) {
            scarlett::abi::ClearPedTasksImmediately(base, peer.ped);
            RestFoot(peer);
            peer.needsImmediateTaskClear = false;
            appeared = true;
        }
        if (peer.seat >= 0) {
            // It sits in a vehicle that is not here yet: it goes along without it. An order in every frame would shake it.
            if (peer.foot.Going() || peer.footTaskMode != FootTaskMode::Idle) { scarlett::abi::ClearPedTasks(base, peer.ped, false); RestFoot(peer); }
            arrive();
            scarlett::abi::SetEntityVelocity(base, peer.ped, peer.packetVelX, peer.packetVelY, peer.packetVelZ);
            peer.smoothFootX = cur.x; peer.smoothFootY = cur.y; peer.smoothFootZ = cur.z;
            return;
        }
        foot::Placer::Look look;
        look.gap = std::hypot(to.x - cur.x, to.y - cur.y);
        look.up = to.z - cur.z;
        look.speed = speed;
        look.appeared = appeared;
        look.sure = ageMs < 220ULL && nowMs >= peer.smoothRecoveryUntilMs;
        look.going = peer.foot.Going();
        look.armed = peer.isAiming || peer.isShooting;
        const foot::Placer::Do what = peer.place.Step(nowMs, look);
        if (what == foot::Placer::Do::Walk) {
            WalkCopy(base, nowMs, peer, cur, to.z, ageMs, dt);
        } else {
            ++peer.putOnFoot;
            const scarlett::abi::Vec3 was = scarlett::abi::GetEntityVelocity(base, peer.ped);
            if (what == foot::Placer::Do::PutRunning) {
                // A bit in front: what it takes to set off again would be lost. And its new order goes in this same frame.
                const float ahead = static_cast<float>(foot::Placer::Ahead(speed));
                cur = scarlett::abi::Vec3{to.x + peer.packetVelX * ahead, to.y + peer.packetVelY * ahead, to.z + (std::max)(-1.0f, (std::min)(1.0f, peer.packetVelZ * ahead)), 0.0f};
                scarlett::abi::SetEntityCoordsNoOffset(base, peer.ped, cur.x, cur.y, cur.z);
                scarlett::abi::SetEntityVelocity(base, peer.ped, peer.packetVelX, peer.packetVelY, was.z);
                game::ForcePedUpdate(base, peer.ped, false, false);
                peer.foot.Moved();
                WalkCopy(base, nowMs, peer, cur, cur.z, ageMs, dt);
            } else {
                if (!look.armed || appeared || look.gap > foot::Placer::kHardMeters) scarlett::abi::ClearPedTasksImmediately(base, peer.ped);
                scarlett::abi::SetEntityVelocity(base, peer.ped, 0.0f, 0.0f, 0.0f);
                arrive();
                RestFoot(peer);
            }
            if (scarlett::abi::ElapsedMs(nowMs, peer.lastRunawayLogMs) >= 2000ULL) {
                peer.lastRunawayLogMs = nowMs;
                char text[288];
                std::snprintf(text, sizeof(text), "[peer-foot] snap %s reason=%s err=%.2fm up=%.2fm spd=%.2f own=%.2f ageMs=%llu running=%d total=%u air=%d down=%d jump=%d frame=%.0fms", peer.displayName.c_str(),
                    peer.place.Why(), look.gap, look.up, speed, std::hypot(was.x, was.y), static_cast<unsigned long long>(ageMs), what == foot::Placer::Do::PutRunning ? 1 : 0, peer.putOnFoot,
                    game::IsEntityInAir(base, peer.ped) ? 1 : 0, scarlett::abi::IsPedRagdoll(base, peer.ped) ? 1 : 0, game::IsPedJumping(base, peer.ped) ? 1 : 0, dt * 1000.0f);
                pendingLogs_.push_back(text);
                scarlett::trace::GlobalSyncTrace().Emit("peer_foot", "snap", peer.id, peer.activeModel64, 0U, to.x, to.y, to.z, text);
            }
        }
        if (speed < 0.18f && !look.armed && !peer.foot.Going()) TurnOnFoot(base, peer, dt);
        peer.smoothFootX = cur.x; peer.smoothFootY = cur.y; peer.smoothFootZ = cur.z;
        if (scarlett::abi::ElapsedMs(nowMs, peer.lastRunningLogMs) >= 10000ULL) {
            peer.lastRunningLogMs = nowMs;
            const foot::Follower::Running r = peer.foot.TakeRunning();
            if (r.frames > 30) {
                char text[320];
                std::snprintf(text, sizeof(text), "[peer-foot] running %s: asked %.2f m/s, did %.2f m/s, %.2f m behind, %d frames, pushed on %d times, put %u times; "
                    "orders new=%d pace=%d forgotten=%d turn=%d spent=%d old=%d placed=%d; last run ordered at %.2f, %.2f m/s after 1 s", peer.displayName.c_str(),
                    r.asked / r.frames, r.own / r.frames, r.behind / r.frames, r.frames, r.pushes, peer.putOnFoot,
                    r.orders[0], r.orders[1], r.orders[2], r.orders[3], r.orders[4], r.orders[5], r.orders[6], r.given, r.after);
                pendingLogs_.push_back(text);
            }
        }
    }

    static bool AimsOnFoot(const RemotePeer& peer) {
        return peer.footTaskMode == FootTaskMode::AimStand || peer.footTaskMode == FootTaskMode::ShootStand || peer.footTaskMode == FootTaskMode::AimMove;
    }

    static constexpr uint32_t kWalkingState = 0xD827C3DBu;
    static constexpr uint32_t kRunningState = 0xFFF7E7A4u;  // beside the one of walking in the code that chooses the state of a body

    /// Gives the game what FootFollow.h decides. While it aims, the order is the one of the weapon and here it is only put right.
    void WalkCopy(uintptr_t base, ULONGLONG nowMs, RemotePeer& peer, scarlett::abi::Vec3& cur, float z, ULONGLONG ageMs, float dt) {
        const scarlett::abi::Vec3 v = scarlett::abi::GetEntityVelocity(base, peer.ped);
        const auto put = [&](double x, double y) {
            const float up = (std::max)(-0.5f * dt, (std::min)(0.5f * dt, z - cur.z));
            cur.x = static_cast<float>(x);
            cur.y = static_cast<float>(y);
            cur.z += up;
            scarlett::abi::SetEntityCoordsNoOffset(base, peer.ped, cur.x, cur.y, cur.z);
        };
        const float own = std::hypot(v.x, v.y);
        if (AimsOnFoot(peer)) {
            peer.foot.Reset();
            const double gx = peer.targetX - cur.x, gy = peer.targetY - cur.y, gap = std::hypot(gx, gy);
            if (peer.footTaskMode == FootTaskMode::AimMove || own > 0.3f || gap < foot::Follower::kNearMeters || gap > foot::Follower::kEaseMeters) return;
            const double step = (std::min)(foot::Follower::kEaseSpeed * dt, gap * 0.5);
            put(cur.x + gx / gap * step, cur.y + gy / gap * step);
            return;
        }
        foot::Heard heard;
        heard.x = peer.targetX; heard.y = peer.targetY;
        heard.vx = peer.packetVelX; heard.vy = peer.packetVelY;
        heard.ageMs = ageMs;
        heard.sprint = peer.isSprinting;
        const foot::Order order = peer.foot.Step(nowMs, heard, {cur.x, cur.y, v.x, v.y});
        switch (order.kind) {
            case foot::Order::Kind::Go:
                scarlett::abi::TaskGoStraightToCoord(base, peer.ped, static_cast<float>(order.x), static_cast<float>(order.y), peer.targetZ,
                    peer.foot.OrderRatio(), -1, peer.targetHeadingRad, false);
                peer.footTaskMode = FootTaskMode::Move;
                peer.lastGaitTaskMs = nowMs;
                break;
            case foot::Order::Kind::Stop:
                scarlett::abi::ClearPedTasks(base, peer.ped, false);
                scarlett::abi::SetPedDesiredMoveBlendRatio(base, peer.ped, 0.0f);
                scarlett::abi::SetPedMoveRateOverride(base, peer.ped, 1.0f);
                peer.footTaskMode = FootTaskMode::Idle;
                peer.lastGaitTaskMs = nowMs;
                break;
            case foot::Order::Kind::Ease: put(order.x, order.y); break;
            default: break;
        }
        if (peer.foot.Going()) {
            if (peer.foot.Kick(nowMs)) {
                // Fifth game with two people, three ways in turns: 400 ms later one of 15 put in a walk still stood there, against 8
                // of 15 left alone and 9 of 14 put in a run. Whether a run takes hold once it walks is what takes turns now.
                peer.kickWay ^= 1;
                peer.kickTook = game::ForcePedMotionState(base, peer.ped, kWalkingState, 0, false);
                peer.kickMs = nowMs;
                peer.kickOwn = -1.0f;
            }
            if (peer.kickMs != 0 && peer.kickOwn < 0 && nowMs - peer.kickMs >= 300ULL) {
                peer.kickOwn = own;
                if (peer.kickWay != 0 && own > 0.5f && own < 3.0f) game::ForcePedMotionState(base, peer.ped, kRunningState, 0, false);
            }
            if (peer.kickMs != 0 && nowMs - peer.kickMs >= 800ULL) {
                char text[176];
                std::snprintf(text, sizeof(text), "[peer-foot] %s sets off, put in a walk%s: taken=%d, %.2f m/s after 300 ms and %.2f after 800, frame=%.0fms", peer.displayName.c_str(), peer.kickWay != 0 ? " and then in a run" : "",
                    peer.kickTook ? 1 : 0, peer.kickOwn, own, dt * 1000.0f);
                if (++peer.kicksTold <= 60) pendingLogs_.push_back(text);
                peer.kickMs = 0;
            }
            game::SetPedMaxMoveBlendRatio(base, peer.ped, 3.0f);
            scarlett::abi::SetPedDesiredMoveBlendRatio(base, peer.ped, peer.foot.Ratio());
            scarlett::abi::SetPedMoveRateOverride(base, peer.ped, 1.0f + 0.15f * static_cast<float>(peer.foot.Lack()));
            double nx = 0, ny = 0;
            if (catchUp_.load(std::memory_order_relaxed) && peer.foot.CatchUp(dt, {cur.x, cur.y, v.x, v.y}, nx, ny)) {
                cur.x += static_cast<float>(nx);
                cur.y += static_cast<float>(ny);
                scarlett::abi::SetEntityCoordsNoOffset(base, peer.ped, cur.x, cur.y, cur.z);
            }
        }
        const foot::Runaway::Do stop = peer.runaway.Step(nowMs, !peer.foot.Going(), own, [&] {
            return game::MeleeNow(base, peer.ped).action != 0 || game::IsPedJumping(base, peer.ped) || game::IsEntityInAir(base, peer.ped) ||
                scarlett::abi::IsPedRagdoll(base, peer.ped);
        });
        if (stop == foot::Runaway::Do::Ask) {
            scarlett::abi::ClearPedTasks(base, peer.ped, false);
            scarlett::abi::SetPedDesiredMoveBlendRatio(base, peer.ped, 0.0f);
        } else if (stop == foot::Runaway::Do::Stop) {
            scarlett::abi::ClearPedTasksImmediately(base, peer.ped);
            scarlett::abi::SetEntityVelocity(base, peer.ped, 0.0f, 0.0f, v.z);
            char text[160];
            std::snprintf(text, sizeof(text), "[peer-foot] %s went on at %.2f m/s after the order to stop", peer.displayName.c_str(), own);
            pendingLogs_.push_back(text);
        }
        peer.gaitTaskActive = peer.foot.Going();
    }

    /// A copy with the posture of its player is only told to go and to stop.
    static void WalkPosed(uintptr_t base, ULONGLONG nowMs, RemotePeer& peer, const scarlett::abi::Vec3& cur) {
        peer.hasSmoothFoot = true;
        peer.smoothFootX = cur.x; peer.smoothFootY = cur.y; peer.smoothFootZ = cur.z;
        peer.place.Reset();
        peer.runaway.Reset();
        peer.kickMs = 0;
        if (peer.needsImmediateTaskClear) {
            scarlett::abi::ClearPedTasksImmediately(base, peer.ped);
            RestFoot(peer);
            peer.needsImmediateTaskClear = false;
        }
        if (AimsOnFoot(peer)) { peer.foot.Reset(); return; }
        const scarlett::abi::Vec3 v = scarlett::abi::GetEntityVelocity(base, peer.ped);
        foot::Heard heard;
        heard.x = peer.posedX; heard.y = peer.posedY;
        heard.vx = peer.posedVx; heard.vy = peer.posedVy;
        heard.sprint = peer.isSprinting;
        const foot::Order order = peer.foot.Step(nowMs, heard, {cur.x, cur.y, v.x, v.y});
        if (order.kind == foot::Order::Kind::Go) {
            scarlett::abi::TaskGoStraightToCoord(base, peer.ped, static_cast<float>(order.x), static_cast<float>(order.y), cur.z, peer.foot.OrderRatio(), -1, peer.targetHeadingRad, false);
            peer.footTaskMode = FootTaskMode::Move;
            peer.lastGaitTaskMs = nowMs;
        } else if (order.kind == foot::Order::Kind::Stop) {
            scarlett::abi::ClearPedTasks(base, peer.ped, false);
            scarlett::abi::SetPedDesiredMoveBlendRatio(base, peer.ped, 0.0f);
            peer.footTaskMode = FootTaskMode::Idle;
            peer.lastGaitTaskMs = nowMs;
        }
        if (peer.foot.Going()) {
            game::SetPedMaxMoveBlendRatio(base, peer.ped, 3.0f);
            scarlett::abi::SetPedDesiredMoveBlendRatio(base, peer.ped, peer.foot.Ratio());
        }
        peer.gaitTaskActive = peer.foot.Going();
    }

    /// As if the copy had just appeared, except that it stays where it is.
    static void RestFoot(RemotePeer& peer) {
        peer.foot.Reset();
        peer.place.Reset();
        peer.runaway.Reset();
        peer.footTaskMode = FootTaskMode::Idle;
        peer.gaitTier = 0;
        peer.gaitTaskActive = false;
        peer.settleIssued = false;
        peer.lastAimTaskMs = 0;
        peer.idleSinceMs = 0;
        peer.footFarSinceMs = 0;
        peer.footFastSinceMs = 0;
    }

    void ShowFootNametag(
        uintptr_t base,
        const scarlett::abi::Vec3& localPos,
        ULONGLONG nowMs,
        RemotePeer& peer,
        const scarlett::abi::Vec3& cur,
        std::vector<scarlett::ui::NametagItem>& outNametags) {
        float ldx = cur.x - localPos.x;
        float ldy = cur.y - localPos.y;
        float ldz = cur.z - localPos.z;
        float distToLocal = std::sqrt(ldx * ldx + ldy * ldy + ldz * ldz);
        if (sight_.InRange(distToLocal, false)) {
            bool usedBone = false;
            float boneDz = 0.0f;
            scarlett::abi::Vec3 anchor = ResolveNametagAnchor(base, peer, cur, &usedBone, &boneDz);
            float sx = 0.0f;
            float sy = 0.0f;
            bool w2sOk = scarlett::abi::GetScreenCoordFromWorldCoord(
                base, anchor.x, anchor.y, anchor.z, sx, sy);
            RecordW2sDiagnostics(peer, w2sOk, sx, sy, distToLocal, nowMs, usedBone ? 1 : 0, boneDz);
            if (w2sOk && sight_.Shows(peer.id, nowMs)) {
                float maxHp = static_cast<float>((std::max)(1, peer.cachedMaxHealth));
                float hpPct = (std::max)(0.0f, (std::min)(1.0f, static_cast<float>(peer.syncedHealth) / maxHp));
                outNametags.push_back(scarlett::ui::NametagItem{
                    peer.displayName, sx, sy, distToLocal, hpPct, false, peer.isShooting, peer.armour,
                    speakingIds_.count(peer.id) != 0});
            }
        }
    }

    static bool ContainsHandle(
        const std::vector<scarlett::abi::NativeHandle>& list,
        const scarlett::abi::NativeHandle& h) {
        for (const auto& item : list) {
            if (item == h) return true;
        }
        return false;
    }

    bool HasInFlightSpawnTaskUnlocked() const {
        for (const auto& kv : peers_) {
            const RemotePeer& p = kv.second;
            if (p.asyncTaskPtr != 0 || p.vehSpawnTask != 0) {
                return true;
            }
        }
        return false;
    }

    bool ValidateSpawnedPedCandidateUnlocked(
        uintptr_t base,
        scarlett::abi::NativeHandle candidate,
        RemotePeer& peer,
        ULONGLONG nowMs) {
        uint64_t actualModel = scarlett::abi::GetEntityModel(base, candidate);
        bool isPed = (actualModel != 0) && scarlett::abi::IsModelAPed64(base, actualModel);
        bool modelOk = (peer.activeModel64 == 0) || (actualModel == peer.activeModel64);
        if (actualModel != 0 && isPed && modelOk) {
            return true;
        }
        char logBuf[256];
        std::snprintf(
            logBuf,
            sizeof(logBuf),
            "[async-guard] Ignored recycled/mismatched ped handle for %s (got model=0x%llX isPed=%d, expected=0x%llX)",
            peer.displayName.c_str(),
            static_cast<unsigned long long>(actualModel),
            isPed ? 1 : 0,
            static_cast<unsigned long long>(peer.activeModel64));
        pendingLogs_.push_back(logBuf);
        peer.asyncTaskPtr = 0;
        peer.stage = SpawnStage::Idle;
        peer.nextRetryMs = nowMs + 350;
        return false;
    }

    bool ValidateSpawnedVehicleCandidateUnlocked(
        uintptr_t base,
        scarlett::abi::NativeHandle ent,
        RemotePeer& peer,
        ULONGLONG nowMs) {
        uint64_t actualModel = scarlett::abi::GetEntityModel(base, ent);
        bool isVeh = (actualModel != 0) && scarlett::abi::IsModelAVehicle64(base, actualModel);
        bool modelOk = (peer.vehModel == 0) || (actualModel == peer.vehModel);
        if (actualModel != 0 && isVeh && modelOk) {
            return true;
        }
        char logBuf[256];
        std::snprintf(
            logBuf,
            sizeof(logBuf),
            "[async-guard] Ignored recycled/mismatched vehicle handle for %s (got model=0x%llX isVeh=%d, expected=0x%llX)",
            peer.displayName.c_str(),
            static_cast<unsigned long long>(actualModel),
            isVeh ? 1 : 0,
            static_cast<unsigned long long>(peer.vehModel));
        pendingLogs_.push_back(logBuf);
        peer.vehSpawnTask = 0;
        peer.vehSpawnQueued = false;
        peer.nextRetryMs = nowMs + 350;
        return false;
    }

    void AbandonPedSpawnTaskUnlocked(RemotePeer& peer, ULONGLONG nowMs) {
        if (peer.asyncTaskPtr != 0) {
            orphanPedTasks_.push_back(OrphanPedTask{
                peer.asyncTaskPtr, nowMs, peer.activeModel64, scarlett::abi::TaskSlots::Global().Turn(peer.asyncTaskPtr)});
            peer.asyncTaskPtr = 0;
        }
    }

    void AbandonVehSpawnTaskUnlocked(RemotePeer& peer, ULONGLONG nowMs) {
        if (peer.vehSpawnTask != 0) {
            orphanVehTasks_.push_back(OrphanVehTask{
                peer.vehSpawnTask, nowMs, peer.vehModel, scarlett::abi::TaskSlots::Global().Turn(peer.vehSpawnTask)});
            peer.vehSpawnTask = 0;
        }
        peer.vehSpawnQueued = false;
    }

    void PumpOrphanVehiclesUnlocked(
        uintptr_t base,
        ULONGLONG nowMs,
        scarlett::abi::NativeHandle localPed,
        scarlett::abi::NativeHandle localVehicle,
        const std::vector<scarlett::abi::NativeHandle>& excludedHandles = {}) {
        if (!base) return;
        for (auto it = orphanPedTasks_.begin(); it != orphanPedTasks_.end();) {
            if (scarlett::abi::TaskSlots::Global().Turn(it->taskPtr) != it->turn) {
                it = orphanPedTasks_.erase(it);  // what is there now belongs to somebody else
                continue;
            }
            scarlett::abi::NativeHandle ent{};
            uint8_t state = 0;
            if (scarlett::abi::ReadCompletedPedTask(base, it->taskPtr, ent, state) && ent.IsValid()) {
                if (ent != localPed &&
                    ent != localVehicle &&
                    !ContainsHandle(excludedHandles, ent) &&
                    !IsHandleOwnedUnlocked(ent, "") &&
                    !IsVehicleOwnedUnlocked(ent, "") &&
                    scarlett::abi::DoesEntityExist(base, ent)) {
                    uint64_t actualModel = scarlett::abi::GetEntityModel(base, ent);
                    if (actualModel != 0 &&
                        scarlett::abi::IsModelAPed64(base, actualModel) &&
                        (it->expectedModel64 == 0 || actualModel == it->expectedModel64)) {
                        scarlett::abi::SafeDeletePed(base, ent);
                        pendingLogs_.push_back("Cleaned up orphan remote ped");
                    }
                }
                it = orphanPedTasks_.erase(it);
                continue;
            }
            if (state == 6 || state == 7 || (nowMs >= it->queuedMs && (nowMs - it->queuedMs) > 20000ULL)) {
                it = orphanPedTasks_.erase(it);
                continue;
            }
            ++it;
        }
        for (auto it = orphanVehTasks_.begin(); it != orphanVehTasks_.end();) {
            if (scarlett::abi::TaskSlots::Global().Turn(it->taskPtr) != it->turn) {
                it = orphanVehTasks_.erase(it);
                continue;
            }
            scarlett::abi::NativeHandle ent{};
            uint8_t state = 0;
            if (scarlett::abi::ReadCompletedPedTask(base, it->taskPtr, ent, state) && ent.IsValid()) {
                if (ent != localVehicle &&
                    ent != localPed &&
                    !ContainsHandle(excludedHandles, ent) &&
                    !IsVehicleOwnedUnlocked(ent, "") &&
                    !IsHandleOwnedUnlocked(ent, "") &&
                    scarlett::abi::DoesEntityExist(base, ent)) {
                    uint64_t actualModel = scarlett::abi::GetEntityModel(base, ent);
                    if (actualModel != 0 &&
                        scarlett::abi::IsModelAVehicle64(base, actualModel) &&
                        (it->expectedModel64 == 0 || actualModel == it->expectedModel64)) {
                        scarlett::abi::SafeDeleteVehicle(base, ent);
                        pendingLogs_.push_back("Cleaned up orphan remote vehicle");
                    }
                }
                it = orphanVehTasks_.erase(it);
                continue;
            }
            if (state == 6 || state == 7 || (nowMs >= it->queuedMs && (nowMs - it->queuedMs) > 20000ULL)) {
                it = orphanVehTasks_.erase(it);
                continue;
            }
            ++it;
        }
        for (auto it = pendingDeleteVehicles_.begin(); it != pendingDeleteVehicles_.end();) {
            scarlett::abi::NativeHandle v = *it;
            if (!v.IsValid() || !scarlett::abi::DoesEntityExist(base, v)) {
                it = pendingDeleteVehicles_.erase(it);
                continue;
            }
            if (v != localVehicle && !ContainsHandle(excludedHandles, v) && !IsVehicleOwnedUnlocked(v, "")) {
                scarlett::abi::NativeHandle drv = scarlett::abi::GetPedInVehicleSeat(base, v, -1);
                if (!drv.IsValid() || !IsHandleOwnedUnlocked(drv, "")) {
                    scarlett::abi::SafeDeleteVehicle(base, v);
                    pendingLogs_.push_back("Deleted deferred remote vehicle");
                    it = pendingDeleteVehicles_.erase(it);
                    continue;
                }
            }
            ++it;
        }
    }

    void DetachPedAndReleaseVehicleUnlocked(
        uintptr_t base,
        RemotePeer& peer,
        scarlett::abi::NativeHandle localVehicle,
        ULONGLONG nowMs,
        bool deleteOwnedVehicle) {
        AbandonVehSpawnTaskUnlocked(peer, nowMs);
        HoldWheelUnlocked(base, nowMs, peer, false);
        if (peer.vehicle.IsValid() && peer.vehicle == localVehicle && (peer.vehicleFromRegistry || InRegistryUnlocked(0))) {
            peer.rideBefore = localVehicle;
        }
        if (peer.vehicle.IsValid()) {
            char relBuf[224];
            std::snprintf(
                relBuf,
                sizeof(relBuf),
                "[peer-veh] release %s model=0x%llX netId=0x%08X delete=%d shared=%d",
                peer.displayName.c_str(),
                static_cast<unsigned long long>(peer.vehModel),
                peer.vehNetId,
                deleteOwnedVehicle ? 1 : 0,
                peer.vehicleIsShared ? 1 : 0);
            pendingLogs_.push_back(relBuf);
            scarlett::trace::GlobalSyncTrace().Emit(
                "peer_veh", "release", peer.id, peer.vehModel, peer.vehNetId,
                peer.targetX, peer.targetY, peer.targetZ, relBuf);
        }

        if (peer.ped.IsValid() &&
            scarlett::abi::DoesEntityExist(base, peer.ped) &&
            !PulledOutUnlocked(base, nowMs, peer) &&
            scarlett::abi::IsPedInAnyVehicle(base, peer.ped)) {
            scarlett::abi::NativeHandle curVeh = scarlett::abi::GetVehiclePedIsIn(base, peer.ped);
            scarlett::abi::ClearPedTasksImmediately(base, peer.ped);
            scarlett::abi::SetEntityCoordsNoOffset(
                base, peer.ped, peer.targetX, peer.targetY, peer.targetZ + 0.12f);
            if (curVeh.IsValid() && curVeh != localVehicle && curVeh != peer.vehicle && !peer.vehicleIsShared) {
                pendingDeleteVehicles_.push_back(curVeh);
            }
        }

        if (peer.vehicle.IsValid()) {
            if (scarlett::abi::DoesEntityExist(base, peer.vehicle)) {
                scarlett::abi::SetVehicleIndividualDoorsLocked(base, peer.vehicle, 0, 1);
                if (peer.appliedVehInvincible) {
                    scarlett::abi::SetEntityInvincible(base, peer.vehicle, false);
                }
                if (peer.vehicleIsShared && !peer.vehicleFromRegistry && peer.appliedLightMode >= 0) live::FreeLights(base, peer.vehicle);
            }
            if (deleteOwnedVehicle && !peer.vehicleIsShared) {
                bool pedStillIn = peer.ped.IsValid() && scarlett::abi::IsPedInAnyVehicle(base, peer.ped);
                if (peer.vehicle != localVehicle && !pedStillIn &&
                    scarlett::abi::DoesEntityExist(base, peer.vehicle)) {
                    scarlett::abi::SafeDeleteVehicle(base, peer.vehicle);
                    pendingLogs_.push_back("Despawned remote vehicle for " + peer.displayName);
                } else if (scarlett::abi::DoesEntityExist(base, peer.vehicle)) {
                    pendingDeleteVehicles_.push_back(peer.vehicle);
                    pendingLogs_.push_back("Deferred delete remote vehicle for " + peer.displayName);
                }
            }
        }

        peer.vehicle = scarlett::abi::NativeHandle{};
        peer.vehicleIsShared = false;
        peer.vehicleFromRegistry = false;
        peer.hasRender = false;
        peer.vehicleNeedsSnap = false;
        peer.appliedSeat = scarlett::abi::kNoSeat;
        peer.appliedDriverDoorLock = 0;
        peer.appliedVehInvincible = false;
        peer.lastVehDmgAuditMs = 0;
        peer.hasSmoothFoot = false;
        peer.gaitTaskActive = false;
        peer.footTaskMode = FootTaskMode::Idle;
        peer.gaitTier = 0;
        peer.settleIssued = false;
        peer.idleSinceMs = 0;
        peer.renderSteer = 0.0f;
        peer.appliedEngineOn = false;
        peer.appliedBrakeLights = false;
        peer.appliedHandbrake = false;
        peer.appliedLightMode = -1;
        peer.appliedHighbeams = false;
        peer.appliedSiren = false;
        peer.lastVehStateApplyMs = 0;
    }

    bool TryQueueVehicleSpawnUnlocked(
        uintptr_t base,
        ULONGLONG nowMs,
        int32_t pedTaskTypeId,
        RemotePeer& peer) {
        if (pedTaskTypeId < 0 || peer.vehSpawnTask != 0 || nowMs < peer.nextRetryMs) {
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
                scarlett::trace::GlobalSyncTrace().Emit(
                    "peer_veh", "model_invalid", peer.id, peer.vehModel, peer.vehNetId,
                    peer.targetX, peer.targetY, peer.targetZ, rejBuf);
            }
            peer.seat = scarlett::abi::kNoSeat;
            peer.vehModel = 0;
            peer.vehNetId = 0;
            return false;
        }
        if (!room::TheRoom().ForCar(room::For::Player)) return true;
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
            peer.vehSpawnX = peer.targetX;
            peer.vehSpawnY = peer.targetY;
            peer.vehSpawnZ = peer.targetZ;
            peer.vehSpawnQueued = true;
            peer.vehSpawnPeakState = 0;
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

    void CompleteVehicleSpawnUnlocked(
        uintptr_t base,
        RemotePeer& peer,
        scarlett::abi::NativeHandle ent,
        const char* viaMethod) {
        if (evictDupAmbientFn_) {
            evictDupAmbientFn_(base, peer.vehModel, peer.targetX, peer.targetY, peer.targetZ, ent, GetTickCount64());
        }
        scarlett::abi::SetEntityAsMissionEntity(base, ent, true, true);
        peer.vehicle = ent;
        peer.vehSpawnTask = 0;
        peer.vehSpawnQueued = false;
        peer.appliedSeat = scarlett::abi::kNoSeat;
        peer.appliedDriverDoorLock = 0;
        peer.appliedVehInvincible = false;
        peer.lastVehDmgAuditMs = 0;
        peer.hasRender = false;
        peer.vehicleNeedsSnap = false;
        peer.renderSteer = 0.0f;
        peer.appliedEngineOn = false;
        peer.appliedBrakeLights = false;
        peer.appliedHandbrake = false;
        peer.appliedLightMode = -1;
        peer.appliedHighbeams = false;
        peer.appliedSiren = false;
        peer.lastVehStateApplyMs = 0;
        peer.appliedEngHp = 1000;
        peer.appliedBodyHp = 1000;
        peer.appliedTyreMask = 0;
        peer.appliedDoorMask = 0;
        peer.appliedWinMask = 0;
        peer.vehSpawnPeakState = 0;
        peer.appliedVehLookHash = 0;
        SyncPeerVehicleLookUnlocked(base, peer);
        char okBuf[280];
        std::snprintf(
            okBuf,
            sizeof(okBuf),
            "Spawned remote vehicle for %s via %s (model=0x%llX, netId=0x%08X, handle=0x%llX:0x%llX, seat=%d, pos=(%.1f,%.1f,%.1f))",
            peer.displayName.c_str(),
            viaMethod,
            static_cast<unsigned long long>(peer.vehModel),
            peer.vehNetId,
            static_cast<unsigned long long>(ent.lo),
            static_cast<unsigned long long>(ent.hi),
            peer.seat,
            peer.targetX,
            peer.targetY,
            peer.targetZ);
        pendingLogs_.push_back(okBuf);
        scarlett::trace::GlobalSyncTrace().Emit(
            "peer_veh", "spawn", peer.id, peer.vehModel, peer.vehNetId,
            peer.targetX, peer.targetY, peer.targetZ, viaMethod ? viaMethod : "");
    }

    /// Reserves the wheel for the ped that drives it. A second or two after sitting next to another driver, the game
    /// starts a struggle for the wheel by itself, and whoever sits there ends up on the ground.
    /// Somebody is taking the car from this player, or their connection has been silent for as long as the server waits for them.
    static bool LeavesWheel(const RemotePeer& p, ULONGLONG nowMs) {
        return nowMs < p.wheelYieldUntilMs || (p.lastPacketMs != 0 && scarlett::abi::ElapsedMs(nowMs, p.lastPacketMs) >= kWheelSilentMs);
    }

    /// The game of this player is pulling them out of the car. Placing the copy would cut that.
    static bool PulledOutUnlocked(uintptr_t base, ULONGLONG nowMs, const RemotePeer& p) {
        return nowMs < p.wheelYieldUntilMs && p.ped.IsValid() && scarlett::game::IsPedBeingJacked(base, p.ped);
    }

    static void HoldWheelUnlocked(uintptr_t base, ULONGLONG nowMs, RemotePeer& peer, bool wanted) {
        const bool held = peer.wheelHeldIn.IsValid();
        if (held && (!wanted || peer.wheelHeldIn != peer.vehicle)) {
            if (scarlett::abi::DoesEntityExist(base, peer.wheelHeldIn)) {
                scarlett::abi::SetVehicleExclusiveDriver(base, peer.wheelHeldIn, scarlett::abi::NativeHandle{}, 0);
            }
            peer.wheelHeldIn = scarlett::abi::NativeHandle{};
        }
        if (!wanted || !peer.vehicle.IsValid() || !peer.ped.IsValid()) return;
        // The game forgets it now and then.
        if (peer.wheelHeldIn.IsValid() && peer.wheelHeldBy == peer.ped &&
            scarlett::abi::ElapsedMs(nowMs, peer.wheelHeldMs) < 2000ULL) return;
        scarlett::abi::SetVehicleExclusiveDriver(base, peer.vehicle, peer.ped, 0);
        peer.wheelHeldIn = peer.vehicle;
        peer.wheelHeldBy = peer.ped;
        peer.wheelHeldMs = nowMs;
    }

    void ApplyVehicleSeatingAndProtectionUnlocked(
        uintptr_t base,
        ULONGLONG nowMs,
        RemotePeer& peer,
        scarlett::abi::NativeHandle localPed,
        scarlett::abi::NativeHandle localVehicle,
        int32_t localNativeSeat) {
        if (!peer.vehicle.IsValid() || !peer.ped.IsValid()) return;
        // Wire seat 0 = driver (-1), 1 = copilot (0), 2 = rear left (1), etc.
        int32_t nativeSeat = peer.seat - 1;
        bool skipSeatWarp = false;
        if (peer.seat == 0 && !peer.vehicleIsShared) {
            if (peer.vehicle == localVehicle && localNativeSeat == -1 && localPed.IsValid()) {
                int32_t freePass = scarlett::abi::kNativeNoSeat;
                int32_t maxPass = scarlett::abi::GetVehicleMaxNumberOfPassengers(base, peer.vehicle);
                for (int32_t s = 0; s < maxPass; ++s) {
                    scarlett::abi::NativeHandle occ = scarlett::abi::GetPedInVehicleSeat(base, peer.vehicle, s);
                    if (!occ.IsValid() || scarlett::abi::IsVehicleSeatFree(base, peer.vehicle, s)) {
                        freePass = s;
                        break;
                    }
                }
                if (freePass >= 0) {
                    scarlett::abi::TaskWarpPedIntoVehicle(base, localPed, peer.vehicle, freePass);
                }
                scarlett::abi::SetPedIntoVehicle(base, peer.ped, peer.vehicle, -1);
                peer.appliedSeat = peer.seat;
                peer.lastSeatApplyMs = nowMs;
            }
        } else if (peer.vehicle == localVehicle && localNativeSeat >= -1 && nativeSeat == localNativeSeat) {
            int32_t freePass = scarlett::abi::kNativeNoSeat;
            int32_t maxPass = scarlett::abi::GetVehicleMaxNumberOfPassengers(base, peer.vehicle);
            for (int32_t s = 0; s < maxPass; ++s) {
                if (s != localNativeSeat && scarlett::abi::IsVehicleSeatFree(base, peer.vehicle, s)) {
                    freePass = s;
                    break;
                }
            }
            if (freePass >= 0) {
                nativeSeat = freePass;
            } else {
                skipSeatWarp = true;
            }
        }

        bool needsSeat = !skipSeatWarp && (peer.appliedSeat != peer.seat);
        if (!needsSeat && !skipSeatWarp && scarlett::abi::ElapsedMs(nowMs, peer.lastSeatApplyMs) > 1000ULL) {
            if (peer.seat == 0 && !peer.vehicleIsShared) {
                scarlett::abi::NativeHandle curDrv = scarlett::abi::GetPedInVehicleSeat(base, peer.vehicle, -1);
                needsSeat = (curDrv != peer.ped && curDrv != localPed) || !scarlett::abi::IsPedInAnyVehicle(base, peer.ped);
            } else {
                needsSeat = !scarlett::abi::IsPedInAnyVehicle(base, peer.ped);
            }
        }
        if (needsSeat) {
            scarlett::abi::SetPedIntoVehicle(base, peer.ped, peer.vehicle, nativeSeat);
            peer.appliedSeat = peer.seat;
            peer.lastSeatApplyMs = nowMs;
        }

        // Protect remote driver's seat, door & vehicle hull from ghost collisions.
        bool wantVehInvincible = (!peer.vehicleIsShared && peer.seat == 0);
        if (peer.appliedVehInvincible != wantVehInvincible) {
            scarlett::abi::SetEntityInvincible(base, peer.vehicle, wantVehInvincible);
            peer.appliedVehInvincible = wantVehInvincible;
        }
        int32_t wantDoorLock = (!peer.vehicleIsShared && peer.seat == 0 && !(peer.vehicle == localVehicle && localNativeSeat == -1)) ? 2 : 1;
        if (peer.appliedDriverDoorLock != wantDoorLock) {
            if (wantDoorLock == 2) {
                scarlett::abi::SetVehicleExclusiveDriver(base, peer.vehicle, peer.ped, 0);
            }
            scarlett::abi::SetVehicleIndividualDoorsLocked(base, peer.vehicle, 0, wantDoorLock);
            peer.appliedDriverDoorLock = wantDoorLock;
        }
    }

    bool InRegistryUnlocked(uint32_t vehNetId) const {
        scarlett::abi::NativeHandle ignored{};
        return resolveVehicle_ && resolveVehicle_(vehNetId, ignored);
    }

    /// When the system changes with somebody travelling as a passenger, that person moves to the new vehicle.
    static void MoveRiderUnlocked(
        uintptr_t base,
        RemotePeer& peer,
        scarlett::abi::NativeHandle localPed,
        scarlett::abi::NativeHandle localVehicle,
        int32_t localNativeSeat) {
        if (!peer.rideBefore.IsValid() || !peer.vehicle.IsValid()) return;
        if (peer.rideBefore == localVehicle && peer.vehicle != localVehicle && localNativeSeat >= 0) {
            scarlett::abi::TaskWarpPedIntoVehicle(base, localPed, peer.vehicle, localNativeSeat);
        }
        peer.rideBefore = scarlett::abi::NativeHandle{};
    }

    /// The registry creates and moves the vehicle. Here the peer only sits in it.
    void SitInRegisteredVehicleUnlocked(
        uintptr_t base,
        ULONGLONG nowMs,
        RemotePeer& peer,
        scarlett::abi::NativeHandle registered,
        scarlett::abi::NativeHandle localPed,
        scarlett::abi::NativeHandle localVehicle,
        int32_t localNativeSeat) {
        if (peer.vehSpawnTask != 0) AbandonVehSpawnTaskUnlocked(peer, nowMs);
        if (peer.vehicle.IsValid() && (!peer.vehicleFromRegistry || peer.vehicle != registered)) {
            DetachPedAndReleaseVehicleUnlocked(base, peer, localVehicle, nowMs, !peer.vehicleFromRegistry);
        }
        if (!registered.IsValid() || !scarlett::abi::DoesEntityExist(base, registered)) return;
        if (!peer.vehicle.IsValid()) {
            peer.vehicle = registered;
            peer.vehicleIsShared = true;
            peer.vehicleFromRegistry = true;
            peer.appliedSeat = scarlett::abi::kNoSeat;
            peer.appliedDriverDoorLock = 0;
            peer.appliedVehInvincible = false;
            peer.hasRender = false;
            MoveRiderUnlocked(base, peer, localPed, localVehicle, localNativeSeat);
            scarlett::trace::GlobalSyncTrace().Emit(
                "peer_veh", "bind_registry", peer.id, peer.vehModel, peer.vehNetId,
                peer.targetX, peer.targetY, peer.targetZ, "seat=" + std::to_string(peer.seat));
        }
        if (!peer.ped.IsValid() || peer.boards) return;
        const int32_t nativeSeat = peer.seat - 1;
        // Two people want the same seat: the server decides, and whoever loses moves on its own.
        const bool localHasIt = peer.vehicle == localVehicle && localNativeSeat == nativeSeat;
        const bool leaves = peer.seat == 0 && LeavesWheel(peer, nowMs);
        const bool due = !leaves && (peer.appliedSeat != peer.seat || scarlett::abi::ElapsedMs(nowMs, peer.lastSeatApplyMs) > 700ULL);
        if (!localHasIt && due) {
            if (scarlett::abi::GetPedInVehicleSeat(base, peer.vehicle, nativeSeat) != peer.ped) {
                scarlett::abi::SetPedIntoVehicle(base, peer.ped, peer.vehicle, nativeSeat);
            }
            peer.appliedSeat = peer.seat;
            peer.lastSeatApplyMs = nowMs;
        }
        const int32_t wantDoorLock = (peer.seat == 0 && !leaves && peer.vehicle != localVehicle) ? 2 : 1;
        if (peer.seat == 0 && peer.appliedDriverDoorLock != wantDoorLock) {
            scarlett::abi::SetVehicleIndividualDoorsLocked(base, peer.vehicle, 0, wantDoorLock);
            peer.appliedDriverDoorLock = wantDoorLock;
        }
        // Never against ourselves: at the wheel, the server is about to say whose it is.
        HoldWheelUnlocked(base, nowMs, peer, peer.seat == 0 && !leaves && !(peer.vehicle == localVehicle && localNativeSeat == -1));
    }

    // Handles vehicle lifecycle, driver protection and passenger seating (at 30 Hz).
    bool EnsurePeerVehicleSpawnedAndSeated(
        uintptr_t base,
        const scarlett::abi::Vec3& localPos,
        ULONGLONG nowMs,
        int32_t pedTaskTypeId,
        RemotePeer& peer,
        scarlett::abi::NativeHandle localPed,
        scarlett::abi::NativeHandle localVehicle,
        uint32_t localVehNetId,
        int32_t localNativeSeat,
        bool allowNewSpawns,
        const std::vector<scarlett::abi::NativeHandle>& excludedHandles) {
        if (peer.seat < 0 || peer.vehModel == 0) {
            DetachPedAndReleaseVehicleUnlocked(base, peer, localVehicle, nowMs, true);
            return false;
        }

        if (peer.vehModelRejectedFor != 0 && peer.vehModelRejectedFor == peer.vehModel) {
            peer.seat = scarlett::abi::kNoSeat;
            DetachPedAndReleaseVehicleUnlocked(base, peer, localVehicle, nowMs, true);
            return false;
        }

        if (peer.vehicleNeedsRespawn) {
            peer.vehicleNeedsRespawn = false;
            DetachPedAndReleaseVehicleUnlocked(base, peer, localVehicle, nowMs, true);
        }

        if (peer.vehicle.IsValid() && !scarlett::abi::DoesEntityExist(base, peer.vehicle)) {
            AbandonVehSpawnTaskUnlocked(peer, nowMs);
            peer.vehicle = scarlett::abi::NativeHandle{};
            peer.vehicleIsShared = false;
            peer.vehicleFromRegistry = false;
            peer.appliedSeat = scarlett::abi::kNoSeat;
            peer.appliedDriverDoorLock = 0;
            peer.appliedVehInvincible = false;
            peer.lastVehDmgAuditMs = 0;
            peer.hasRender = false;
        }

        scarlett::abi::NativeHandle registered{};
        if (resolveVehicle_ && resolveVehicle_(peer.vehNetId, registered)) {
            SitInRegisteredVehicleUnlocked(
                base, nowMs, peer, registered, localPed, localVehicle, localNativeSeat);
            return true;
        }
        if (peer.vehicleFromRegistry) {
            DetachPedAndReleaseVehicleUnlocked(base, peer, localVehicle, nowMs, false);
        }

        if (!peer.vehicle.IsValid() && peer.seat >= 0 && peer.vehNetId != 0) {
            scarlett::abi::NativeHandle sharedVeh = FindSharedVehicleUnlocked(
                base, peer.vehNetId, peer.vehModel, peer.id, localVehicle, localVehNetId);
            if (sharedVeh.IsValid() && scarlett::abi::DoesEntityExist(base, sharedVeh)) {
                AbandonVehSpawnTaskUnlocked(peer, nowMs);
                for (auto pdIt = pendingDeleteVehicles_.begin(); pdIt != pendingDeleteVehicles_.end();) {
                    if (*pdIt == sharedVeh) pdIt = pendingDeleteVehicles_.erase(pdIt);
                    else ++pdIt;
                }
                bool isShared = (localVehicle.IsValid() && sharedVeh == localVehicle)
                    ? ((peer.seat != 0) || (localNativeSeat == -1))
                    : true;
                peer.vehicle = sharedVeh;
                peer.vehicleIsShared = isShared;
                peer.appliedSeat = scarlett::abi::kNoSeat;
                peer.appliedDriverDoorLock = 0;
                peer.appliedVehInvincible = false;
                peer.lastVehDmgAuditMs = 0;
                peer.hasRender = false;
                peer.appliedVehLookHash = 0;
                SyncPeerVehicleLookUnlocked(base, peer);
                char bindBuf[240];
                std::snprintf(
                    bindBuf,
                    sizeof(bindBuf),
                    "[peer-veh] Bound vehicle for %s (shared=%d, peerSeat=%d, localSeat=%d, model=0x%llX, netId=0x%08X)",
                    peer.displayName.c_str(),
                    isShared ? 1 : 0,
                    peer.seat,
                    localNativeSeat,
                    static_cast<unsigned long long>(peer.vehModel),
                    peer.vehNetId);
                pendingLogs_.push_back(bindBuf);
                scarlett::trace::GlobalSyncTrace().Emit(
                    "peer_veh", "bind_shared", peer.id, peer.vehModel, peer.vehNetId,
                    peer.targetX, peer.targetY, peer.targetZ, bindBuf);
            }
        }

        if (!peer.vehicle.IsValid()) {
            // Poll in-flight vehicle task BEFORE pedTaskTypeId < 0 / range gates so completions on
            // non-matching script frames are never missed (fixes duplicate queued vehicles).
            if (peer.vehSpawnTask != 0) {
                scarlett::abi::NativeHandle ent{};
                uint8_t state = 0;
                if (scarlett::abi::ReadCompletedPedTask(base, peer.vehSpawnTask, ent, state) && ent.IsValid()) {
                    if (ent != localVehicle &&
                        ent != localPed &&
                        !ContainsHandle(excludedHandles, ent) &&
                        !IsVehicleOwnedUnlocked(ent, peer.id) &&
                        !IsHandleOwnedUnlocked(ent, peer.id) &&
                        scarlett::abi::DoesEntityExist(base, ent)) {
                        if (ValidateSpawnedVehicleCandidateUnlocked(base, ent, peer, nowMs)) {
                            CompleteVehicleSpawnUnlocked(base, peer, ent, "Task<Vehicle>");
                        }
                    } else {
                        peer.vehSpawnTask = 0;
                        peer.vehSpawnQueued = false;
                        peer.nextRetryMs = nowMs + 350;
                    }
                } else if (state == 6 || state == 7) {
                    AbandonVehSpawnTaskUnlocked(peer, nowMs);
                    peer.nextRetryMs = nowMs + 2000;
                    pendingLogs_.push_back("Remote vehicle spawn failed for " + peer.displayName + " (retrying)");
                    return true;
                } else if (nowMs >= peer.vehSpawnMs && (nowMs - peer.vehSpawnMs) >= 1500) {
                    scarlett::abi::NativeHandle nearbyVeh = scarlett::abi::GetClosestVehicle(
                        base, peer.vehSpawnX, peer.vehSpawnY, peer.vehSpawnZ, 12.0f, peer.vehModel, 71);
                    if (!nearbyVeh.IsValid()) {
                        nearbyVeh = scarlett::abi::GetClosestVehicle(
                            base, peer.targetX, peer.targetY, peer.targetZ, 12.0f, peer.vehModel, 71);
                    }
                    if (nearbyVeh.IsValid() &&
                        nearbyVeh != localVehicle &&
                        nearbyVeh != localPed &&
                        !ContainsHandle(excludedHandles, nearbyVeh) &&
                        !IsVehicleOwnedUnlocked(nearbyVeh, peer.id) &&
                        !IsHandleOwnedUnlocked(nearbyVeh, peer.id) &&
                        scarlett::abi::DoesEntityExist(base, nearbyVeh) &&
                        scarlett::abi::IsModelAVehicle64(base, peer.vehModel) &&
                        scarlett::abi::GetEntityModel(base, nearbyVeh) == peer.vehModel) {
                        scarlett::abi::NativeHandle curDrv = scarlett::abi::GetPedInVehicleSeat(base, nearbyVeh, -1);
                        if (!curDrv.IsValid() || !IsHandleOwnedUnlocked(curDrv, peer.id)) {
                            AbandonVehSpawnTaskUnlocked(peer, nowMs);
                            CompleteVehicleSpawnUnlocked(base, peer, nearbyVeh, "GetClosestVehicle");
                        }
                    }
                }

                if (!peer.vehicle.IsValid()) {
                    if (peer.vehSpawnTask != 0 && nowMs >= peer.vehSpawnMs && (nowMs - peer.vehSpawnMs) > 12000ULL) {
                        AbandonVehSpawnTaskUnlocked(peer, nowMs);
                        peer.nextRetryMs = nowMs + 2000;
                        pendingLogs_.push_back("Remote vehicle spawn timeout for " + peer.displayName + " (retrying)");
                    }
                    return true;
                }
            }

            if (!peer.vehicle.IsValid()) {
                float dx = peer.targetX - localPos.x;
                float dy = peer.targetY - localPos.y;
                float dist2d = std::sqrt(dx * dx + dy * dy);
                if (!allowNewSpawns || HasInFlightSpawnTaskUnlocked() ||
                    dist2d > kSpawnRangeMeters || pedTaskTypeId < 0) {
                    return true;
                }
                scarlett::abi::NativeHandle adopted{};
                uint32_t adoptedAmbId = 0;
                if (adoptAmbientFn_ &&
                    adoptAmbientFn_(base, peer.vehModel, peer.targetX, peer.targetY, peer.targetZ, adopted, adoptedAmbId) &&
                    adopted.IsValid()) {
                    (void)adoptedAmbId;
                    CompleteVehicleSpawnUnlocked(base, peer, adopted, "AmbientAdopt");
                    ApplyVehicleSeatingAndProtectionUnlocked(base, nowMs, peer, localPed, localVehicle, localNativeSeat);
                    return true;
                }
                return TryQueueVehicleSpawnUnlocked(base, nowMs, pedTaskTypeId, peer);
            }
        }

        MoveRiderUnlocked(base, peer, localPed, localVehicle, localNativeSeat);
        ApplyVehicleSeatingAndProtectionUnlocked(base, nowMs, peer, localPed, localVehicle, localNativeSeat);
        SyncPeerVehicleLookUnlocked(base, peer);
        return true;
    }

    bool IsVehicleOwnedUnlocked(scarlett::abi::NativeHandle veh, const std::string& excludeId) const {
        if (!veh.IsValid()) return false;
        for (const auto& kv : peers_) {
            if (kv.first != excludeId && kv.second.vehicle.IsValid() && kv.second.vehicle == veh) {
                return true;
            }
        }
        return false;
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
    static constexpr uint64_t kProtagonistLuciaModel = 0xCBBE9E407F67D2CCULL;

    static bool IsProtagonistOrLocal(uint64_t m, uint64_t localModel64) {
        return m == 0 || m == localModel64 || m == kProtagonistJasonModel || m == kProtagonistLuciaModel;
    }

    static uint64_t PickVerifiedHumanFallback(
        uintptr_t base,
        const std::string& peerId,
        uint64_t localModel64,
        bool avoidProtagonist) {
        uint64_t h = 1469598103934665603ULL;
        for (unsigned char c : peerId) {
            h ^= c;
            h *= 1099511628211ULL;
        }
        size_t startIdx = static_cast<size_t>(h % 3ULL);
        for (size_t i = 0; i < 3; ++i) {
            uint64_t m = scarlett::abi::kPeopleOfTheStreet[(startIdx + i) % 3];
            if ((!avoidProtagonist || !IsProtagonistOrLocal(m, localModel64)) &&
                scarlett::abi::IsModelInCdImage64(base, m)) {
                return m;
            }
        }
        for (uint64_t m : scarlett::abi::kPeopleOfTheStreet) {
            if (scarlett::abi::IsModelInCdImage64(base, m)) {
                return m;
            }
        }
        return 0;
    }

    void EnsureRemoteRelationshipGroup(uintptr_t base, scarlett::abi::NativeHandle localPed) {
        if (remoteRelGroup_ == 0) {
            uint32_t wantHash = scarlett::abi::JoaatLower("SCARLETT_REMOTE_PEERS");
            uint32_t outGrp = 0;
            scarlett::abi::AddRelationshipGroup(base, wantHash, outGrp);
            remoteRelGroup_ = (outGrp != 0) ? outGrp : wantHash;
        }
        if (remoteRelGroup_ != 0 && localPed.IsValid()) {
            uint32_t playerGrp = scarlett::abi::GetPedRelationshipGroupHash(base, localPed);
            if (playerGrp != 0) {
                scarlett::abi::SetRelationshipBetweenGroups(base, 3, playerGrp, remoteRelGroup_);
                scarlett::abi::SetRelationshipBetweenGroups(base, 3, remoteRelGroup_, playerGrp);
            }
        }
    }

    void ResetDamageProbe(
        uintptr_t base,
        scarlett::abi::NativeHandle ped,
        RemotePeer& peer,
        ULONGLONG nowMs,
        bool markSpawned) {
        scarlett::abi::SetPedMaxHealth(base, ped, kDamageProbeHealth);
        scarlett::abi::SetEntityHealth(base, ped, kDamageProbeHealth);
        int32_t actual = scarlett::abi::GetEntityHealth(base, ped);
        peer.probeBaselineHp = (actual > 1) ? actual : 200;
        peer.lastObservedHp = peer.probeBaselineHp;
        scarlett::abi::ClearEntityLastDamageEntity(base, ped);
        if (markSpawned) {
            peer.spawnedAtMs = nowMs;
        }
    }

    void TryQueuePedSpawnUnlocked(
        uintptr_t base,
        const scarlett::abi::Vec3& localPos,
        uint64_t fallbackPedModel64,
        ULONGLONG nowMs,
        int32_t pedTaskTypeId,
        RemotePeer& peer,
        bool emitDiagLogs) {
        auto logThrottled = [&](const char* msg) {
            if (emitDiagLogs && scarlett::abi::ElapsedMs(nowMs, peer.lastDiagLogMs) >= 4000ULL) {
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

        bool isBot = AnyBody(peer);
        uint64_t reqModel = 0;
        if (!isBot) {
            if (peer.requestedModel64 != 0 && scarlett::abi::IsModelInCdImage64(base, peer.requestedModel64)) {
                reqModel = peer.requestedModel64;
            }
            else if (peer.requestedModel64 != 0 && !peer.loggedPedModelInvalid) {
                peer.loggedPedModelInvalid = true;
                char invalidBuf[192];
                std::snprintf(
                    invalidBuf,
                    sizeof(invalidBuf),
                    "[peer-model] %s requested ped model 0x%llX is not in CD image; using fallback",
                    peer.displayName.c_str(),
                    static_cast<unsigned long long>(peer.requestedModel64));
                pendingLogs_.push_back(invalidBuf);
                scarlett::trace::GlobalSyncTrace().Emit(
                    "peer_ped", "model_invalid", peer.id, peer.requestedModel64, 0U,
                    peer.targetX, peer.targetY, peer.targetZ, invalidBuf);
            }
        } else {
            reqModel = IsProtagonistOrLocal(peer.requestedModel64, fallbackPedModel64)
                ? 0ULL
                : peer.requestedModel64;
        }

        if (reqModel == 0 && (peer.activeModel64 == 0 || (isBot && IsProtagonistOrLocal(peer.activeModel64, fallbackPedModel64)))) {
            uint64_t verifiedFb = PickVerifiedHumanFallback(base, peer.id, fallbackPedModel64, isBot);
            if (verifiedFb != 0) {
                peer.activeModel64 = verifiedFb;
                char fBuf[224];
                std::snprintf(
                    fBuf,
                    sizeof(fBuf),
                    "Selected verified human model 0x%llX for %s",
                    static_cast<unsigned long long>(verifiedFb),
                    peer.displayName.c_str());
                pendingLogs_.push_back(fBuf);
                scarlett::trace::GlobalSyncTrace().Emit(
                    "peer_ped", "model_fallback", peer.id, verifiedFb, 0U,
                    peer.targetX, peer.targetY, peer.targetZ, fBuf);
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

        if (!room::TheRoom().ForPerson(room::For::Player)) { logThrottled(("Peer " + peer.id + " waiting: the game has no room for more people").c_str()); return; }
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
        peer.pedSpawnPeakState = 0;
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
    }

    void BindSpawnedPed(
        uintptr_t base,
        scarlett::abi::NativeHandle localPed,
        scarlett::abi::NativeHandle candidate,
        const char* viaMethod,
        uint64_t localModel64,
        ULONGLONG nowMs,
        RemotePeer& peer) {
        if (!ValidateSpawnedPedCandidateUnlocked(base, candidate, peer, nowMs)) {
            return;
        }
        int32_t maxHp = scarlett::abi::GetPedMaxHealth(base, candidate);
        uint64_t actualModel = scarlett::abi::GetEntityModel(base, candidate);
        bool isBot = AnyBody(peer);
        bool nonHuman = (peer.requestedModel64 == 0 && maxHp > 0 && maxHp < 100);
        uint64_t verifiedFb = PickVerifiedHumanFallback(base, peer.id, localModel64, true);
        bool clonedSelf = isBot &&
            (IsProtagonistOrLocal(actualModel, localModel64) || IsProtagonistOrLocal(peer.activeModel64, localModel64)) &&
            (verifiedFb != 0);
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
            scarlett::trace::GlobalSyncTrace().Emit(
                "peer_ped", "model_reject", peer.id,
                actualModel != 0 ? actualModel : peer.activeModel64, 0U,
                peer.targetX, peer.targetY, peer.targetZ, rejBuf);
            scarlett::abi::SafeDeletePed(base, candidate);
            peer.activeModel64 = verifiedFb;
            peer.avoidSampling = true;
            peer.asyncTaskPtr = 0;
            peer.stage = SpawnStage::Idle;
            peer.nextRetryMs = nowMs + 300;
            return;
        }

        EnsureRemoteRelationshipGroup(base, localPed);
        scarlett::abi::SetEntityAsMissionEntity(base, candidate, true, true);
        scarlett::abi::SetEntityInvincible(base, candidate, false);
        scarlett::abi::SetEntityCanBeDamaged(base, candidate, true);
        scarlett::abi::SetBlockingOfNonTemporaryEvents(base, candidate, true);
        scarlett::abi::ClearPedTasksImmediately(base, candidate);
        scarlett::abi::SetEntityVelocity(base, candidate, 0.0f, 0.0f, 0.0f);
        scarlett::abi::SetPedFleeAttributes(base, candidate, 0, false);
        scarlett::abi::SetPedDiesWhenInjured(base, candidate, false);
        if (remoteRelGroup_ != 0) {
            scarlett::abi::SetPedRelationshipGroupHash(base, candidate, remoteRelGroup_);
        }
        scarlett::abi::SetEntityHeading(base, candidate, peer.targetHeadingRad);

        peer.cachedMaxHealth = (maxHp > 0 && maxHp <= 400) ? maxHp : 200;
        ResetDamageProbe(base, candidate, peer, nowMs, true);
        peer.appliedInvincible = false;
        peer.hasSmoothFoot = false;
        peer.gaitTaskActive = false;
        peer.footTaskMode = FootTaskMode::Idle;
        peer.gaitTier = 0;
        peer.settleIssued = false;
        peer.idleSinceMs = 0;
        peer.footFarSinceMs = 0;
        peer.footFastSinceMs = 0;
        peer.needsImmediateTaskClear = false;
        peer.lastRunawayStopMs = 0;
        peer.lastModelChangeMs = nowMs;
        peer.ped = candidate;
        peer.asyncTaskPtr = 0;
        peer.pedSpawnPeakState = 0;
        peer.stage = SpawnStage::Active;
        peer.pendingOutfitQueue.clear();
        peer.appliedOutfitSet.clear();
        peer.loggedOutfitApply = false;
        peer.loggedOutfitIgnored = false;
        SetWornUnlocked(peer);
        {
            auto itOut = cachedOutfits_.find(peer.id);
            if (itOut != cachedOutfits_.end()) {
                for (uint32_t oh : itOut->second) {
                    peer.pendingOutfitQueue.push_back(oh);
                }
            }
        }
        peer.lastTaskMs = 0;
        peer.w2sDiagCount = 0;
        peer.lastW2sDiagMs = 0;
        peer.loggedW2sOk = false;
        peer.lastTaskTargetX = 0.0f;
        peer.lastTaskTargetY = 0.0f;
        peer.lastTaskTargetZ = 0.0f;
        AddBlipUnlocked(base, peer, candidate);

        char spawnBuf[280];
        std::snprintf(
            spawnBuf,
            sizeof(spawnBuf),
            "Spawned 3D ped for %s (via %s, handle=0x%llX:0x%llX, model=0x%llX, probeHp=%d (req=%d), realMax=%d, blip=%d)",
            peer.displayName.c_str(),
            viaMethod,
            static_cast<unsigned long long>(candidate.lo),
            static_cast<unsigned long long>(candidate.hi),
            static_cast<unsigned long long>(peer.activeModel64),
            peer.probeBaselineHp,
            kDamageProbeHealth,
            peer.cachedMaxHealth,
            peer.blipHandle);
        pendingLogs_.push_back(spawnBuf);
        scarlett::trace::GlobalSyncTrace().Emit(
            "peer_ped", "spawn", peer.id, peer.activeModel64, 0U,
            peer.targetX, peer.targetY, peer.targetZ, spawnBuf);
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
        bool pvpAllowed,
        scarlett::abi::NativeHandle localVehicle,
        uint32_t localVehNetId,
        uint32_t localWeaponHash,
        bool localShootingOrRecentFire,
        int32_t localNativeSeat,
        bool allowNewSpawns,
        const std::vector<scarlett::abi::NativeHandle>& excludedHandles) {
        const FootTaskMode previousFootMode = peer.footTaskMode;
        if (peer.stage == SpawnStage::Idle) {
            if (allowNewSpawns && !HasInFlightSpawnTaskUnlocked()) {
                TryQueuePedSpawnUnlocked(base, localPos, fallbackPedModel64, nowMs, pedTaskTypeId, peer, true);
            }
            return;
        }

        if (peer.stage == SpawnStage::WaitingSpawn) {
            scarlett::abi::NativeHandle candidate{};
            uint8_t taskState = 0;
            if (scarlett::abi::ReadCompletedPedTask(base, peer.asyncTaskPtr, candidate, taskState)) {
                if (candidate.IsValid() &&
                    candidate != localPed &&
                    candidate != localVehicle &&
                    !ContainsHandle(excludedHandles, candidate) &&
                    !IsHandleOwnedUnlocked(candidate, peer.id) &&
                    !IsVehicleOwnedUnlocked(candidate, peer.id) &&
                    scarlett::abi::DoesEntityExist(base, candidate)) {
                    if (ValidateSpawnedPedCandidateUnlocked(base, candidate, peer, nowMs)) {
                        BindSpawnedPed(base, localPed, candidate, "Task<Ped>", fallbackPedModel64, nowMs, peer);
                    }
                } else {
                    peer.asyncTaskPtr = 0;
                    peer.stage = SpawnStage::Idle;
                    peer.nextRetryMs = nowMs + 350;
                }
                return;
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

            if (scarlett::abi::ElapsedMs(nowMs, peer.spawnReqMs) >= 1500ULL) {
                scarlett::abi::NativeHandle fb{};
                bool ok = scarlett::abi::GetClosestPed(base, peer.spawnX, peer.spawnY, peer.spawnZ, 6.0f, fb);
                if (!ok) {
                    ok = scarlett::abi::GetClosestPed(base, peer.targetX, peer.targetY, peer.targetZ, 6.0f, fb);
                }
                if (ok &&
                    fb.IsValid() &&
                    fb != localPed &&
                    fb != localVehicle &&
                    !ContainsHandle(excludedHandles, fb) &&
                    !IsHandleOwnedUnlocked(fb, peer.id) &&
                    !IsVehicleOwnedUnlocked(fb, peer.id) &&
                    scarlett::abi::IsModelAPed64(base, peer.activeModel64) &&
                    scarlett::abi::GetEntityModel(base, fb) == peer.activeModel64) {
                    AbandonPedSpawnTaskUnlocked(peer, nowMs);
                    BindSpawnedPed(base, localPed, fb, "GetClosestPed", fallbackPedModel64, nowMs, peer);
                    return;
                }
            }

            if (scarlett::abi::ElapsedMs(nowMs, peer.spawnReqMs) > 2800ULL) {
                char toBuf[192];
                std::snprintf(
                    toBuf,
                    sizeof(toBuf),
                    "3D ped spawn timeout for %s (taskState=%u, peak=%u, retrying)",
                    peer.displayName.c_str(),
                    static_cast<unsigned int>(taskState),
                    static_cast<unsigned int>(peer.pedSpawnPeakState));
                pendingLogs_.push_back(toBuf);
                AbandonPedSpawnTaskUnlocked(peer, nowMs);
                peer.pedSpawnPeakState = 0;
                peer.stage = SpawnStage::Idle;
                peer.nextRetryMs = nowMs + 350;
            }
            return;
        }

        if (peer.stage == SpawnStage::DeadRespawnWait) {
            if (!peer.ped.IsValid() || !scarlett::abi::DoesEntityExist(base, peer.ped)) {
                if (peer.blipHandle != 0) {
                    scarlett::abi::RemoveBlip(base, peer.blipHandle);
                }
                peer.ped = scarlett::abi::NativeHandle{};
                peer.stage = SpawnStage::Idle;
                peer.nextRetryMs = nowMs + 500;
                return;
            }
            if (peer.syncedHealth > 0) {
                scarlett::abi::ResurrectPed(base, peer.ped);
                ResetDamageProbe(base, peer.ped, peer, nowMs, true);
                scarlett::abi::SetEntityCanBeDamaged(base, peer.ped, pvpAllowed || fullSync_.load(std::memory_order_relaxed));
                scarlett::abi::ClearPedTasksImmediately(base, peer.ped);
                peer.hasSmoothFoot = false;
                peer.gaitTaskActive = false;
                peer.footTaskMode = FootTaskMode::Idle;
                peer.gaitTier = 0;
                peer.settleIssued = false;
                peer.idleSinceMs = 0;
                peer.deadSinceMs = 0;
                peer.stage = SpawnStage::Active;
                pendingLogs_.push_back("Remote peer respawned/revived (authoritative HP > 0): " + peer.displayName);
                return;
            }
            // It stays there until its player gets up or leaves. Taking it away after a while made another one, which fell again.
            scarlett::abi::SetEntityHealth(base, peer.ped, 0);
            return;
        }

        // SpawnStage::Active
        if (!scarlett::abi::DoesEntityExist(base, peer.ped)) {
            char lostBuf[192];
            std::snprintf(
                lostBuf,
                sizeof(lostBuf),
                "Remote peer entity lost for %s (handle=0x%llX:0x%llX); scheduling respawn",
                peer.displayName.c_str(),
                static_cast<unsigned long long>(peer.ped.lo),
                static_cast<unsigned long long>(peer.ped.hi));
            pendingLogs_.push_back(lostBuf);
            scarlett::trace::GlobalSyncTrace().Emit(
                "peer_ped", "entity_lost", peer.id, peer.activeModel64, peer.vehNetId,
                peer.targetX, peer.targetY, peer.targetZ, lostBuf);
            if (peer.blipHandle != 0) {
                scarlett::abi::RemoveBlip(base, peer.blipHandle);
            }
            DetachPedAndReleaseVehicleUnlocked(base, peer, localVehicle, nowMs, true);
            peer.ped = scarlett::abi::NativeHandle{};
            peer.hand.Forget();
            peer.stage = SpawnStage::Idle;
            peer.nextRetryMs = nowMs + 1000;
            return;
        }

        // Only enter DeadRespawnWait when the remote victim authoritatively reports syncedHealth <= 0.
        if (peer.syncedHealth <= 0) {
            DetachPedAndReleaseVehicleUnlocked(base, peer, localVehicle, nowMs, true);
            scarlett::abi::SetEntityHealth(base, peer.ped, 0);
            peer.stage = SpawnStage::DeadRespawnWait;
            peer.deadSinceMs = nowMs;
            peer.lastObservedHp = 0;
            pendingLogs_.push_back("Remote peer downed (authoritative syncedHealth<=0): " + peer.displayName);
            peer.hand.Forget();
            return;
        }

        const bool fullSync = fullSync_.load(std::memory_order_relaxed);
        const bool wantInvincible = !pvpAllowed && !fullSync;
        if (peer.appliedInvincible != wantInvincible) {
            scarlett::abi::SetEntityInvincible(base, peer.ped, wantInvincible);
            scarlett::abi::SetEntityCanBeDamaged(base, peer.ped, !wantInvincible);
            peer.appliedInvincible = wantInvincible;
        }

        // Live character morph sync: allow real players to mirror Jason/Lucia/custom models directly.
        bool isBot = AnyBody(peer);
        bool canSyncModel = (!isBot || !IsProtagonistOrLocal(peer.requestedModel64, fallbackPedModel64));
        const bool again = std::exchange(peer.again, false);
        const bool another = peer.requestedModel64 != 0 &&
            peer.requestedModel64 != peer.activeModel64 &&
            canSyncModel &&
            (scarlett::abi::ElapsedMs(nowMs, peer.lastModelChangeMs) >= 2500ULL) &&
            scarlett::abi::IsModelInCdImage64(base, peer.requestedModel64);
        if (again || another) {
            if (peer.blipHandle != 0) scarlett::abi::RemoveBlip(base, peer.blipHandle);
            DetachPedAndReleaseVehicleUnlocked(base, peer, localVehicle, nowMs, true);
            scarlett::abi::SafeDeletePed(base, peer.ped);
            peer.hand.Forget();
            const uint64_t oldModel = peer.activeModel64;
            if (another) peer.activeModel64 = peer.requestedModel64;
            peer.lastModelChangeMs = nowMs;
            peer.stage = SpawnStage::Idle;
            peer.nextRetryMs = nowMs + 100;
            char morphBuf[192];
            std::snprintf(
                morphBuf,
                sizeof(morphBuf),
                "[peer-model] %s morph 0x%llX -> 0x%llX",
                peer.displayName.c_str(),
                static_cast<unsigned long long>(oldModel),
                static_cast<unsigned long long>(peer.activeModel64));
            pendingLogs_.push_back(morphBuf);
            scarlett::trace::GlobalSyncTrace().Emit(
                "peer_ped", "morph", peer.id, peer.activeModel64, peer.vehNetId,
                peer.targetX, peer.targetY, peer.targetZ, morphBuf);
            return;
        }

        int32_t hp = scarlett::abi::GetEntityHealth(base, peer.ped);
        if (scarlett::abi::IsPedDeadOrDying(base, peer.ped) || hp <= 0) {
            scarlett::abi::ResurrectPed(base, peer.ped);
            ResetDamageProbe(base, peer.ped, peer, nowMs, false);
            hp = peer.probeBaselineHp;
            peer.foot.Reset();  // it does not remember where it was going
        }

        // Combat damage probe: only report real damage attributable to the local player (post-spawn grace).
        scarlett::abi::Vec3 pedCheckPos = scarlett::abi::GetEntityCoords(base, peer.ped, true);
        float cdx = pedCheckPos.x - localPos.x;
        float cdy = pedCheckPos.y - localPos.y;
        float cdz = pedCheckPos.z - localPos.z;
        float combatDist = std::sqrt(cdx * cdx + cdy * cdy + cdz * cdz);
        const bool postSpawnReady = scarlett::abi::ElapsedMs(nowMs, peer.spawnedAtMs) >= 800ULL;
        bool damagedByLocal = scarlett::abi::HasEntityBeenDamagedByEntity(base, peer.ped, localPed, true, true);
        if (!damagedByLocal && localVehicle.IsValid()) {
            damagedByLocal = scarlett::abi::HasEntityBeenDamagedByEntity(base, peer.ped, localVehicle, true, true);
        }
        bool localMelee = scarlett::abi::IsPedInMeleeCombat(base, localPed);

        if (pvpAllowed && postSpawnReady && peer.probeBaselineHp > 1 && hp > 0 && hp < peer.lastObservedHp && combatDist <= 250.0f) {
            int32_t rawDelta = peer.lastObservedHp - hp;
            bool validCause = damagedByLocal || localShootingOrRecentFire || (localMelee && combatDist <= 3.5f);
            if (validCause && rawDelta > 0 && scarlett::abi::ElapsedMs(nowMs, peer.lastHitSentMs) >= 65ULL) {
                bool isFirearm = localShootingOrRecentFire &&
                    localWeaponHash != 0 &&
                    localWeaponHash != 0xA2719263U &&
                    localWeaponHash != 0x5595784FU;
                // A grenade explodes a while after it left the hand.
                const bool byBlast = damagedByLocal && blastMs_ != 0 && scarlett::abi::ElapsedMs(nowMs, blastMs_) < 1500ULL &&
                    live::Apart(blastAt_, pedCheckPos.x, pedCheckPos.y, pedCheckPos.z) < 20.0;
                int32_t maxCap = isFirearm || byBlast ? 150 : 35;
                int32_t dmg = (std::max)(1, (std::min)(maxCap, rawDelta));
                pendingHits_.push_back(PeerHitOut{peer.id, localWeaponHash, dmg, byBlast ? scarlett::abi::kNoBone : scarlett::abi::GetPedLastDamageBone(base, peer.ped)});
                peer.lastHitSentMs = nowMs;
            }
            ResetDamageProbe(base, peer.ped, peer, nowMs, false);
        } else if (hp != peer.probeBaselineHp) {
            ResetDamageProbe(base, peer.ped, peer, nowMs, false);
        } else {
            peer.lastObservedHp = hp;
        }

        if (peer.hold != live::Hold::Body) {
            ApplyPeerWeapon(base, pedTaskTypeId, nowMs, peer);
            if (!fullSync || !WearLikePlayer(base, nowMs, peer, pendingLogs_)) ApplyPeerOutfit(base, nowMs, peer, pendingLogs_);
        }
        ProcessPendingShots(base, nowMs, peer, localPos, fullSync);

        if (peer.seat >= 0 && peer.vehModel != 0) {
            peer.hasSmoothFoot = false;
            peer.gaitTaskActive = false;
            peer.footTaskMode = FootTaskMode::Idle;
            peer.gaitTier = 0;
            peer.settleIssued = false;
            peer.idleSinceMs = 0;
            if (EnsurePeerVehicleSpawnedAndSeated(
                    base, localPos, nowMs, pedTaskTypeId, peer, localPed, localVehicle, localVehNetId, localNativeSeat,
                    allowNewSpawns, excludedHandles)) {
                return;
            }
        }

        if (peer.boards) return;
        if (peer.vehicle.IsValid() || peer.vehSpawnTask != 0 || scarlett::abi::IsPedInAnyVehicle(base, peer.ped)) {
            DetachPedAndReleaseVehicleUnlocked(base, peer, localVehicle, nowMs, true);
        }
        if (peer.hold != live::Hold::None && peer.hold != live::Hold::Place) return;

        auto isFirearm = [](uint32_t w) {
            return w != 0 && w != 0xA2719263U && w != 0x5595784FU;
        };
        // Whoever holds a bat says that it aims too, and the order to aim is only for guns. A launcher is not one for the game
        // either: the copy of whoever fires a rocket must not fire another one.
        const bool armed = isFirearm(peer.weaponHash) && scarlett::game::IsWeaponAGun(base, peer.weaponHash) &&
                           scarlett::abi::HasPedGotWeapon(base, peer.ped, peer.weaponHash);
        const bool wantAim = armed && peer.isAiming;
        const bool wantShoot = armed && (peer.isShooting || (peer.shotSeenMs != 0 && scarlett::abi::ElapsedMs(nowMs, peer.shotSeenMs) < 120ULL));
        if (wantAim || wantShoot) {
            peer.lastAimActiveMs = nowMs;
        }
        const bool holdAim = armed &&
                             (wantAim || wantShoot ||
                              (peer.lastAimActiveMs != 0 &&
                               scarlett::abi::ElapsedMs(nowMs, peer.lastAimActiveMs) < 280ULL));

        auto logFirstAimOnce = [&](int modeId) {
            if (!peer.loggedFirstAim) {
                peer.loggedFirstAim = true;
                char aimLog[160];
                std::snprintf(aimLog, sizeof(aimLog),
                    "Remote peer %s first aim/shoot task (weapon=0x%08X, mode=%d)",
                    peer.displayName.c_str(), peer.weaponHash, modeId);
                pendingLogs_.push_back(aimLog);
            }
        };

        // Whether the game really fires the weapon of a copy is only seen in the game.
        if (peer.footTaskMode == FootTaskMode::ShootStand) {
            if (scarlett::abi::IsPedShooting(base, peer.ped)) ++peer.fireFrames;
            if (!wantShoot && peer.firesTold < 12) {
                ++peer.firesTold;
                char text[160];
                std::snprintf(text, sizeof(text), "[peer-weapon] %s fired standing: orders=%d, had to aim first=%d, frames shooting=%d",
                    peer.displayName.c_str(), peer.fireOrders, peer.fireLate, peer.fireFrames);
                pendingLogs_.push_back(text);
                peer.fireOrders = peer.fireLate = peer.fireFrames = 0;
            }
        }

        scarlett::abi::Vec3 aimPt{};
        if (peer.hasAimTarget && IsFinite3(peer.aimX, peer.aimY, peer.aimZ)) {
            aimPt = scarlett::abi::Vec3{peer.aimX, peer.aimY, peer.aimZ, 0.0f};
        } else {
            aimPt = scarlett::abi::Vec3{
                peer.targetX - std::sin(peer.targetHeadingRad) * 40.0f,
                peer.targetY + std::cos(peer.targetHeadingRad) * 40.0f,
                peer.targetZ + 0.35f,
                0.0f};
        }

        scarlett::abi::Vec3 curFoot = scarlett::abi::GetEntityCoords(base, peer.ped, true);
        float err2d = std::hypot(peer.targetX - curFoot.x, peer.targetY - curFoot.y);
        const bool stalePkt = (peer.lastPacketMs != 0 && scarlett::abi::ElapsedMs(nowMs, peer.lastPacketMs) >= 350ULL);
        // On top of a vehicle it aims where it stands: the vehicle takes it.
        const bool carried = peer.hold == live::Hold::Place;
        float speed2d = stalePkt || carried ? 0.0f : std::hypot(peer.packetVelX, peer.packetVelY);
        float aimShift = std::hypot(aimPt.x - peer.lastAimX, std::hypot(aimPt.y - peer.lastAimY, aimPt.z - peer.lastAimZ));
        // How much it turns is what is seen: a metre is a lot beside the player and nothing at the end of the street.
        const float aimAway = (std::max)(1.0f, std::hypot(aimPt.x - curFoot.x, std::hypot(aimPt.y - curFoot.y, aimPt.z - curFoot.z)));
        const float aimTurn = aimShift / aimAway;
        // It aims from where its player is, not from where it was when they began to aim.
        const bool aimApart = fullSync && !carried && speed2d < 0.25f && err2d > (peer.footTaskMode == FootTaskMode::AimMove ? 0.35f : 0.9f);
        if (!aimApart || !holdAim) peer.aimBack.Reset();
        const bool aimBack = aimApart && (!holdAim || !peer.aimBack.GaveUp(nowMs, err2d, peer.targetX, peer.targetY));

        if (!holdAim &&
            (peer.footTaskMode == FootTaskMode::AimStand ||
             peer.footTaskMode == FootTaskMode::ShootStand ||
             peer.footTaskMode == FootTaskMode::AimMove)) {
            scarlett::abi::ClearPedTasks(base, peer.ped, false);
            peer.foot.Reset();
            peer.footTaskMode = FootTaskMode::Idle;
            peer.gaitTaskActive = false;
            peer.settleIssued = false;
            peer.lastAimActiveMs = 0;
        }

        if (holdAim && (speed2d >= 0.25f || aimBack)) {
            float dirX = aimBack ? (peer.targetX - curFoot.x) / err2d : peer.packetVelX / speed2d;
            float dirY = aimBack ? (peer.targetY - curFoot.y) / err2d : peer.packetVelY / speed2d;
            float dot = dirX * peer.lastGaitDirX + dirY * peer.lastGaitDirY;
            // Each new order begins the step again, so they are few and the way is long. When its player stops there is another order.
            const ULONGLONG since = scarlett::abi::ElapsedMs(nowMs, peer.lastGaitTaskMs);
            float leadDist = aimBack ? 0.0f : fullSync ? (std::max)(4.0f, (std::min)(12.0f, speed2d * 4.0f)) : (std::max)(2.5f, (std::min)(8.0f, speed2d * 2.0f));
            scarlett::abi::Vec3 goal{
                peer.targetX + dirX * leadDist,
                peer.targetY + dirY * leadDist,
                peer.targetZ,
                0.0f};
            float blend = (speed2d > 2.4f) ? 2.0f : 1.0f;
            if (peer.footTaskMode != FootTaskMode::AimMove ||
                since >= (fullSync && !aimBack ? 2500ULL : 550ULL) ||
                (dot < 0.90f && (!fullSync || since >= 200ULL)) || (fullSync && blend != peer.aimBlend && since >= 300ULL) ||
                (fullSync ? (aimTurn > 0.35f && since >= 200ULL) || (aimTurn > 0.10f && since >= 500ULL) : aimShift > 3.5f)) {
                peer.aimBlend = blend;
                game::WalkAndAim(
                    base, peer.ped, goal, aimPt, blend, wantShoot, 0x5D60E4E0U);
                peer.footTaskMode = FootTaskMode::AimMove;
                peer.lastGaitTaskMs = nowMs;
                peer.lastGaitDirX = dirX;
                peer.lastGaitDirY = dirY;
                peer.lastAimX = aimPt.x;
                peer.lastAimY = aimPt.y;
                peer.lastAimZ = aimPt.z;
                peer.gaitTaskActive = true;
                peer.settleIssued = false;
                logFirstAimOnce(static_cast<int>(FootTaskMode::AimMove));
            }
        } else if (holdAim) {
            if (wantShoot) {
                if (peer.footTaskMode != FootTaskMode::ShootStand ||
                    scarlett::abi::ElapsedMs(nowMs, peer.lastAimTaskMs) >= 260ULL) {
                    const bool fired = game::FireAt(base, peer.ped, aimPt, 350, 0x5D60E4E0U);
                    ++(fired ? peer.fireOrders : peer.fireLate);
                    peer.footTaskMode = FootTaskMode::ShootStand;
                    peer.lastAimTaskMs = fired ? nowMs : nowMs - 140ULL;  // it was not aiming yet: soon again
                    peer.lastAimX = aimPt.x;
                    peer.lastAimY = aimPt.y;
                    peer.lastAimZ = aimPt.z;
                    peer.gaitTaskActive = true;
                    peer.settleIssued = false;
                    logFirstAimOnce(static_cast<int>(FootTaskMode::ShootStand));
                }
            } else if (peer.footTaskMode != FootTaskMode::AimStand ||
                       (scarlett::abi::ElapsedMs(nowMs, peer.lastAimTaskMs) >= 700ULL && !game::HoldsItUp(base, peer.ped)) ||
                       scarlett::abi::ElapsedMs(nowMs, peer.lastAimTaskMs) >= 3000ULL ||
                       ((fullSync ? aimTurn > 0.05f : aimShift > 0.75f) &&
                        scarlett::abi::ElapsedMs(nowMs, peer.lastAimTaskMs) >= 300ULL)) {
                game::AimAt(base, peer.ped, aimPt);
                peer.footTaskMode = FootTaskMode::AimStand;
                peer.lastAimTaskMs = nowMs;
                peer.lastAimX = aimPt.x;
                peer.lastAimY = aimPt.y;
                peer.lastAimZ = aimPt.z;
                peer.gaitTaskActive = true;
                peer.settleIssued = false;
                logFirstAimOnce(static_cast<int>(FootTaskMode::AimStand));
            }
        } else if (fullSync) {
            // WalkCopy() does the rest, in every frame.
        } else if (speed2d >= ((peer.footTaskMode == FootTaskMode::Move) ? 0.10f : 0.30f)) {
            int newTier = 1;
            if (peer.isSprinting || speed2d >= (peer.gaitTier == 3 ? 4.25f : 4.60f)) {
                newTier = 3;
            } else if (speed2d >= (peer.gaitTier == 2 ? 1.85f : 2.20f)) {
                newTier = 2;
            }
            float blend = (newTier == 3) ? 3.0f : ((newTier == 2) ? 2.0f : 1.0f);
            float dirX = peer.packetVelX / speed2d;
            float dirY = peer.packetVelY / speed2d;
            float dot = dirX * peer.lastGaitDirX + dirY * peer.lastGaitDirY;
            float leadDist = (std::max)(1.8f, (std::min)(6.5f, speed2d * 1.4f));
            scarlett::abi::Vec3 curVel = scarlett::abi::GetEntityVelocity(base, peer.ped);
            float ownSpeed = std::hypot(curVel.x, curVel.y);
            float behind = (peer.targetX - curFoot.x) * dirX + (peer.targetY - curFoot.y) * dirY;
            float miss = (speed2d - ownSpeed) / (std::max)(speed2d, 1.0f);
            float boost = (std::max)(0.0f, (std::min)(1.0f, miss + 0.25f * behind / (std::max)(speed2d, 1.0f)));
            scarlett::abi::SetPedMoveRateOverride(base, peer.ped, 1.0f + 0.15f * boost);
            if (peer.footTaskMode == FootTaskMode::Move) {
                scarlett::abi::SetPedDesiredMoveBlendRatio(base, peer.ped, blend);
            }
            if (peer.footTaskMode != FootTaskMode::Move ||
                newTier != peer.gaitTier ||
                scarlett::abi::ElapsedMs(nowMs, peer.lastGaitTaskMs) >= 450ULL ||
                dot < 0.92f) {
                scarlett::abi::TaskGoStraightToCoord(
                    base, peer.ped,
                    peer.targetX + dirX * leadDist,
                    peer.targetY + dirY * leadDist,
                    peer.targetZ,
                    blend, 1200, peer.targetHeadingRad, false);
                peer.footTaskMode = FootTaskMode::Move;
                peer.gaitTier = newTier;
                peer.lastGaitTaskMs = nowMs;
                peer.lastGaitDirX = dirX;
                peer.lastGaitDirY = dirY;
                peer.gaitTaskActive = true;
                peer.settleIssued = false;
            }
        } else if (peer.footTaskMode != FootTaskMode::Idle) {
            if (err2d > 0.35f && err2d <= 1.8f && !peer.settleIssued) {
                scarlett::abi::TaskGoStraightToCoord(
                    base, peer.ped,
                    peer.targetX, peer.targetY, peer.targetZ,
                    1.0f, 450, peer.targetHeadingRad, true);
                peer.settleIssued = true;
                peer.lastGaitTaskMs = nowMs;
            } else if (err2d <= 0.35f ||
                       (peer.settleIssued && scarlett::abi::ElapsedMs(nowMs, peer.lastGaitTaskMs) >= 450ULL) ||
                       (!peer.settleIssued && scarlett::abi::ElapsedMs(nowMs, peer.lastPacketMs) >= 150ULL)) {
                scarlett::abi::Vec3 curVel = scarlett::abi::GetEntityVelocity(base, peer.ped);
                if (std::hypot(curVel.x, curVel.y) > 0.6f) {
                    scarlett::abi::ClearPedTasksImmediately(base, peer.ped);
                } else {
                    scarlett::abi::ClearPedTasks(base, peer.ped, false);
                }
                scarlett::abi::SetEntityVelocity(base, peer.ped, 0.0f, 0.0f, curVel.z);
                peer.footTaskMode = FootTaskMode::Idle;
                peer.gaitTier = 0;
                peer.gaitTaskActive = false;
                peer.settleIssued = false;
            }
        } else {
            scarlett::abi::Vec3 curVel = scarlett::abi::GetEntityVelocity(base, peer.ped);
            float curSpd2d = std::hypot(curVel.x, curVel.y);
            if (curSpd2d > 0.35f &&
                peer.idleSinceMs != 0 &&
                scarlett::abi::ElapsedMs(nowMs, peer.idleSinceMs) >= 200ULL &&
                scarlett::abi::ElapsedMs(nowMs, peer.lastRunawayStopMs) >= 300ULL) {
                scarlett::abi::ClearPedTasksImmediately(base, peer.ped);
                scarlett::abi::SetEntityVelocity(base, peer.ped, 0.0f, 0.0f, curVel.z);
                peer.lastRunawayStopMs = nowMs;
                if (scarlett::abi::ElapsedMs(nowMs, peer.lastRunawayLogMs) >= 2000ULL) {
                    peer.lastRunawayLogMs = nowMs;
                    char stopBuf[192];
                    std::snprintf(stopBuf, sizeof(stopBuf),
                        "[peer-foot] runaway-stop %s curSpd=%.2f err=%.2f",
                        peer.displayName.c_str(), curSpd2d, err2d);
                    pendingLogs_.push_back(stopBuf);
                    scarlett::trace::GlobalSyncTrace().Emit(
                        "peer_foot", "runaway_stop", peer.id, peer.activeModel64, 0U,
                        curFoot.x, curFoot.y, curFoot.z, stopBuf);
                }
            }
        }
        if (peer.footTaskMode != previousFootMode) {
            char modeBuf[224];
            std::snprintf(
                modeBuf,
                sizeof(modeBuf),
                "[peer-foot] mode %s %d->%d speed=%.2f aim=%d shoot=%d armed=%d",
                peer.displayName.c_str(),
                static_cast<int>(previousFootMode),
                static_cast<int>(peer.footTaskMode),
                speed2d,
                peer.isAiming ? 1 : 0,
                peer.isShooting ? 1 : 0,
                armed ? 1 : 0);
            pendingLogs_.push_back(modeBuf);
            scarlett::trace::GlobalSyncTrace().Emit(
                "peer_foot", "mode", peer.id, peer.activeModel64, 0U,
                peer.targetX, peer.targetY, peer.targetZ, modeBuf);
        }
    }

    void UpdateCachedOutfitUnlocked(
        const std::string& peerId,
        uint64_t pedModel64,
        const std::vector<uint32_t>& items) {
        std::vector<uint32_t> cleanItems;
        cleanItems.reserve(items.size());
        for (uint32_t h : items) {
            if (h != 0U) cleanItems.push_back(h);
        }
        bool changed = false;
        if (!cleanItems.empty()) {
            auto itCache = cachedOutfits_.find(peerId);
            if (itCache == cachedOutfits_.end() || itCache->second != cleanItems) {
                cachedOutfits_[peerId] = cleanItems;
                changed = true;
            }
        }
        auto itPeer = peers_.find(peerId);
        if (itPeer == peers_.end()) return;
        if (pedModel64 != 0ULL && !AnyBody(itPeer->second)) {
            if (itPeer->second.requestedModel64 != pedModel64) {
                itPeer->second.loggedPedModelInvalid = false;
            }
            itPeer->second.requestedModel64 = pedModel64;
        }
        if (changed) {
            itPeer->second.appliedOutfitSet.clear();
            itPeer->second.pendingOutfitQueue.clear();
            itPeer->second.loggedOutfitApply = false;
            itPeer->second.loggedOutfitIgnored = false;
            itPeer->second.nextOutfitApplyMs = 0;
            for (uint32_t h : cleanItems) {
                itPeer->second.pendingOutfitQueue.push_back(h);
            }
        }
    }

    static uint64_t HashCustomItemsList(const std::vector<uint32_t>& items) noexcept {
        uint64_t h = 0xCBF29CE484222325ULL;
        for (uint32_t v : items) {
            h ^= static_cast<uint64_t>(v);
            h *= 0x100000001B3ULL;
        }
        return h == 0ULL ? 1ULL : h;
    }

    void SyncPeerVehicleLookUnlocked(uintptr_t base, RemotePeer& peer) {
        if (!base || !peer.vehicle.IsValid() || peer.vehNetId == 0) return;
        if (peer.vehicleIsShared && peer.seat != 0) return;
        auto it = cachedVehCustomByNetId_.find(peer.vehNetId);
        if (it != cachedVehCustomByNetId_.end() && !it->second.empty()) {
            uint64_t h = HashCustomItemsList(it->second);
            if (peer.appliedVehLookHash != h) {
                scarlett::abi::SyncVehicleCustomItems(base, peer.vehicle, it->second.data(), it->second.size());
                peer.appliedVehLookHash = h;
            }
            return;
        }
        auto itPreset = cachedVehPresetByNetId_.find(peer.vehNetId);
        if (itPreset != cachedVehPresetByNetId_.end() && itPreset->second != 0) {
            if (peer.appliedVehPreset != itPreset->second) {
                if (scarlett::abi::ApplyVehiclePreset(base, peer.vehicle, itPreset->second)) {
                    peer.appliedVehPreset = itPreset->second;
                }
            }
            if (peer.appliedVehPreset == itPreset->second) return;
        }
    }

    mutable std::mutex mu_;
    std::atomic<scarlett::backend::IGameBackend*> backend_{nullptr};
    AdoptAmbientVehFn adoptAmbientFn_;
    ResolveVehicleFn resolveVehicle_;
    EvictDupAmbientFn evictDupAmbientFn_;
    std::atomic<float> adaptiveExtrapMaxSec_{0.14f};
    std::atomic<bool> fullSync_{false};
    live::HandWeapon::Habits handHabits_;
    std::atomic<bool> catchUp_{true};
    scarlett::abi::Vec3 blastAt_{};   // the last explosion of this game
    ULONGLONG blastMs_ = 0;
    std::map<std::string, RemotePeer> peers_;
    std::map<std::string, ULONGLONG> departedUntilMs_;
    std::unordered_map<std::string, std::vector<uint32_t>> cachedOutfits_;
    struct Worn { uint64_t model = 0; std::vector<uint64_t> keys; };
    std::unordered_map<std::string, Worn> worn_;
    std::unordered_map<uint32_t, std::vector<uint32_t>> cachedVehCustomByNetId_;
    std::unordered_map<uint32_t, uint32_t> cachedVehPresetByNetId_;
    std::vector<std::string> pendingLogs_;
    std::vector<PeerEvent> pendingEvents_;
    std::vector<PeerHitOut> pendingHits_;
    std::vector<OrphanPedTask> orphanPedTasks_;
    std::vector<OrphanVehTask> orphanVehTasks_;
    std::vector<scarlett::abi::NativeHandle> pendingDeleteVehicles_;
    std::unordered_set<std::string> speakingIds_;
    mutable sight::NameSight sight_;
    std::atomic<bool> blipsWanted_{true};
    bool blipsShown_ = true;

    void AddBlipUnlocked(uintptr_t base, RemotePeer& peer, const scarlett::abi::NativeHandle& ped) {
        peer.blipHandle = 0;
        peer.blipIsCoord = false;
        if (!blipsShown_) return;
        // The blue dot of somebody that is on the same side, with the name in the legend of the map. If this game does not take it, the mark of always.
        for (const uint32_t style : {marks::kBase, scarlett::abi::kBlipStyleDebugPink}) {
            peer.blipHandle = scarlett::abi::BlipAddForEntity(base, style, ped);
            if (peer.blipHandle == 0) {
                peer.blipHandle = scarlett::abi::BlipAddForCoords(base, style, peer.targetX, peer.targetY, peer.targetZ);
                peer.blipIsCoord = (peer.blipHandle != 0);
            }
            if (peer.blipHandle == 0) continue;
            if (style == marks::kBase) game::AddBlipModifier(base, peer.blipHandle, marks::kDot);
            game::NameMark(base, peer.blipHandle, marks::Label(peer.displayName));
            return;
        }
    }
    uint32_t remoteRelGroup_ = 0;
    bool studioIsolated_ = false;
    scarlett::abi::NativeHandle prevLocalVehicle_{};
    scarlett::abi::NativeHandle recentLocalExitVeh_{};
    ULONGLONG localExitGraceUntilMs_ = 0;
};

}  // namespace scarlett::peers
