// SPDX-License-Identifier: Apache-2.0
// Server-authoritative entity adoption for SNET2 EntityRegistryV1.
// Network-thread entry points only enqueue; every RAGE native call happens in Tick().
#pragma once

#include "GameAbi.h"
#include "Snet2Protocol.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <functional>
#include <mutex>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace scarlett::entities {

using NativeHandle = scarlett::abi::NativeHandle;
using NetKind = scarlett::net::EntityKind;
using NetOrigin = scarlett::net::EntityOrigin;

constexpr ULONGLONG kSpawnPendingTimeoutMs = 5000ULL;
constexpr ULONGLONG kAmbientSpawnWindowMs = 1000ULL;
// Per-kind ambient request budgets. Vehicles and peds must never starve each other.
constexpr int kAmbientSpawnRequestsPerWindow = 3;
constexpr ULONGLONG kQuotaKindCooldownMs = 2500ULL;
constexpr ULONGLONG kQuotaHandleBackoffMs = 20000ULL;
constexpr ULONGLONG kRateLimitHandleBackoffMs = 3000ULL;
constexpr ULONGLONG kOwnerSnapshotIntervalAmbientMs = 100ULL;
constexpr ULONGLONG kOwnerSnapshotIntervalPlayerMs = 50ULL;
constexpr ULONGLONG kClaimRetryMs = 700ULL;
constexpr int kClaimMaxAttempts = 6;
constexpr ULONGLONG kCloneInterpDelayMs = 110ULL;
constexpr ULONGLONG kCloneMaxExtrapMs = 120ULL;
constexpr float kCloneStopSpeed = 0.15f;
constexpr float kCloneStopPosEps = 0.25f;
constexpr float kCloneStopAngleEpsDeg = 2.0f;
constexpr uint32_t kStateFlagEngineOn = 1u << 0;
constexpr uint32_t kStateFlagSirenOn = 1u << 1;

struct HandleKey {
    uint64_t lo = 0;
    uint64_t hi = 0;
    bool operator==(const HandleKey& o) const { return lo == o.lo && hi == o.hi; }
};

struct HandleKeyHash {
    size_t operator()(const HandleKey& k) const noexcept {
        uint64_t h = k.lo * 0x9E3779B97F4A7C15ULL;
        h ^= k.hi + 0x9E3779B97F4A7C15ULL + (h << 6) + (h >> 2);
        return static_cast<size_t>(h ^ (h >> 32));
    }
};

inline HandleKey MakeHandleKey(const NativeHandle& h) {
    return HandleKey{h.lo, h.hi};
}

// Stable diagnostics id for a 128-bit scrHandle. In this build the per-entity part of
// the second uint64 is hi >> 20 (e.g. 0x2002F6B2); low 16 bits such as BBB6/F81E are not
// unique. All maps still use the complete lo+hi HandleKey.
inline uint32_t HandleShortId(const NativeHandle& h) {
    return static_cast<uint32_t>(h.hi >> 20);
}

struct EntityInfo {
    uint32_t netId = 0;
    NetKind kind = NetKind::Vehicle;
    NetOrigin origin = NetOrigin::Ambient;
    uint32_t ownerEpoch = 0;
    std::string ownerPeerId;
    bool isOwner = false;
    bool created = false;
    bool hasHandle = false;
    bool inScope = false;
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
};

struct EntityOverlayLabel {
    uint32_t netId = 0;
    std::string label;
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
};

struct Diagnostics {
    bool active = false;
    bool areaHost = false;
    int areaHostEpoch = 0;
    uint32_t total = 0;
    uint32_t owners = 0;
    uint32_t clones = 0;
    uint32_t activeAmbient = 0;
    uint32_t activePlayer = 0;
    uint32_t activeScript = 0;
    uint32_t pendingSpawns = 0;
    uint32_t pendingClaims = 0;
    uint32_t snapshotsSentPerSec = 0;
    uint32_t snapshotsReceivedPerSec = 0;
    uint64_t permitGranted = 0;
    uint64_t permitQuota = 0;
    uint64_t permitRateLimit = 0;
    uint64_t permitNotSpawner = 0;
    uint64_t permitModel = 0;
    uint64_t permitScope = 0;
    uint64_t permitTimeout = 0;
    uint64_t permitOther = 0;
    uint64_t spawnRequests = 0;
    uint64_t ownerClaims = 0;
    uint64_t ownerTransfers = 0;
    uint64_t childTransfers = 0;
    uint64_t snapshotsDiscardedOwner = 0;
    uint64_t snapshotsDiscardedEpoch = 0;
    uint64_t snapshotsDiscardedSequence = 0;
    uint64_t snapshotsDiscardedOther = 0;
    uint64_t createsNew = 0;
    uint64_t createBindOwner = 0;
    uint64_t createRefresh = 0;
    uint64_t despawnsDeleted = 0;
    uint64_t despawnsProtected = 0;
    uint64_t parentRejects = 0;
    uint64_t cycleRejects = 0;
    double srttMs = 0.0;
};

class EntityReconciler {
public:
    using SendSpawnReqFn = std::function<void(const scarlett::net::EntitySpawnReq&)>;
    using SendOwnerClaimFn = std::function<void(const scarlett::net::OwnerClaimReq&)>;
    using SendSnapshotFn = std::function<void(const scarlett::net::EntitySnapshot&)>;
    using LogFn = std::function<void(const std::string&)>;
    using SampleDamageFn = std::function<bool(NativeHandle, scarlett::net::VehicleDamageNode&)>;
    using ExternalPedCheckFn = std::function<bool(NativeHandle)>;

    void SetSendCallbacks(SendSpawnReqFn spawnFn, SendOwnerClaimFn claimFn, SendSnapshotFn snapshotFn) {
        spawnReqFn_ = std::move(spawnFn);
        ownerClaimFn_ = std::move(claimFn);
        snapshotFn_ = std::move(snapshotFn);
    }

    void SetLogCallback(LogFn logFn) { logFn_ = std::move(logFn); }
    void SetDamageSampler(SampleDamageFn fn) { damageSampler_ = std::move(fn); }
    void SetExternalPedCheck(ExternalPedCheckFn fn) { externalPedCheckFn_ = std::move(fn); }
    void SetAreaHostStatus(bool isHost, int epoch) noexcept {
        areaHostStatus_ = isHost;
        areaHostEpoch_ = epoch;
    }
    void SetLatencyMs(double srttMs) noexcept {
        latencyMs_ = std::isfinite(srttMs) ? srttMs : 0.0;
    }

    Diagnostics GetDiagnostics() const {
        std::lock_guard<std::mutex> lock(inboundMu_);
        return publishedDiagnostics_;
    }

    bool IsVehicleQuotaBackoffActive(ULONGLONG nowMs) const noexcept {
        return quotaCooldownUntilVehicle_ != 0 && nowMs < quotaCooldownUntilVehicle_;
    }

    bool IsPedQuotaBackoffActive(ULONGLONG nowMs) const noexcept {
        return quotaCooldownUntilPed_ != 0 && nowMs < quotaCooldownUntilPed_;
    }

    // Suppress clone pose writes while the local player is entering a parked shared vehicle.
    void SetPassengerEntryGuard(uint32_t netId, ULONGLONG untilMs) noexcept {
        passengerEntryNetId_ = netId;
        passengerEntryGuardUntilMs_ = untilMs;
    }

    // Per-frame visual path (called from the fast visual pass, not from the 33 ms
    // gameplay/network tick). It reads the snapshot history, interpolates and applies
    // only the visual pose to clones.
    void TickCloneVisualsFast(
        uintptr_t base, ULONGLONG nowMs, NativeHandle localPed, NativeHandle localVehicle) {
        ApplyCloneState(base, localPed, localVehicle, nowMs);
    }

    void SetLocalPlayerId(const std::string& id) {
        std::lock_guard<std::mutex> lock(inboundMu_);
        localPlayerId_ = id;
    }

    void SetActive(bool active) noexcept { active_.store(active, std::memory_order_release); }
    bool IsActive() const noexcept { return active_.load(std::memory_order_acquire); }

    // Network thread: copy only. No RAGE calls and no native state mutation here.
    void Enqueue(const scarlett::net::Snet2InboundResults& res) {
        std::lock_guard<std::mutex> lock(inboundMu_);
        for (const auto& p : res.spawnPermits) inboundPermits_.push_back(p);
        for (const auto& c : res.entityCreates) inboundCreates_.push_back(c);
        for (const auto& d : res.entityDespawns) inboundDespawns_.push_back(d);
        for (const auto& s : res.entitySnapshots) inboundSnapshots_.push_back(s);
        for (const auto& t : res.ownerTransfers) inboundTransfers_.push_back(t);
    }

    // Main/script thread. `base == 0` is a headless self-check path: control state is
    // processed but no native handle is touched and no RAGE creation is attempted.
    void Tick(
        uintptr_t base,
        ULONGLONG nowMs,
        int32_t pedTaskTypeId,
        NativeHandle localPed,
        NativeHandle localVehicle,
        bool active) {
        active_.store(active, std::memory_order_release);
        std::string selfId;
        std::deque<scarlett::net::SpawnPermit> permits;
        std::deque<scarlett::net::EntityCreate> creates;
        std::deque<scarlett::net::EntityDespawn> despawns;
        std::deque<scarlett::net::EntitySnapshot> snapshots;
        std::deque<scarlett::net::OwnerTransfer> transfers;
        {
            std::lock_guard<std::mutex> lock(inboundMu_);
            selfId = localPlayerId_;
            permits.swap(inboundPermits_);
            creates.swap(inboundCreates_);
            despawns.swap(inboundDespawns_);
            snapshots.swap(inboundSnapshots_);
            transfers.swap(inboundTransfers_);
        }

        for (const auto& p : permits) HandlePermit(base, p, nowMs, selfId);
        for (const auto& c : creates) HandleCreate(base, c, nowMs, selfId);
        for (const auto& t : transfers) HandleOwnerTransfer(base, t, selfId);
        for (const auto& d : despawns) HandleDespawn(base, d, localPed, localVehicle);
        for (const auto& s : snapshots) HandleSnapshot(s, selfId, nowMs);

        if (!base) return;
        ProcessClaimRetries(base, nowMs, selfId);
        ProcessAsyncCreations(base, nowMs, pedTaskTypeId, localPed, localVehicle);
        SeatEntityPeds(base);
        AttachEntityTrailers(base);
        SendOwnerSnapshots(base, nowMs, selfId, localVehicle);
        UpdateDiagnostics(nowMs, selfId);
    }

    // Called from the main thread when the local player starts driving/riding a vehicle.
    // The handle is bound from SPAWN_PERMIT; a different owner is adopted in-place and
    // never recreated. Passenger transitions intentionally do not request ownership.
    void OnLocalVehicleEnter(
        uintptr_t base,
        NativeHandle handle,
        uint64_t model64,
        float x,
        float y,
        float z,
        float headingRad,
        int32_t health,
        bool isDriver,
        ULONGLONG nowMs,
        bool blockDriverClaim = false) {
        (void)base;
        if (!handle.IsValid() || !active_.load(std::memory_order_acquire)) return;
        std::string selfId;
        {
            std::lock_guard<std::mutex> lock(inboundMu_);
            selfId = localPlayerId_;
        }
        if (selfId.empty()) return;
        if (isDriver && blockDriverClaim) return;
        localVehicleHandle_ = handle;
        auto hIt = byHandle_.find(MakeHandleKey(handle));
        if (hIt != byHandle_.end()) {
            auto eIt = byNet_.find(hIt->second);
            if (eIt != byNet_.end()) {
                EntityState& e = eIt->second;
                if (isDriver && !blockDriverClaim &&
                    (e.ownerPeerId != selfId || e.origin == NetOrigin::Ambient)) {
                    SendClaimForVehicle(e.netId, 0, nowMs, selfId, false);
                }
                return;
            }
        }
        RequestSpawnForHandle(
            NetKind::Vehicle, NetOrigin::Player, model64, x, y, z, headingRad,
            handle, health, nowMs);
    }

    void OnLocalVehicleExit(NativeHandle handle) {
        if (!handle.IsValid()) {
            localVehicleHandle_ = NativeHandle{};
            return;
        }
        if (localVehicleHandle_ == handle) localVehicleHandle_ = NativeHandle{};
    }

    bool TryGetNetIdForHandle(NativeHandle handle, uint32_t& outNetId) const {
        outNetId = 0;
        if (!handle.IsValid()) return false;
        auto it = byHandle_.find(MakeHandleKey(handle));
        if (it == byHandle_.end()) return false;
        outNetId = it->second;
        return outNetId != 0;
    }

    NativeHandle FindVehicleHandleByNetId(uint32_t netId) const {
        if (netId == 0) return NativeHandle{};
        auto it = byNet_.find(netId);
        if (it == byNet_.end() || it->second.kind != NetKind::Vehicle) return NativeHandle{};
        return it->second.handle;
    }

    bool FindVehicleByNetId(uint32_t netId, NativeHandle& outHandle) const {
        outHandle = FindVehicleHandleByNetId(netId);
        return outHandle.IsValid();
    }

    void CollectHandles(std::vector<NativeHandle>& outHandles) const {
        for (const auto& kv : byHandle_) {
            NativeHandle h{kv.first.lo, kv.first.hi};
            if (h.IsValid()) outHandles.push_back(h);
        }
    }

    void CollectOverlayLabels(uintptr_t base, std::vector<EntityOverlayLabel>& out) const {
        for (const auto& kv : byNet_) {
            const EntityState& e = kv.second;
            float x = e.x, y = e.y, z = e.z;
            if (base && ValidateHandle(base, e)) {
                scarlett::abi::Vec3 p = scarlett::abi::GetEntityCoords(base, e.handle, true);
                x = p.x; y = p.y; z = p.z + (e.kind == NetKind::Vehicle ? 1.1f : 0.9f);
            } else {
                z += (e.kind == NetKind::Vehicle ? 1.1f : 0.9f);
            }
            const char orient = e.origin == NetOrigin::Ambient ? 'A'
                : (e.origin == NetOrigin::Player ? 'P' : 'S');
            const uint32_t hdl = e.handle.IsValid() ? HandleShortId(e.handle) : 0u;
            char buf[256];
            int n = std::snprintf(
                buf, sizeof(buf),
                "0x%08X | %s | Ep:%u | Ori:%c | Hdl:%08X",
                e.netId, e.isOwner ? "OWN" : "CLN", e.ownerEpoch, orient, hdl);
            if (n > 0) {
                std::string label(buf, static_cast<size_t>((std::min)(n, static_cast<int>(sizeof(buf) - 1))));
                if (e.linkedNetId != 0) {
                    char extra[32];
                    std::snprintf(extra, sizeof(extra), " | Lk:%08X", e.linkedNetId);
                    label += extra;
                }
                if (!e.seats.empty()) {
                    char extra[32];
                    std::snprintf(extra, sizeof(extra), " | S:%zu", e.seats.size());
                    label += extra;
                }
                out.push_back(EntityOverlayLabel{e.netId, std::move(label), x, y, z});
            }
        }
    }

    bool OwnsHandle(const NativeHandle& handle) const {
        return handle.IsValid() && byHandle_.find(MakeHandleKey(handle)) != byHandle_.end();
    }

    bool TryGetEntityInfo(uint32_t netId, EntityInfo& out) const {
        auto it = byNet_.find(netId);
        if (it == byNet_.end()) return false;
        const EntityState& e = it->second;
        out.netId = e.netId;
        out.kind = e.kind;
        out.origin = e.origin;
        out.ownerEpoch = e.ownerEpoch;
        out.ownerPeerId = e.ownerPeerId;
        out.isOwner = e.isOwner;
        out.created = e.created;
        out.hasHandle = e.handle.IsValid();
        out.inScope = e.inScope;
        out.x = e.x;
        out.y = e.y;
        out.z = e.z;
        return true;
    }

    bool RequestSpawnForHandle(
        NetKind kind,
        NetOrigin origin,
        uint64_t model64,
        float x,
        float y,
        float z,
        float headingRad,
        NativeHandle existingHandle,
        int32_t health,
        ULONGLONG nowMs) {
        if (!active_.load(std::memory_order_acquire) || !existingHandle.IsValid() || model64 == 0)
            return false;
        HandleKey key = MakeHandleKey(existingHandle);
        auto mapped = byHandle_.find(key);
        if (mapped != byHandle_.end()) return false;

        auto pendingForHandle = pendingRequestByHandle_.find(key);
        if (pendingForHandle != pendingRequestByHandle_.end()) {
            auto pIt = pendingSpawnByRequest_.find(pendingForHandle->second);
            if (pIt != pendingSpawnByRequest_.end()) {
                if (nowMs - pIt->second.sentMs < kSpawnPendingTimeoutMs) return false;
                char timeoutBuf[240];
                std::snprintf(timeoutBuf, sizeof(timeoutBuf),
                    "SPAWN_PERMIT req=%u net=0 result=Timeout owner=%s origin=%s kind=%s handle=%08X",
                    pIt->second.requestId, LocalPlayerId().c_str(),
                    OriginName(pIt->second.origin), KindName(pIt->second.kind),
                    HandleShortId(pIt->second.handle));
                LogEvent(timeoutBuf);
                ++diagnostics_.permitTimeout;
                ++diagnostics_.spawnRequests;
                pendingSpawnByRequest_.erase(pIt);
            }
            pendingRequestByHandle_.erase(pendingForHandle);
        }

        auto backoff = spawnBackoffUntil_.find(key);
        if (backoff != spawnBackoffUntil_.end()) {
            if (nowMs < backoff->second) return false;
            spawnBackoffUntil_.erase(backoff);
        }

        if (origin == NetOrigin::Ambient) {
            if (kind == NetKind::Vehicle && IsVehicleQuotaBackoffActive(nowMs)) return false;
            if (kind == NetKind::Ped && IsPedQuotaBackoffActive(nowMs)) return false;
            ULONGLONG& windowStart = (kind == NetKind::Vehicle)
                ? ambientVehicleWindowStartMs_ : ambientPedWindowStartMs_;
            int& windowCount = (kind == NetKind::Vehicle)
                ? ambientVehicleWindowCount_ : ambientPedWindowCount_;
            if (windowStart == 0 || nowMs - windowStart >= kAmbientSpawnWindowMs) {
                windowStart = nowMs;
                windowCount = 0;
            }
            if (windowCount >= kAmbientSpawnRequestsPerWindow) return false;
            ++windowCount;
        }

        uint32_t requestId = ++nextRequestId_;
        if (requestId == 0) requestId = ++nextRequestId_;
        PendingSpawn pending{};
        pending.requestId = requestId;
        pending.handle = existingHandle;
        pending.kind = kind;
        pending.origin = origin;
        pending.model64 = model64;
        pending.x = x; pending.y = y; pending.z = z;
        pending.headingRad = headingRad;
        pending.health = health;
        pending.sentMs = nowMs;
        pendingSpawnByRequest_[requestId] = pending;
        pendingRequestByHandle_[key] = requestId;

        scarlett::net::EntitySpawnReq req{};
        req.requestId = requestId;
        req.kind = kind;
        req.origin = origin;
        req.flags = 0;
        req.modelHash = model64;
        req.x = x; req.y = y; req.z = z;
        req.headingRad = headingRad;
        req.health = health;
        ++diagnostics_.spawnRequests;
        {
            char reqBuf[280];
            const std::string selfId = LocalPlayerId();
            std::snprintf(
                reqBuf, sizeof(reqBuf),
                "SPAWN_REQ req=%u net=0 owner=%s origin=%s kind=%s handle=%08X model=0x%llX pos=(%.2f,%.2f,%.2f)",
                requestId, selfId.c_str(), OriginName(origin), KindName(kind),
                HandleShortId(existingHandle),
                static_cast<unsigned long long>(model64), x, y, z);
            LogEvent(reqBuf);
        }
        if (spawnReqFn_) spawnReqFn_(req);
        return true;
    }

    size_t PendingSpawnCount() const { return pendingSpawnByRequest_.size(); }

private:
    struct CloneSample {
        ULONGLONG arrivalMs = 0;
        float x = 0.0f, y = 0.0f, z = 0.0f;
        float yawRad = 0.0f, pitchDeg = 0.0f, rollDeg = 0.0f;
        float velX = 0.0f, velY = 0.0f, velZ = 0.0f;
        float fwdSpeed = 0.0f;
    };

    struct EntityState {
        uint32_t netId = 0;
        NetKind kind = NetKind::Vehicle;
        NetOrigin origin = NetOrigin::Ambient;
        uint64_t modelHash = 0;
        std::string ownerPeerId;
        uint32_t ownerEpoch = 0;
        uint32_t lastSequence = 0;
        uint32_t nextSnapshotSequence = 0;
        bool created = false;
        bool inScope = false;
        bool isOwner = false;
        bool hasServerState = false;
        bool hasSnapshotState = false;
        NativeHandle handle{};
        uint64_t createTask = 0;
        ULONGLONG createTaskStartMs = 0;
        ULONGLONG createModelReqMs = 0;
        ULONGLONG lastCloneFailLogMs = 0;
        ULONGLONG nextCreateMs = 0;
        ULONGLONG nextSnapshotMs = 0;
        CloneSample cloneSamples[4]{};
        int cloneSampleCount = 0;
        int cloneSampleNext = 0;
        float x = 0.0f, y = 0.0f, z = 0.0f;
        float yawRad = 0.0f, pitchDeg = 0.0f, rollDeg = 0.0f;
        float velX = 0.0f, velY = 0.0f, velZ = 0.0f;
        float steer = 0.0f, fwdSpeed = 0.0f;
        int32_t health = 0;
        uint32_t stateFlags = 0;
        uint32_t scenario = 0;
        uint32_t linkedNetId = 0;
        std::vector<scarlett::net::EntitySeatOccupant> seats;
        bool hasDamage = false;
        bool damageProtected = false;
        scarlett::net::VehicleDamageNode damage{};
        int32_t appliedEngHp = 1000;
        int32_t appliedBodyHp = 1000;
        uint8_t appliedTyreMask = 0;
        uint8_t appliedDoorMask = 0;
        uint8_t appliedWinMask = 0;
        uint8_t appliedDeformZones[8]{};
    };

    struct PendingSpawn {
        uint32_t requestId = 0;
        NativeHandle handle{};
        NetKind kind = NetKind::Vehicle;
        NetOrigin origin = NetOrigin::Ambient;
        uint64_t model64 = 0;
        float x = 0.0f, y = 0.0f, z = 0.0f;
        float headingRad = 0.0f;
        int32_t health = 0;
        ULONGLONG sentMs = 0;
    };

    struct PendingClaim {
        uint32_t lastRequestId = 0;
        ULONGLONG lastSentMs = 0;
        int attempts = 0;
    };

    std::string LocalPlayerId() const {
        std::lock_guard<std::mutex> lock(inboundMu_);
        return localPlayerId_;
    }

    void LogEvent(const std::string& message) const {
        if (logFn_) logFn_("[ENTREG] " + message);
    }

    static const char* PermitResultName(scarlett::net::SpawnPermitResult result) {
        switch (result) {
            case scarlett::net::SpawnPermitResult::Granted: return "Granted";
            case scarlett::net::SpawnPermitResult::Quota: return "Quota";
            case scarlett::net::SpawnPermitResult::NotSpawner: return "NotSpawner";
            case scarlett::net::SpawnPermitResult::Model: return "Model";
            case scarlett::net::SpawnPermitResult::Scope: return "Scope";
            case scarlett::net::SpawnPermitResult::RateLimit: return "RateLimit";
            default: return "Other";
        }
    }

    static const char* KindName(NetKind kind) {
        return kind == NetKind::Vehicle ? "Vehicle" : "Ped";
    }

    static const char* OriginName(NetOrigin origin) {
        switch (origin) {
            case NetOrigin::Ambient: return "Ambient";
            case NetOrigin::Player: return "Player";
            case NetOrigin::Script: return "Script";
            default: return "Unknown";
        }
    }

    static const char* TransferReasonName(scarlett::net::OwnerTransferReason reason) {
        switch (reason) {
            case scarlett::net::OwnerTransferReason::Claim: return "Claim";
            case scarlett::net::OwnerTransferReason::OwnerDisconnect: return "OwnerDisconnect";
            case scarlett::net::OwnerTransferReason::OutOfRange: return "OutOfRange";
            case scarlett::net::OwnerTransferReason::Spawn: return "Spawn";
            case scarlett::net::OwnerTransferReason::Script: return "Script";
            default: return "Other";
        }
    }

    static const char* DespawnReasonName(scarlett::net::EntityDespawnReason reason) {
        switch (reason) {
            case scarlett::net::EntityDespawnReason::ScopeExit: return "ScopeExit";
            case scarlett::net::EntityDespawnReason::AmbientNoScope: return "AmbientNoScope";
            case scarlett::net::EntityDespawnReason::Destroyed: return "Destroyed";
            case scarlett::net::EntityDespawnReason::Script: return "Script";
            default: return "Other";
        }
    }

    void NoteSnapshotDiscard(int category, const scarlett::net::EntitySnapshot& s) {
        const char* reason = "other";
        bool first = false;
        if (category == 0) { first = diagnostics_.snapshotsDiscardedOwner == 0; ++diagnostics_.snapshotsDiscardedOwner; ++discardWindowOwner_; reason = "not-owner"; }
        else if (category == 1) { first = diagnostics_.snapshotsDiscardedEpoch == 0; ++diagnostics_.snapshotsDiscardedEpoch; ++discardWindowEpoch_; reason = "owner-epoch"; }
        else if (category == 2) { first = diagnostics_.snapshotsDiscardedSequence == 0; ++diagnostics_.snapshotsDiscardedSequence; ++discardWindowSequence_; reason = "sequence"; }
        else { first = diagnostics_.snapshotsDiscardedOther == 0; ++diagnostics_.snapshotsDiscardedOther; ++discardWindowOther_; reason = "invalid"; }
        if (first) {
            char buf[240];
            std::snprintf(buf, sizeof(buf),
                "SNAP_DROP first reason=%s net=0x%08X ownerEpoch=%u seq=%u",
                reason, s.netId, s.ownerEpoch, s.sequence);
            LogEvent(buf);
        }
    }

    void LogCloneSpawnFail(EntityState& e, const char* reason, ULONGLONG nowMs) {
        if (nowMs - e.lastCloneFailLogMs < 1500ULL) return;
        e.lastCloneFailLogMs = nowMs;
        char buf[260];
        std::snprintf(
            buf, sizeof(buf),
            "CLONE_SPAWN_FAIL net=0x%08X kind=%s model=0x%llX reason=%s",
            e.netId, KindName(e.kind), static_cast<unsigned long long>(e.modelHash), reason);
        LogEvent(buf);
    }

    bool TryBeginCreate(uintptr_t base, uint32_t netId, ULONGLONG nowMs, int32_t pedTaskTypeId) {
        EntityState* e = nullptr;
        auto it = byNet_.find(netId);
        if (it == byNet_.end()) return false;
        e = &it->second;
        if (!e->created || e->handle.IsValid() || e->isOwner) return false;
        if (nowMs < e->nextCreateMs) return false;
        if (!scarlett::abi::IsModelInCdImage64(base, e->modelHash)) {
            LogCloneSpawnFail(*e, "invalid-model", nowMs);
            e->nextCreateMs = nowMs + 2000ULL;
            return false;
        }
        if (!scarlett::abi::HasModelLoaded64(base, e->modelHash)) {
            if (e->createModelReqMs == 0) e->createModelReqMs = nowMs;
            scarlett::abi::RequestModel64(base, e->modelHash);
            if (nowMs - e->createModelReqMs > 5000ULL) {
                LogCloneSpawnFail(*e, "model-timeout", nowMs);
                e->nextCreateMs = nowMs + 1000ULL;
                e->createModelReqMs = 0;
            }
            return false;
        }
        e->createModelReqMs = 0;
        if (pedTaskTypeId < 0) return false;
        uint64_t task = 0;
        if (e->kind == NetKind::Vehicle) {
            task = scarlett::abi::CreateVehicleAsync(
                base, e->modelHash, e->x, e->y, e->z, e->yawRad, pedTaskTypeId);
        } else {
            task = scarlett::abi::CreatePedOutfitAsync(
                base, e->modelHash, e->x, e->y, e->z, e->yawRad, pedTaskTypeId);
        }
        if (task == 0) {
            LogCloneSpawnFail(*e, "async-state", nowMs);
            e->nextCreateMs = nowMs + 1000ULL;
            return false;
        }
        e->createTask = task;
        e->createTaskStartMs = nowMs;
        return true;
    }

    void ProcessAsyncCreations(
        uintptr_t base, ULONGLONG nowMs, int32_t pedTaskTypeId,
        NativeHandle localPed, NativeHandle localVehicle) {
        int active = 0;
        for (auto& kv : byNet_) {
            EntityState& e = kv.second;
            if (e.createTask == 0) continue;
            if (e.handle.IsValid()) {
                e.createTask = 0;
                e.createTaskStartMs = 0;
                continue;
            }
            ++active;
                NativeHandle created{};
                uint8_t state = 0;
                bool done = scarlett::abi::ReadCompletedPedTask(base, e.createTask, created, state);
                if (done) {
                    bool valid = created.IsValid() && created != localPed && created != localVehicle &&
                                 scarlett::abi::DoesEntityExist(base, created) &&
                                 scarlett::abi::GetEntityModel(base, created) == e.modelHash;
                    auto existingHandle = byHandle_.find(MakeHandleKey(created));
                    if (valid && existingHandle != byHandle_.end() &&
                        existingHandle->second != e.netId) valid = false;
                    if (valid && e.kind == NetKind::Vehicle)
                        valid = scarlett::abi::IsModelAVehicle64(base, e.modelHash);
                    if (valid && e.kind == NetKind::Ped)
                        valid = scarlett::abi::IsModelAPed64(base, e.modelHash);
                    if (valid) {
                        e.handle = created;
                        e.damageProtected = false;
                        byHandle_[MakeHandleKey(created)] = e.netId;
                        if (e.kind == NetKind::Vehicle) {
                            const int32_t maxPass =
                                scarlett::abi::GetVehicleMaxNumberOfPassengers(base, created);
                            for (int32_t seat = -1; seat < maxPass; ++seat) {
                                NativeHandle occ = scarlett::abi::GetPedInVehicleSeat(base, created, seat);
                                if (!occ.IsValid() || occ == localPed || occ == localVehicle) continue;
                                auto occIt = byHandle_.find(MakeHandleKey(occ));
                                if (occIt != byHandle_.end() &&
                                    byNet_.find(occIt->second) != byNet_.end()) continue;
                                if (externalPedCheckFn_ && externalPedCheckFn_(occ)) continue;
                                if (scarlett::abi::IsPedAPlayer(base, occ)) continue;
                                scarlett::abi::SafeDeletePed(base, occ);
                            }
                        }
                        e.createTask = 0;
                        e.nextCreateMs = 0;
                        UpdateCloneDamageProtection(base, e);
                    } else {
                        LogCloneSpawnFail(e, "invalid-model", nowMs);
                        e.createTask = 0;
                        e.createTaskStartMs = 0;
                        e.nextCreateMs = nowMs + 1000ULL;
                    }
                    --active;
                } else if (state == 6 || state == 7 ||
                           (e.createTaskStartMs != 0 && nowMs - e.createTaskStartMs > 6000ULL)) {
                    LogCloneSpawnFail(e, "async-state", nowMs);
                    e.createTask = 0;
                    e.createTaskStartMs = 0;
                    e.nextCreateMs = nowMs + 1000ULL;
                    --active;
                }
        }
        if (active >= 3) return;
        // Player-owned vehicles/peds must not sit behind an ambient backlog: this is what
        // made a peer vehicle take 5+ seconds to bind while its driver was already seated.
        std::vector<std::pair<int, uint32_t>> candidates;
        for (auto& kv : byNet_) {
            EntityState& e = kv.second;
            if (!e.created || e.handle.IsValid() || e.isOwner) continue;
            if (e.createTask != 0) continue;
            int priority = 3;
            if (e.origin == NetOrigin::Player)
                priority = (e.kind == NetKind::Vehicle) ? 0 : 1;
            else if (e.origin == NetOrigin::Script)
                priority = 2;
            candidates.emplace_back(priority, e.netId);
        }
        std::sort(candidates.begin(), candidates.end(), [](const auto& a, const auto& b) {
            if (a.first != b.first) return a.first < b.first;
            return a.second < b.second;
        });
        for (const auto& candidate : candidates) {
            if (active >= 3) break;
            if (TryBeginCreate(base, candidate.second, nowMs, pedTaskTypeId)) ++active;
        }
    }

    void handlePermitGranted(
        uintptr_t base, const scarlett::net::SpawnPermit& permit,
        const PendingSpawn& pending, ULONGLONG nowMs, const std::string& selfId) {
        (void)nowMs;
        HandleKey key = MakeHandleKey(pending.handle);
        auto existing = byNet_.find(permit.netId);
        if (existing != byNet_.end()) {
            EntityState& e = existing->second;
            if (!e.handle.IsValid()) e.handle = pending.handle;
            if (e.handle.IsValid()) byHandle_[key] = e.netId;
            e.ownerPeerId = selfId;
            e.ownerEpoch = permit.ownerEpoch;
            e.isOwner = true;
            e.origin = permit.origin;
            UpdateCloneDamageProtection(base, e);
            return;
        }
        auto oldHandle = byHandle_.find(key);
        if (oldHandle != byHandle_.end() && oldHandle->second != permit.netId)
            byNet_.erase(oldHandle->second);
        EntityState e{};
        e.netId = permit.netId;
        e.kind = pending.kind;
        e.origin = permit.origin;
        e.modelHash = pending.model64;
        e.ownerPeerId = selfId;
        e.ownerEpoch = permit.ownerEpoch;
        e.isOwner = true;
        e.handle = pending.handle;
        e.x = pending.x; e.y = pending.y; e.z = pending.z;
        e.yawRad = pending.headingRad;
        e.health = pending.health;
        byNet_[e.netId] = e;
        byHandle_[key] = e.netId;
        UpdateCloneDamageProtection(base, e);
    }

    bool ApplyOwnerTransfer(EntityState& e, const scarlett::net::OwnerTransfer& ot, const std::string& selfId) {
        if (ot.ownerEpoch < e.ownerEpoch) return false;
        if (ot.ownerEpoch == e.ownerEpoch &&
            ot.ownerPeerId == e.ownerPeerId && ot.origin == e.origin) return false;
        const uint32_t previousEpoch = e.ownerEpoch;
        const bool wasOwner = e.isOwner;
        bool newOwner = (ot.ownerPeerId == selfId);
        bool ownerChanged = (ot.ownerPeerId != e.ownerPeerId);
        e.ownerPeerId = ot.ownerPeerId;
        e.ownerEpoch = ot.ownerEpoch;
        e.origin = ot.origin;
        e.isOwner = newOwner;
        e.cloneSampleCount = 0;
        e.cloneSampleNext = 0;
        if (ownerChanged || previousEpoch != e.ownerEpoch) {
            // A new owner starts its snapshot sequence at 1. Reset the receiver gate
            // before any snapshot from the new epoch can arrive.
            e.lastSequence = 0;
        }
        if (newOwner && (ownerChanged || previousEpoch != e.ownerEpoch || !wasOwner)) {
            e.nextSnapshotSequence = 0;
            e.nextSnapshotMs = 0;
        }
        if (newOwner) {
            pendingClaims_.erase(e.netId);
        }
        return true;
    }

    void HandlePermit(uintptr_t base, const scarlett::net::SpawnPermit& permit, ULONGLONG nowMs, const std::string& selfId) {
        auto pIt = pendingSpawnByRequest_.find(permit.requestId);
        if (pIt == pendingSpawnByRequest_.end()) return;
        PendingSpawn pending = pIt->second;
        pendingSpawnByRequest_.erase(pIt);
        pendingRequestByHandle_.erase(MakeHandleKey(pending.handle));
        if (permit.result == scarlett::net::SpawnPermitResult::Granted) {
            handlePermitGranted(base, permit, pending, nowMs, selfId);
            ++diagnostics_.permitGranted;
            char buf[280];
            std::snprintf(
                buf, sizeof(buf),
                "SPAWN_PERMIT req=%u net=0x%08X epoch=%u result=Granted owner=%s origin=%s kind=%s handle=%08X",
                permit.requestId, permit.netId, permit.ownerEpoch, selfId.c_str(),
                OriginName(permit.origin), KindName(permit.kind),
                HandleShortId(pending.handle));
            LogEvent(buf);
            return;
        }
        switch (permit.result) {
            case scarlett::net::SpawnPermitResult::Quota: ++diagnostics_.permitQuota; break;
            case scarlett::net::SpawnPermitResult::RateLimit: ++diagnostics_.permitRateLimit; break;
            case scarlett::net::SpawnPermitResult::NotSpawner: ++diagnostics_.permitNotSpawner; break;
            case scarlett::net::SpawnPermitResult::Model: ++diagnostics_.permitModel; break;
            case scarlett::net::SpawnPermitResult::Scope: ++diagnostics_.permitScope; break;
            default: ++diagnostics_.permitOther; break;
        }
        {
            char buf[280];
            std::snprintf(
                buf, sizeof(buf),
                "SPAWN_PERMIT req=%u net=0x%08X result=%s owner=%s origin=%s kind=%s handle=%08X",
                permit.requestId, permit.netId, PermitResultName(permit.result), selfId.c_str(),
                OriginName(permit.origin), KindName(permit.kind),
                HandleShortId(pending.handle));
            LogEvent(buf);
        }
        HandleKey key = MakeHandleKey(pending.handle);
        ULONGLONG delay = 750ULL;
        if (permit.result == scarlett::net::SpawnPermitResult::Quota) {
            // Quota is an area-wide condition, not a per-car retry signal. Stop the
            // ambient flood for this kind and park this specific handle for longer.
            if (pending.kind == NetKind::Vehicle)
                quotaCooldownUntilVehicle_ = nowMs + kQuotaKindCooldownMs;
            else
                quotaCooldownUntilPed_ = nowMs + kQuotaKindCooldownMs;
            delay = kQuotaHandleBackoffMs;
        } else if (permit.result == scarlett::net::SpawnPermitResult::RateLimit) {
            delay = kRateLimitHandleBackoffMs;
        } else if (permit.result == scarlett::net::SpawnPermitResult::NotSpawner ||
                   permit.result == scarlett::net::SpawnPermitResult::Model ||
                   permit.result == scarlett::net::SpawnPermitResult::Scope) {
            delay = 3000ULL;
        }
        spawnBackoffUntil_[key] = nowMs + delay;
    }

    void HandleCreate(uintptr_t base, const scarlett::net::EntityCreate& c, ULONGLONG nowMs, const std::string& selfId) {
        auto it = byNet_.find(c.netId);
        const bool existed = (it != byNet_.end());
        const bool ownerBound = existed && it->second.isOwner && it->second.handle.IsValid();
        const uint32_t handleHex = existed
            ? (it->second.handle.IsValid() ? HandleShortId(it->second.handle) : 0u) : 0u;
        if (it == byNet_.end()) {
            EntityState e{};
            e.netId = c.netId;
            e.kind = c.kind;
            e.origin = c.origin;
            e.modelHash = c.modelHash;
            e.ownerPeerId = c.ownerPeerId;
            e.ownerEpoch = c.ownerEpoch;
            e.isOwner = (c.ownerPeerId == selfId);
            e.created = true;
            e.inScope = true;
            e.hasServerState = true;
            e.x = static_cast<float>(c.x); e.y = static_cast<float>(c.y); e.z = static_cast<float>(c.z);
            e.yawRad = static_cast<float>(c.yawRad);
            e.pitchDeg = static_cast<float>(c.pitchDeg);
            e.rollDeg = static_cast<float>(c.rollDeg);
            e.velX = static_cast<float>(c.velX); e.velY = static_cast<float>(c.velY); e.velZ = static_cast<float>(c.velZ);
            e.health = c.health;
            e.stateFlags = c.stateFlags;
            e.scenario = c.scenario;
            e.steer = c.steer;
            e.fwdSpeed = c.fwdSpeed;
            e.linkedNetId = c.linkedNetId;
            e.seats = c.seats;
            if (c.hasDamage) { e.hasDamage = true; e.damage = c.damage; }
            byNet_[e.netId] = e;
        } else {
            EntityState& e = it->second;
            e.created = true;
            e.inScope = true;
            if (e.ownerPeerId.empty()) {
                e.ownerPeerId = c.ownerPeerId;
                e.ownerEpoch = c.ownerEpoch;
                e.isOwner = (c.ownerPeerId == selfId);
            }
            if (e.isOwner && e.handle.IsValid()) {
                // Adopted in place: the local owner keeps its transform, velocity and
                // native handle. ENTITY_CREATE only confirms scope/authority.
            } else {
                e.hasServerState = true;
                e.x = static_cast<float>(c.x); e.y = static_cast<float>(c.y); e.z = static_cast<float>(c.z);
                e.yawRad = static_cast<float>(c.yawRad);
                e.pitchDeg = static_cast<float>(c.pitchDeg);
                e.rollDeg = static_cast<float>(c.rollDeg);
                e.velX = static_cast<float>(c.velX); e.velY = static_cast<float>(c.velY); e.velZ = static_cast<float>(c.velZ);
                e.health = c.health;
                e.stateFlags = c.stateFlags;
                e.scenario = c.scenario;
                e.steer = c.steer;
                e.fwdSpeed = c.fwdSpeed;
                e.linkedNetId = c.linkedNetId;
                e.seats = c.seats;
                if (c.hasDamage) { e.hasDamage = true; e.damage = c.damage; }
            }
        }
        auto deferred = deferredOwner_.find(c.netId);
        if (deferred != deferredOwner_.end()) {
            auto eIt = byNet_.find(c.netId);
            if (eIt != byNet_.end()) {
                scarlett::net::OwnerTransfer ot = deferred->second;
                deferredOwner_.erase(deferred);
                ApplyOwnerTransfer(eIt->second, ot, selfId);
            }
        }
        if (!existed) ++diagnostics_.createsNew;
        else if (ownerBound) ++diagnostics_.createBindOwner;
        else ++diagnostics_.createRefresh;
        {
            char buf[280];
            std::snprintf(
                buf, sizeof(buf),
                "ENTITY_CREATE net=0x%08X owner=%s epoch=%u origin=%s kind=%s mode=%s handle=%08X",
                c.netId, c.ownerPeerId.c_str(), c.ownerEpoch, OriginName(c.origin),
                KindName(c.kind),
                !existed ? "new" : (ownerBound ? "bind-owner" : "refresh"),
                handleHex);
            LogEvent(buf);
        }
        auto finalIt = byNet_.find(c.netId);
        if (finalIt != byNet_.end()) UpdateCloneDamageProtection(base, finalIt->second);
        (void)nowMs;
    }

    void HandleOwnerTransfer(uintptr_t base, const scarlett::net::OwnerTransfer& ot, const std::string& selfId) {
        auto it = byNet_.find(ot.netId);
        if (it == byNet_.end()) {
            auto d = deferredOwner_.find(ot.netId);
            if (d == deferredOwner_.end() || ot.ownerEpoch >= d->second.ownerEpoch)
                deferredOwner_[ot.netId] = ot;
            char buf[260];
            std::snprintf(
                buf, sizeof(buf),
                "OWNER_TRANSFER net=0x%08X newOwner=%s epoch=%u origin=%s reason=%s state=deferred-before-create",
                ot.netId, ot.ownerPeerId.c_str(), ot.ownerEpoch, OriginName(ot.origin),
                TransferReasonName(ot.reason));
            LogEvent(buf);
            return;
        }
        EntityState& e = it->second;
        if (ot.ownerEpoch < e.ownerEpoch ||
            (ot.ownerEpoch == e.ownerEpoch &&
             ot.ownerPeerId == e.ownerPeerId && ot.origin == e.origin)) {
            char buf[260];
            std::snprintf(
                buf, sizeof(buf),
                "OWNER_TRANSFER net=0x%08X ignored=stale-epoch currentEpoch=%u incomingEpoch=%u",
                ot.netId, e.ownerEpoch, ot.ownerEpoch);
            LogEvent(buf);
            return;
        }
        const std::string oldOwner = e.ownerPeerId;
        const uint32_t oldEpoch = e.ownerEpoch;
        const bool hadHandle = e.handle.IsValid();
        bool handleExists = false;
        bool modelOk = false;
        if (hadHandle && base) {
            handleExists = scarlett::abi::DoesEntityExist(base, e.handle);
            modelOk = handleExists && scarlett::abi::GetEntityModel(base, e.handle) == e.modelHash;
        }
        ApplyOwnerTransfer(e, ot, selfId);
        UpdateCloneDamageProtection(base, e);
        ++diagnostics_.ownerTransfers;
        const char* inplace = !hadHandle ? "none" : (modelOk ? "preserved" : "FAILED");
        const char* failure = !hadHandle ? "no-handle"
            : (handleExists ? (modelOk ? "none" : "model-mismatch") : "does-not-exist");
        char buf[320];
        std::snprintf(
            buf, sizeof(buf),
            "OWNER_TRANSFER net=0x%08X owner=%s->%s epoch=%u->%u origin=%s kind=%s reason=%s inplace=%s failure=%s handle=%08X",
            ot.netId, oldOwner.c_str(), ot.ownerPeerId.c_str(), oldEpoch, ot.ownerEpoch,
            OriginName(ot.origin), KindName(e.kind), TransferReasonName(ot.reason),
            inplace, failure, hadHandle ? HandleShortId(e.handle) : 0u);
        LogEvent(buf);
    }

    void HandleDespawn(uintptr_t base, const scarlett::net::EntityDespawn& d, NativeHandle localPed, NativeHandle localVehicle) {
        auto it = byNet_.find(d.netId);
        if (it == byNet_.end()) {
            deferredOwner_.erase(d.netId);
            pendingClaims_.erase(d.netId);
            char buf[160];
            std::snprintf(
                buf, sizeof(buf),
                "ENTITY_DESPAWN net=0x%08X reason=%s state=unknown",
                d.netId, DespawnReasonName(d.reason));
            LogEvent(buf);
            ++diagnostics_.despawnsProtected;
            return;
        }
        EntityState e = it->second;
        byNet_.erase(it);
        if (e.handle.IsValid()) {
            HandleKey key = MakeHandleKey(e.handle);
            auto h = byHandle_.find(key);
            if (h != byHandle_.end() && h->second == d.netId) byHandle_.erase(h);
        }
        deferredOwner_.erase(d.netId);
        pendingClaims_.erase(d.netId);
        bool localOccupied = e.kind == NetKind::Vehicle &&
            localVehicle.IsValid() && e.handle == localVehicle;
        if (!localOccupied && e.kind == NetKind::Vehicle && base && localPed.IsValid() &&
            scarlett::abi::IsPedInAnyVehicle(base, localPed)) {
            NativeHandle occupiedVehicle = scarlett::abi::GetVehiclePedIsIn(base, localPed);
            localOccupied = occupiedVehicle.IsValid() && occupiedVehicle == e.handle;
        }
        bool protectedLocal = e.handle == localPed || localOccupied;
        bool destroyed = false;
        const char* protection = "none";
        if (protectedLocal) protection = "local-occupied";
        else if (e.handle.IsValid() && base && scarlett::abi::DoesEntityExist(base, e.handle)) {
            if (e.kind == NetKind::Vehicle) {
                NativeHandle h = e.handle;
                scarlett::abi::SafeDeleteVehicle(base, h);
            } else {
                NativeHandle h = e.handle;
                scarlett::abi::SafeDeletePed(base, h);
            }
            destroyed = true;
        }
        if (destroyed) ++diagnostics_.despawnsDeleted;
        else ++diagnostics_.despawnsProtected;
        char buf[300];
        std::snprintf(
            buf, sizeof(buf),
            "ENTITY_DESPAWN net=0x%08X owner=%s epoch=%u origin=%s kind=%s reason=%s handle=%08X rageDeleted=%s protection=%s",
            d.netId, e.ownerPeerId.c_str(), e.ownerEpoch, OriginName(e.origin), KindName(e.kind),
            DespawnReasonName(d.reason), e.handle.IsValid()
                ? HandleShortId(e.handle) : 0u,
            destroyed ? "yes" : "no", protection);
        LogEvent(buf);
        if (!base) return;
    }

    void HandleSnapshot(const scarlett::net::EntitySnapshot& s, const std::string& selfId, ULONGLONG nowMs) {
        ++snapshotsReceivedTotal_;
        auto it = byNet_.find(s.netId);
        if (it == byNet_.end()) { NoteSnapshotDiscard(3, s); return; }
        EntityState& e = it->second;
        if (e.isOwner) { NoteSnapshotDiscard(0, s); return; }
        if (s.ownerEpoch < e.ownerEpoch) { NoteSnapshotDiscard(1, s); return; }
        if (s.ownerEpoch > e.ownerEpoch) {
            e.lastSequence = 0;
        }
        if (s.ownerEpoch == e.ownerEpoch && s.sequence != 0 && s.sequence <= e.lastSequence) {
            NoteSnapshotDiscard(2, s);
            return;
        }
        e.ownerEpoch = s.ownerEpoch;
        e.lastSequence = s.sequence;
        e.hasServerState = true;
        e.hasSnapshotState = true;
        e.x = static_cast<float>(s.x); e.y = static_cast<float>(s.y); e.z = static_cast<float>(s.z);
        e.yawRad = static_cast<float>(s.yawRad);
        e.pitchDeg = static_cast<float>(s.pitchDeg);
        e.rollDeg = static_cast<float>(s.rollDeg);
        e.velX = static_cast<float>(s.velX); e.velY = static_cast<float>(s.velY); e.velZ = static_cast<float>(s.velZ);
        e.health = s.health;
        e.stateFlags = s.stateFlags;
        e.scenario = s.scenario;
        e.steer = s.steer;
        e.fwdSpeed = s.fwdSpeed;
        e.linkedNetId = s.linkedNetId;
        if (s.hasSeats) e.seats = s.seats;
        if (s.hasDamage) { e.hasDamage = true; e.damage = s.damage; }
        CloneSample sample{};
        sample.arrivalMs = nowMs;
        sample.x = e.x; sample.y = e.y; sample.z = e.z;
        sample.yawRad = e.yawRad; sample.pitchDeg = e.pitchDeg; sample.rollDeg = e.rollDeg;
        sample.velX = e.velX; sample.velY = e.velY; sample.velZ = e.velZ;
        sample.fwdSpeed = e.fwdSpeed;
        e.cloneSamples[e.cloneSampleNext] = sample;
        e.cloneSampleNext = (e.cloneSampleNext + 1) % 4;
        if (e.cloneSampleCount < 4) ++e.cloneSampleCount;
        (void)selfId;
    }

    void SendClaimForVehicle(
        uint32_t netId, int8_t seat, ULONGLONG nowMs, const std::string& selfId, bool force) {
        if (!active_.load(std::memory_order_acquire) || netId == 0) return;
        PendingClaim& claim = pendingClaims_[netId];
        if (!force && claim.lastSentMs != 0 && nowMs - claim.lastSentMs < kClaimRetryMs) return;
        if (claim.attempts >= kClaimMaxAttempts) return;
        ++claim.attempts;
        claim.lastSentMs = nowMs;
        uint32_t requestId = ++nextRequestId_;
        if (requestId == 0) requestId = ++nextRequestId_;
        claim.lastRequestId = requestId;
        scarlett::net::OwnerClaimReq req{};
        req.netId = netId;
        req.requestId = requestId;
        req.reason = scarlett::net::OwnerClaimReason::DriverSeat;
        req.requestedSeat = seat;
        ++diagnostics_.ownerClaims;
        {
            auto eIt = byNet_.find(netId);
            const uint32_t epoch = eIt != byNet_.end() ? eIt->second.ownerEpoch : 0;
            const char* originName = eIt != byNet_.end() ? OriginName(eIt->second.origin) : "Unknown";
            const char* kindName = eIt != byNet_.end() ? KindName(eIt->second.kind) : "Unknown";
            char buf[260];
            std::snprintf(
                buf, sizeof(buf),
                "OWNER_CLAIM_REQ req=%u net=0x%08X owner=%s epoch=%u origin=%s kind=%s reason=DriverSeat seat=%d attempt=%d",
                requestId, netId, selfId.c_str(), epoch, originName, kindName,
                static_cast<int>(seat), claim.attempts);
            LogEvent(buf);
        }
        if (ownerClaimFn_) ownerClaimFn_(req);
    }

    void ProcessClaimRetries(uintptr_t base, ULONGLONG nowMs, const std::string& selfId) {
        for (auto it = pendingClaims_.begin(); it != pendingClaims_.end();) {
            auto eIt = byNet_.find(it->first);
            if (eIt == byNet_.end() || eIt->second.ownerPeerId == selfId &&
                eIt->second.origin != NetOrigin::Ambient) {
                it = pendingClaims_.erase(it);
                continue;
            }
            EntityState& e = eIt->second;
            if (e.handle != localVehicleHandle_ || !e.handle.IsValid() ||
                !scarlett::abi::DoesEntityExist(base, e.handle)) {
                it = pendingClaims_.erase(it);
                continue;
            }
            if (nowMs - it->second.lastSentMs >= kClaimRetryMs)
                SendClaimForVehicle(e.netId, 0, nowMs, selfId, false);
            ++it;
        }
    }

    bool ValidateHandle(uintptr_t base, const EntityState& e) const {
        if (!base || !e.handle.IsValid()) return false;
        if (!scarlett::abi::DoesEntityExist(base, e.handle)) return false;
        if (scarlett::abi::GetEntityModel(base, e.handle) != e.modelHash) return false;
        return true;
    }

    void ApplyCloneDamage(uintptr_t base, EntityState& e) {
        // Damage authority today: the owner samples RAGE vehicle damage and publishes
        // it in ENTITY_SNAPSHOT (engine/body/tyres/doors/windows/deform); clones apply
        // it here. A follower hitting another owner's vehicle/ped is still local-only:
        // AMB_HIT/VEHDMG are blocked for EntityRegistryV1 sessions and there is no
        // dedicated ENTITY_DAMAGE request yet. That round-trip remains the next step.
        if (e.kind != NetKind::Vehicle || !e.hasDamage || !ValidateHandle(base, e)) return;
        const scarlett::net::VehicleDamageNode& d = e.damage;
        bool wantsReset =
            d.engHp >= 990 && d.bodyHp >= 990 &&
            d.tyreMask == 0 && d.doorMask == 0 && d.winMask == 0 &&
            (e.appliedEngHp < 900 || e.appliedBodyHp < 900 ||
             e.appliedTyreMask != 0 || e.appliedDoorMask != 0 || e.appliedWinMask != 0 ||
             e.appliedDeformZones[3] > 20 || e.appliedDeformZones[4] > 20);
        if (wantsReset) {
            scarlett::abi::SetVehicleFixed(base, e.handle);
            scarlett::abi::ClearVehicleDamage(base, e.handle);
            e.appliedEngHp = 1000;
            e.appliedBodyHp = 1000;
            e.appliedTyreMask = 0;
            e.appliedDoorMask = 0;
            e.appliedWinMask = 0;
            std::memset(e.appliedDeformZones, 0, sizeof(e.appliedDeformZones));
            return;
        }
        if (std::abs(e.appliedEngHp - static_cast<int32_t>(d.engHp)) > 25) {
            scarlett::abi::SetVehicleEngineHealth(base, e.handle, static_cast<float>(d.engHp));
            e.appliedEngHp = d.engHp;
        }
        if (std::abs(e.appliedBodyHp - static_cast<int32_t>(d.bodyHp)) > 25) {
            scarlett::abi::SetVehicleBodyHealth(base, e.handle, static_cast<float>(d.bodyHp));
            e.appliedBodyHp = d.bodyHp;
        }
        if (e.appliedTyreMask != d.tyreMask) {
            for (int32_t w = 0; w < 8; ++w) {
                uint8_t bit = static_cast<uint8_t>(1u << w);
                bool want = (d.tyreMask & bit) != 0;
                bool had = (e.appliedTyreMask & bit) != 0;
                if (want && !had) scarlett::abi::SetVehicleTyreBurst(base, e.handle, w, true, 1000.0f);
                else if (!want && had) scarlett::abi::SetVehicleTyreFixed(base, e.handle, w);
            }
            e.appliedTyreMask = d.tyreMask;
        }
        if (e.appliedDoorMask != d.doorMask) {
            for (int32_t door = 0; door < 6; ++door) {
                uint8_t bit = static_cast<uint8_t>(1u << door);
                if ((d.doorMask & bit) != 0 && (e.appliedDoorMask & bit) == 0)
                    scarlett::abi::SetVehicleDoorBroken(base, e.handle, door, false);
            }
            e.appliedDoorMask = d.doorMask;
        }
        if (e.appliedWinMask != d.winMask) {
            for (int32_t win = 0; win < 6; ++win) {
                uint8_t bit = static_cast<uint8_t>(1u << win);
                if ((d.winMask & bit) != 0 && (e.appliedWinMask & bit) == 0)
                    scarlett::abi::SmashVehicleWindow(base, e.handle, win);
            }
            e.appliedWinMask = d.winMask;
        }
        if (std::abs(static_cast<int>(e.appliedDeformZones[3]) - static_cast<int>(d.deformZones[3])) > 12) {
            scarlett::abi::SetVehiclePartGroupDamage(
                base, e.handle, scarlett::abi::kVehDmgGroupBody,
                static_cast<float>(d.deformZones[3]) / 255.0f * 1000.0f, true, false);
            e.appliedDeformZones[3] = d.deformZones[3];
        }
        if (std::abs(static_cast<int>(e.appliedDeformZones[4]) - static_cast<int>(d.deformZones[4])) > 12) {
            scarlett::abi::SetVehiclePartGroupDamage(
                base, e.handle, scarlett::abi::kVehDmgGroupEngine,
                static_cast<float>(d.deformZones[4]) / 255.0f * 1000.0f, true, false);
            e.appliedDeformZones[4] = d.deformZones[4];
        }
        if (std::abs(static_cast<int>(e.appliedDeformZones[5]) - static_cast<int>(d.deformZones[5])) > 12) {
            scarlett::abi::SetVehiclePartGroupDamage(
                base, e.handle, scarlett::abi::kVehDmgGroupPetrolTank,
                static_cast<float>(d.deformZones[5]) / 255.0f * 1000.0f, true, false);
            e.appliedDeformZones[5] = d.deformZones[5];
        }
        for (int i = 0; i < 8; ++i) {
            if (i == 3 || i == 4 || i == 5) continue;
            e.appliedDeformZones[i] = d.deformZones[i];
        }
    }

    void UpdateCloneDamageProtection(uintptr_t base, EntityState& e) {
        if (!base || e.kind != NetKind::Vehicle || !e.handle.IsValid()) return;
        const bool destroyed = e.health <= 0 ||
            (e.hasDamage && (e.damage.bodyHp <= 0 || e.damage.engHp <= 0));
        const bool protect = !e.isOwner && !destroyed && e.health > 0;
        if (e.damageProtected == protect) return;
        scarlett::abi::SetEntityInvincible(base, e.handle, protect);
        scarlett::abi::SetEntityCanBeDamaged(base, e.handle, !protect);
        e.damageProtected = protect;
    }

    struct ClonePose {
        float x = 0.0f, y = 0.0f, z = 0.0f;
        float yawRad = 0.0f, pitchDeg = 0.0f, rollDeg = 0.0f;
        float velX = 0.0f, velY = 0.0f, velZ = 0.0f;
        float fwdSpeed = 0.0f;
    };

    const CloneSample* GetCloneSample(const EntityState& e, int i) const {
        if (i < 0 || i >= e.cloneSampleCount) return nullptr;
        int idx = (e.cloneSampleNext - e.cloneSampleCount + i) % 4;
        if (idx < 0) idx += 4;
        return &e.cloneSamples[idx];
    }

    static float LerpAngleRad(float a, float b, float t) {
        constexpr float kPi = 3.14159265358979323846f;
        constexpr float kTwoPi = 6.28318530717958647692f;
        float d = std::fmod(b - a + kPi, kTwoPi);
        if (d < 0.0f) d += kTwoPi;
        d -= kPi;
        return a + d * t;
    }

    static float LerpAngleDeg(float a, float b, float t) {
        float d = std::fmod(b - a + 180.0f, 360.0f);
        if (d < 0.0f) d += 360.0f;
        d -= 180.0f;
        return a + d * t;
    }

    static float AngleDiffDeg(float a, float b) {
        float d = std::fmod(b - a + 180.0f, 360.0f);
        if (d < 0.0f) d += 360.0f;
        return std::fabs(d - 180.0f);
    }

    static float AngleDiffRad(float a, float b) {
        constexpr float kPi = 3.14159265358979323846f;
        float d = std::fmod(b - a + kPi, 2.0f * kPi);
        if (d < 0.0f) d += 2.0f * kPi;
        return std::fabs(d - kPi);
    }

    bool EvaluateClonePose(const EntityState& e, ULONGLONG nowMs, ClonePose& pose) const {
        if (e.cloneSampleCount <= 0) {
            if (!e.hasSnapshotState) return false;
            pose.x = e.x; pose.y = e.y; pose.z = e.z;
            pose.yawRad = e.yawRad; pose.pitchDeg = e.pitchDeg; pose.rollDeg = e.rollDeg;
            pose.velX = e.velX; pose.velY = e.velY; pose.velZ = e.velZ;
            pose.fwdSpeed = e.fwdSpeed;
            return true;
        }
        const CloneSample* first = GetCloneSample(e, 0);
        const CloneSample* last = GetCloneSample(e, e.cloneSampleCount - 1);
        if (!first || !last) return false;
        const ULONGLONG renderMs = nowMs > kCloneInterpDelayMs ? nowMs - kCloneInterpDelayMs : 0ULL;
        const CloneSample* a = first;
        const CloneSample* b = first;
        if (renderMs <= first->arrivalMs) {
            a = b = first;
        } else if (renderMs >= last->arrivalMs) {
            a = b = last;
            const ULONGLONG age = renderMs - last->arrivalMs;
            const ULONGLONG extrapMs = (std::min)(age, kCloneMaxExtrapMs);
            const float extSec = static_cast<float>(extrapMs) / 1000.0f;
            const float decay = (age > kCloneMaxExtrapMs)
                ? 0.0f
                : (1.0f - static_cast<float>(age) / static_cast<float>(kCloneMaxExtrapMs));
            pose.x = last->x + last->velX * extSec;
            pose.y = last->y + last->velY * extSec;
            pose.z = last->z + last->velZ * extSec;
            pose.yawRad = last->yawRad;
            pose.pitchDeg = last->pitchDeg;
            pose.rollDeg = last->rollDeg;
            pose.velX = last->velX * decay;
            pose.velY = last->velY * decay;
            pose.velZ = last->velZ * decay;
            pose.fwdSpeed = last->fwdSpeed * decay;
            return true;
        } else {
            for (int i = 1; i < e.cloneSampleCount; ++i) {
                const CloneSample* s = GetCloneSample(e, i);
                if (s && renderMs <= s->arrivalMs) {
                    a = GetCloneSample(e, i - 1);
                    b = s;
                    break;
                }
            }
            if (!a || !b) a = b = last;
        }
        const ULONGLONG span = (b->arrivalMs > a->arrivalMs) ? (b->arrivalMs - a->arrivalMs) : 0ULL;
        const float t = span == 0ULL
            ? 1.0f
            : static_cast<float>((std::min)(renderMs - a->arrivalMs, span)) / static_cast<float>(span);
        pose.x = a->x + (b->x - a->x) * t;
        pose.y = a->y + (b->y - a->y) * t;
        pose.z = a->z + (b->z - a->z) * t;
        pose.yawRad = LerpAngleRad(a->yawRad, b->yawRad, t);
        pose.pitchDeg = LerpAngleDeg(a->pitchDeg, b->pitchDeg, t);
        pose.rollDeg = LerpAngleDeg(a->rollDeg, b->rollDeg, t);
        pose.velX = a->velX + (b->velX - a->velX) * t;
        pose.velY = a->velY + (b->velY - a->velY) * t;
        pose.velZ = a->velZ + (b->velZ - a->velZ) * t;
        pose.fwdSpeed = a->fwdSpeed + (b->fwdSpeed - a->fwdSpeed) * t;
        return true;
    }

    void ApplyCloneState(uintptr_t base, NativeHandle localPed, NativeHandle localVehicle, ULONGLONG nowMs) {
        NativeHandle enteringVehicle{};
        if (base && localPed.IsValid()) {
            enteringVehicle = scarlett::abi::GetVehiclePedIsEntering(base, localPed);
        }
        for (auto& kv : byNet_) {
            EntityState& e = kv.second;
            if (e.isOwner || !e.created || !e.hasServerState) continue;
            if (pendingClaims_.count(e.netId) != 0) continue;
            if (!e.handle.IsValid()) continue;
            if (!ValidateHandle(base, e)) {
                if (e.handle != localPed && e.handle != localVehicle) {
                    auto h = byHandle_.find(MakeHandleKey(e.handle));
                    if (h != byHandle_.end() && h->second == e.netId) byHandle_.erase(h);
                    e.handle = NativeHandle{};
                    e.damageProtected = false;
                    e.nextCreateMs = 0;
                }
                continue;
            }
            if (e.handle == localPed) continue;
            if (e.kind == NetKind::Vehicle) {
                UpdateCloneDamageProtection(base, e);
                if (e.linkedNetId != 0) {
                    // Linked trailers are driven by RAGE's native attachment. Applying
                    // independent coords/velocity would detach or fight the parent.
                    if (e.health > 0) scarlett::abi::SetEntityHealth(base, e.handle, e.health);
                    continue;
                }
                ClonePose pose{};
                if (!EvaluateClonePose(e, nowMs, pose)) continue;
                const bool localOccupied = localVehicle.IsValid() && e.handle == localVehicle;
                const bool entryGuard =
                    (enteringVehicle.IsValid() && e.handle == enteringVehicle) ||
                    (passengerEntryNetId_ == e.netId && nowMs < passengerEntryGuardUntilMs_);
                const float poseSpeed = std::hypot(pose.velX, pose.velY);
                scarlett::abi::Vec3 cur = scarlett::abi::GetEntityCoords(base, e.handle, true);
                scarlett::abi::Vec3 curRot = scarlett::abi::GetEntityRotation(base, e.handle, 2);
                const float dx = cur.x - pose.x;
                const float dy = cur.y - pose.y;
                const float dz = cur.z - pose.z;
                const float posErrSq = dx * dx + dy * dy + dz * dz;
                const float posErr = std::sqrt(posErrSq);
                const float angleErr = (std::max)(
                    AngleDiffRad(curRot.z, pose.yawRad),
                    (std::max)(AngleDiffDeg(curRot.x, pose.pitchDeg), AngleDiffDeg(curRot.y, pose.rollDeg)));
                const bool deadZone = poseSpeed < kCloneStopSpeed &&
                    posErr < kCloneStopPosEps &&
                    angleErr < kCloneStopAngleEpsDeg;
                const bool entryPaused = entryGuard && poseSpeed < 0.3f;
                if (!entryPaused && !deadZone) {
                    if (localOccupied) {
                        if (entryGuard) {
                            // While entering a parked car never disturb the entry task.
                            if (poseSpeed >= 0.3f) {
                                scarlett::abi::Vec3 cv = scarlett::abi::GetEntityVelocity(base, e.handle);
                                if (std::fabs(cv.x - pose.velX) > 0.05f ||
                                    std::fabs(cv.y - pose.velY) > 0.05f ||
                                    std::fabs(cv.z - pose.velZ) > 0.05f) {
                                    scarlett::abi::SetEntityVelocity(base, e.handle, pose.velX, pose.velY, pose.velZ);
                                }
                            }
                        } else {
                            // Seated local passenger: the yaw must follow the owner every frame,
                            // otherwise world-space velocity pushes the car sideways.
                            scarlett::abi::SetEntityRotation(
                                base, e.handle, pose.pitchDeg, pose.rollDeg, pose.yawRad, 2);
                            if (posErr > 8.0f) {
                                scarlett::abi::SetEntityCoordsNoOffset(base, e.handle, pose.x, pose.y, pose.z);
                            } else if (posErr > 0.25f) {
                                const scarlett::abi::Vec3 curNow =
                                    scarlett::abi::GetEntityCoords(base, e.handle, true);
                                const float t = 0.30f;
                                scarlett::abi::SetEntityCoordsNoOffset(
                                    base, e.handle,
                                    curNow.x + (pose.x - curNow.x) * t,
                                    curNow.y + (pose.y - curNow.y) * t,
                                    curNow.z + (pose.z - curNow.z) * t);
                            }
                            scarlett::abi::Vec3 cv = scarlett::abi::GetEntityVelocity(base, e.handle);
                            if (std::fabs(cv.x - pose.velX) > 0.05f ||
                                std::fabs(cv.y - pose.velY) > 0.05f ||
                                std::fabs(cv.z - pose.velZ) > 0.05f) {
                                scarlett::abi::SetEntityVelocity(base, e.handle, pose.velX, pose.velY, pose.velZ);
                            }
                        }
                    } else {
                        scarlett::abi::SetEntityCoordsNoOffset(base, e.handle, pose.x, pose.y, pose.z);
                        scarlett::abi::SetEntityRotation(base, e.handle, pose.pitchDeg, pose.rollDeg, pose.yawRad, 2);
                        scarlett::abi::SetEntityVelocity(base, e.handle, pose.velX, pose.velY, pose.velZ);
                        scarlett::abi::SetVehicleForwardSpeed(base, e.handle, pose.fwdSpeed, false);
                    }
                }
                if (e.hasSnapshotState) {
                    scarlett::abi::SetVehicleEngineOn(
                        base, e.handle, (e.stateFlags & kStateFlagEngineOn) != 0, true, false);
                    scarlett::abi::SetVehicleSiren(
                        base, e.handle, (e.stateFlags & kStateFlagSirenOn) != 0);
                }
                if (e.health > 0) scarlett::abi::SetEntityHealth(base, e.handle, e.health);
                ApplyCloneDamage(base, e);
            } else {
                ClonePose pose{};
                if (!EvaluateClonePose(e, nowMs, pose)) pose = ClonePose{e.x, e.y, e.z, e.yawRad, e.pitchDeg, e.rollDeg, e.velX, e.velY, e.velZ, e.fwdSpeed};
                bool inVehicle = scarlett::abi::IsPedInAnyVehicle(base, e.handle);
                if (!inVehicle) {
                    scarlett::abi::SetEntityCoordsNoOffset(base, e.handle, pose.x, pose.y, pose.z);
                    scarlett::abi::SetEntityRotation(base, e.handle, pose.pitchDeg, pose.rollDeg, pose.yawRad, 2);
                    scarlett::abi::SetEntityVelocity(base, e.handle, pose.velX, pose.velY, pose.velZ);
                }
                // Never ClearPedTasksImmediately on a seated ped. Ownership handoff keeps
                // its current vehicle/task state until the placement pass below.
                if (e.health > 0) scarlett::abi::SetEntityHealth(base, e.handle, e.health);
            }
        }
    }

    void SeatEntityPeds(uintptr_t base) {
        for (const auto& kv : byNet_) {
            const EntityState& vehicle = kv.second;
            if (vehicle.kind != NetKind::Vehicle || !ValidateHandle(base, vehicle)) continue;
            for (const auto& seat : vehicle.seats) {
                if (seat.occupantKind != 1 || seat.entityNetId == 0) continue;
                auto childIt = byNet_.find(seat.entityNetId);
                if (childIt == byNet_.end() || childIt->second.kind != NetKind::Ped) continue;
                const EntityState& ped = childIt->second;
                if (!ValidateHandle(base, ped) || ped.handle == vehicle.handle) continue;
                int32_t nativeSeat = static_cast<int32_t>(seat.seat) - 1;
                if (nativeSeat < -1 || nativeSeat > 7) continue;
                if (scarlett::abi::IsPedInAnyVehicle(base, ped.handle)) {
                    NativeHandle curVeh = scarlett::abi::GetVehiclePedIsIn(base, ped.handle);
                    if (curVeh == vehicle.handle && scarlett::abi::GetSeatPedIsUsing(base, ped.handle) == nativeSeat)
                        continue;
                }
                scarlett::abi::SetPedIntoVehicle(base, ped.handle, vehicle.handle, nativeSeat);
            }
        }
    }

    void AttachEntityTrailers(uintptr_t base) {
        for (const auto& parentKv : byNet_) {
            const EntityState& parent = parentKv.second;
            if (parent.kind != NetKind::Vehicle || !ValidateHandle(base, parent)) continue;
            for (const auto& childKv : byNet_) {
                const EntityState& child = childKv.second;
                if (child.kind != NetKind::Vehicle || child.netId == parent.netId ||
                    child.linkedNetId != parent.netId || !ValidateHandle(base, child))
                    continue;
                NativeHandle current{};
                bool has = scarlett::abi::GetVehicleTrailerVehicle(base, parent.handle, current);
                if (!has || current != child.handle) {
                    scarlett::abi::AttachVehicleToTrailer(base, parent.handle, child.handle, 0.0f);
                }
            }
        }
    }

    void SendOwnerSnapshots(uintptr_t base, ULONGLONG nowMs, const std::string& selfId, NativeHandle localVehicle) {
        std::unordered_map<uint32_t, uint32_t> trailerParents;
        for (const auto& kv : byNet_) {
            const EntityState& vehicle = kv.second;
            if (vehicle.kind != NetKind::Vehicle || !ValidateHandle(base, vehicle)) continue;
            NativeHandle trailer{};
            if (!scarlett::abi::GetVehicleTrailerVehicle(base, vehicle.handle, trailer) ||
                !trailer.IsValid())
                continue;
            auto hIt = byHandle_.find(MakeHandleKey(trailer));
            if (hIt == byHandle_.end() || hIt->second == vehicle.netId) continue;
            trailerParents[hIt->second] = vehicle.netId;
        }
        for (auto& kv : byNet_) {
            EntityState& e = kv.second;
            if (!e.isOwner || e.ownerPeerId != selfId || !e.created || !e.handle.IsValid()) continue;
            if (nowMs < e.nextSnapshotMs) continue;
            if (!ValidateHandle(base, e)) continue;
            const bool fast = e.kind == NetKind::Vehicle &&
                (e.origin == NetOrigin::Player ||
                 (localVehicle.IsValid() && e.handle == localVehicle));
            e.nextSnapshotMs = nowMs + (fast ? kOwnerSnapshotIntervalPlayerMs : kOwnerSnapshotIntervalAmbientMs);
            scarlett::net::EntitySnapshot s{};
            s.netId = e.netId;
            s.ownerEpoch = e.ownerEpoch;
            s.sequence = ++e.nextSnapshotSequence;
            scarlett::abi::Vec3 p = scarlett::abi::GetEntityCoords(base, e.handle, true);
            scarlett::abi::Vec3 v = scarlett::abi::GetEntityVelocity(base, e.handle);
            scarlett::abi::Vec3 r = scarlett::abi::GetEntityRotation(base, e.handle, 2);
            s.x = p.x; s.y = p.y; s.z = p.z;
            s.yawRad = scarlett::abi::GetEntityHeading(base, e.handle);
            s.pitchDeg = r.x; s.rollDeg = r.y;
            s.velX = v.x; s.velY = v.y; s.velZ = v.z;
            s.health = e.kind == NetKind::Vehicle
                ? (std::max)(1, scarlett::abi::GetEntityHealth(base, e.handle))
                : scarlett::abi::GetEntityHealth(base, e.handle);
            s.stateFlags = 0;
            s.scenario = e.scenario;
            s.steer = e.steer;
            s.fwdSpeed = e.fwdSpeed;
            auto parent = trailerParents.find(e.netId);
            s.linkedNetId = parent != trailerParents.end() ? parent->second : e.linkedNetId;
            if (e.kind == NetKind::Vehicle) {
                s.stateFlags = (scarlett::abi::GetIsVehicleEngineRunning(base, e.handle) ? kStateFlagEngineOn : 0u) |
                               (scarlett::abi::IsVehicleSirenOn(base, e.handle) ? kStateFlagSirenOn : 0u);
                s.hasSeats = true;
                for (int32_t seat = -1; seat <= 3; ++seat) {
                    NativeHandle occ = scarlett::abi::GetPedInVehicleSeat(base, e.handle, seat);
                    if (!occ.IsValid()) continue;
                    auto hIt = byHandle_.find(MakeHandleKey(occ));
                    if (hIt == byHandle_.end()) continue;
                    auto pIt = byNet_.find(hIt->second);
                    if (pIt == byNet_.end() || pIt->second.kind != NetKind::Ped) continue;
                    scarlett::net::EntitySeatOccupant so{};
                    so.seat = static_cast<int8_t>(seat + 1);
                    so.occupantKind = 1;
                    so.entityNetId = pIt->second.netId;
                    s.seats.push_back(so);
                }
                if (damageSampler_) {
                    scarlett::net::VehicleDamageNode dmg{};
                    if (damageSampler_(e.handle, dmg)) {
                        dmg.vehNetId = e.netId;
                        s.hasDamage = true;
                        s.damage = dmg;
                    }
                }
            }
            if (snapshotFn_) {
                ++snapshotsSentTotal_;
                snapshotFn_(s);
            }
        }
    }

    void UpdateDiagnostics(ULONGLONG nowMs, const std::string& selfId) {
        if (lastRateMs_ == 0) {
            lastRateMs_ = nowMs;
            lastSentTotal_ = snapshotsSentTotal_;
            lastReceivedTotal_ = snapshotsReceivedTotal_;
        } else if (nowMs > lastRateMs_) {
            const ULONGLONG elapsed = nowMs - lastRateMs_;
            if (elapsed >= 1000ULL) {
                diagnostics_.snapshotsSentPerSec = static_cast<uint32_t>(
                    ((snapshotsSentTotal_ - lastSentTotal_) * 1000ULL) / elapsed);
                diagnostics_.snapshotsReceivedPerSec = static_cast<uint32_t>(
                    ((snapshotsReceivedTotal_ - lastReceivedTotal_) * 1000ULL) / elapsed);
                lastSentTotal_ = snapshotsSentTotal_;
                lastReceivedTotal_ = snapshotsReceivedTotal_;
                lastRateMs_ = nowMs;
            }
        }

        diagnostics_.active = active_.load(std::memory_order_acquire);
        diagnostics_.areaHost = areaHostStatus_;
        diagnostics_.areaHostEpoch = areaHostEpoch_;
        diagnostics_.srttMs = latencyMs_;
        diagnostics_.total = static_cast<uint32_t>(byNet_.size());
        diagnostics_.owners = 0;
        diagnostics_.clones = 0;
        diagnostics_.activeAmbient = 0;
        diagnostics_.activePlayer = 0;
        diagnostics_.activeScript = 0;
        for (const auto& kv : byNet_) {
            const EntityState& e = kv.second;
            if (e.isOwner) ++diagnostics_.owners;
            else ++diagnostics_.clones;
            if (e.origin == NetOrigin::Ambient) ++diagnostics_.activeAmbient;
            else if (e.origin == NetOrigin::Player) ++diagnostics_.activePlayer;
            else ++diagnostics_.activeScript;
        }
        diagnostics_.pendingSpawns = static_cast<uint32_t>(pendingSpawnByRequest_.size());
        diagnostics_.pendingClaims = static_cast<uint32_t>(pendingClaims_.size());
        {
            std::lock_guard<std::mutex> lock(inboundMu_);
            publishedDiagnostics_ = diagnostics_;
        }

        if (lastDiscardSummaryMs_ == 0) lastDiscardSummaryMs_ = nowMs;
        if (nowMs >= lastDiscardSummaryMs_ + 5000ULL) {
            const uint64_t totalWindow =
                discardWindowOwner_ + discardWindowEpoch_ + discardWindowSequence_ + discardWindowOther_;
            if (totalWindow > 0) {
                char buf[320];
                std::snprintf(
                    buf, sizeof(buf),
                    "SNAP_DROP summary 5s owner=%llu epoch=%llu sequence=%llu invalid=%llu totals=(%llu,%llu,%llu,%llu)",
                    static_cast<unsigned long long>(discardWindowOwner_),
                    static_cast<unsigned long long>(discardWindowEpoch_),
                    static_cast<unsigned long long>(discardWindowSequence_),
                    static_cast<unsigned long long>(discardWindowOther_),
                    static_cast<unsigned long long>(diagnostics_.snapshotsDiscardedOwner),
                    static_cast<unsigned long long>(diagnostics_.snapshotsDiscardedEpoch),
                    static_cast<unsigned long long>(diagnostics_.snapshotsDiscardedSequence),
                    static_cast<unsigned long long>(diagnostics_.snapshotsDiscardedOther));
                LogEvent(buf);
                discardWindowOwner_ = discardWindowEpoch_ = discardWindowSequence_ = discardWindowOther_ = 0;
            }
            lastDiscardSummaryMs_ = nowMs;
        }

        if (nextSummaryMs_ == 0) nextSummaryMs_ = nowMs + 10000ULL;
        if (diagnostics_.active && !selfId.empty() && nowMs >= nextSummaryMs_) {
            nextSummaryMs_ = nowMs + 10000ULL;
            char buf[420];
            std::snprintf(
                buf, sizeof(buf),
                "SUMMARY 10s entities=%u ambient=%u player=%u script=%u owners=%u clones=%u pendingSpawn=%u pendingClaim=%u permit=(G:%llu Q:%llu R:%llu NS:%llu M:%llu S:%llu TO:%llu) snapTx/s=%u snapRx/s=%u transfers=%llu children=%llu drop=(own:%llu ep:%llu seq:%llu other:%llu) srtt=%.0f areaHost=%d epoch=%d",
                diagnostics_.total, diagnostics_.activeAmbient, diagnostics_.activePlayer,
                diagnostics_.activeScript, diagnostics_.owners, diagnostics_.clones,
                diagnostics_.pendingSpawns, diagnostics_.pendingClaims,
                static_cast<unsigned long long>(diagnostics_.permitGranted),
                static_cast<unsigned long long>(diagnostics_.permitQuota),
                static_cast<unsigned long long>(diagnostics_.permitRateLimit),
                static_cast<unsigned long long>(diagnostics_.permitNotSpawner),
                static_cast<unsigned long long>(diagnostics_.permitModel),
                static_cast<unsigned long long>(diagnostics_.permitScope),
                static_cast<unsigned long long>(diagnostics_.permitTimeout),
                diagnostics_.snapshotsSentPerSec, diagnostics_.snapshotsReceivedPerSec,
                static_cast<unsigned long long>(diagnostics_.ownerTransfers),
                static_cast<unsigned long long>(diagnostics_.childTransfers),
                static_cast<unsigned long long>(diagnostics_.snapshotsDiscardedOwner),
                static_cast<unsigned long long>(diagnostics_.snapshotsDiscardedEpoch),
                static_cast<unsigned long long>(diagnostics_.snapshotsDiscardedSequence),
                static_cast<unsigned long long>(diagnostics_.snapshotsDiscardedOther),
                diagnostics_.srttMs, diagnostics_.areaHost ? 1 : 0, diagnostics_.areaHostEpoch);
            LogEvent(buf);
        }
    }

    mutable std::mutex inboundMu_;
    std::string localPlayerId_;
    std::deque<scarlett::net::SpawnPermit> inboundPermits_;
    std::deque<scarlett::net::EntityCreate> inboundCreates_;
    std::deque<scarlett::net::EntityDespawn> inboundDespawns_;
    std::deque<scarlett::net::EntitySnapshot> inboundSnapshots_;
    std::deque<scarlett::net::OwnerTransfer> inboundTransfers_;

    std::unordered_map<uint32_t, EntityState> byNet_;
    std::unordered_map<HandleKey, uint32_t, HandleKeyHash> byHandle_;
    std::unordered_map<uint32_t, scarlett::net::OwnerTransfer> deferredOwner_;
    std::unordered_map<uint32_t, PendingClaim> pendingClaims_;
    std::unordered_map<uint32_t, PendingSpawn> pendingSpawnByRequest_;
    std::unordered_map<HandleKey, uint32_t, HandleKeyHash> pendingRequestByHandle_;
    std::unordered_map<HandleKey, ULONGLONG, HandleKeyHash> spawnBackoffUntil_;

    SendSpawnReqFn spawnReqFn_;
    SendOwnerClaimFn ownerClaimFn_;
    SendSnapshotFn snapshotFn_;
    LogFn logFn_;
    SampleDamageFn damageSampler_;
    ExternalPedCheckFn externalPedCheckFn_;
    Diagnostics diagnostics_;
    Diagnostics publishedDiagnostics_;
    std::atomic<bool> active_{false};
    NativeHandle localVehicleHandle_{};
    bool areaHostStatus_ = false;
    int areaHostEpoch_ = 0;
    double latencyMs_ = 0.0;
    uint32_t nextRequestId_ = 0;
    ULONGLONG ambientVehicleWindowStartMs_ = 0;
    int ambientVehicleWindowCount_ = 0;
    ULONGLONG ambientPedWindowStartMs_ = 0;
    int ambientPedWindowCount_ = 0;
    ULONGLONG quotaCooldownUntilVehicle_ = 0;
    ULONGLONG quotaCooldownUntilPed_ = 0;
    uint32_t passengerEntryNetId_ = 0;
    ULONGLONG passengerEntryGuardUntilMs_ = 0;
    uint64_t snapshotsSentTotal_ = 0;
    uint64_t snapshotsReceivedTotal_ = 0;
    uint64_t lastSentTotal_ = 0;
    uint64_t lastReceivedTotal_ = 0;
    ULONGLONG lastRateMs_ = 0;
    uint64_t discardWindowOwner_ = 0;
    uint64_t discardWindowEpoch_ = 0;
    uint64_t discardWindowSequence_ = 0;
    uint64_t discardWindowOther_ = 0;
    ULONGLONG lastDiscardSummaryMs_ = 0;
    ULONGLONG nextSummaryMs_ = 0;
};

} // namespace scarlett::entities
