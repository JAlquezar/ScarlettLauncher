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
constexpr int kAmbientSpawnRequestsPerWindow = 6;
constexpr ULONGLONG kOwnerSnapshotIntervalMs = 100ULL;
constexpr ULONGLONG kClaimRetryMs = 700ULL;
constexpr int kClaimMaxAttempts = 6;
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

class EntityReconciler {
public:
    using SendSpawnReqFn = std::function<void(const scarlett::net::EntitySpawnReq&)>;
    using SendOwnerClaimFn = std::function<void(const scarlett::net::OwnerClaimReq&)>;
    using SendSnapshotFn = std::function<void(const scarlett::net::EntitySnapshot&)>;

    void SetSendCallbacks(SendSpawnReqFn spawnFn, SendOwnerClaimFn claimFn, SendSnapshotFn snapshotFn) {
        spawnReqFn_ = std::move(spawnFn);
        ownerClaimFn_ = std::move(claimFn);
        snapshotFn_ = std::move(snapshotFn);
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
        for (const auto& t : transfers) HandleOwnerTransfer(t, selfId);
        for (const auto& d : despawns) HandleDespawn(base, d, localPed, localVehicle);
        for (const auto& s : snapshots) HandleSnapshot(s, selfId);

        if (!base) return;
        ProcessClaimRetries(base, nowMs, selfId);
        ProcessAsyncCreations(base, nowMs, pedTaskTypeId, localPed, localVehicle);
        SeatEntityPeds(base);
        AttachEntityTrailers(base);
        ApplyCloneState(base, localPed, localVehicle);
        SendOwnerSnapshots(base, nowMs, selfId);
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
        ULONGLONG nowMs) {
        (void)base;
        if (!handle.IsValid() || !active_.load(std::memory_order_acquire)) return;
        std::string selfId;
        {
            std::lock_guard<std::mutex> lock(inboundMu_);
            selfId = localPlayerId_;
        }
        if (selfId.empty()) return;
        localVehicleHandle_ = handle;
        auto hIt = byHandle_.find(MakeHandleKey(handle));
        if (hIt != byHandle_.end()) {
            auto eIt = byNet_.find(hIt->second);
            if (eIt != byNet_.end()) {
                EntityState& e = eIt->second;
                if (isDriver && (e.ownerPeerId != selfId || e.origin == NetOrigin::Ambient)) {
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
            if (ambientWindowStartMs_ == 0 || nowMs - ambientWindowStartMs_ >= kAmbientSpawnWindowMs) {
                ambientWindowStartMs_ = nowMs;
                ambientWindowCount_ = 0;
            }
            if (ambientWindowCount_ >= kAmbientSpawnRequestsPerWindow) return false;
            ++ambientWindowCount_;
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
        if (spawnReqFn_) spawnReqFn_(req);
        return true;
    }

    size_t PendingSpawnCount() const { return pendingSpawnByRequest_.size(); }

private:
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
        ULONGLONG nextCreateMs = 0;
        ULONGLONG nextSnapshotMs = 0;
        float x = 0.0f, y = 0.0f, z = 0.0f;
        float yawRad = 0.0f, pitchDeg = 0.0f, rollDeg = 0.0f;
        float velX = 0.0f, velY = 0.0f, velZ = 0.0f;
        float steer = 0.0f, fwdSpeed = 0.0f;
        int32_t health = 0;
        uint32_t stateFlags = 0;
        uint32_t scenario = 0;
        uint32_t linkedNetId = 0;
        std::vector<scarlett::net::EntitySeatOccupant> seats;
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

    bool TryBeginCreate(uintptr_t base, uint32_t netId, ULONGLONG nowMs, int32_t pedTaskTypeId) {
        EntityState* e = nullptr;
        auto it = byNet_.find(netId);
        if (it == byNet_.end()) return false;
        e = &it->second;
        if (!e->created || e->handle.IsValid() || e->isOwner) return false;
        if (nowMs < e->nextCreateMs) return false;
        if (!scarlett::abi::IsModelInCdImage64(base, e->modelHash)) return false;
        if (!scarlett::abi::HasModelLoaded64(base, e->modelHash)) {
            scarlett::abi::RequestModel64(base, e->modelHash);
            return false;
        }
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
            e->nextCreateMs = nowMs + 1000ULL;
            return false;
        }
        e->createTask = task;
        e->createTaskStartMs = nowMs;
        createTaskNetId_ = netId;
        return true;
    }

    void ProcessAsyncCreations(
        uintptr_t base, ULONGLONG nowMs, int32_t pedTaskTypeId,
        NativeHandle localPed, NativeHandle localVehicle) {
        if (createTaskNetId_ != 0) {
            auto it = byNet_.find(createTaskNetId_);
            if (it == byNet_.end()) {
                createTaskNetId_ = 0;
            } else {
                EntityState& e = it->second;
                NativeHandle created{};
                uint8_t state = 0;
                bool done = scarlett::abi::ReadCompletedPedTask(base, e.createTask, created, state);
                if (done) {
                    bool valid = created.IsValid() && created != localPed && created != localVehicle &&
                                 scarlett::abi::DoesEntityExist(base, created) &&
                                 scarlett::abi::GetEntityModel(base, created) == e.modelHash;
                    if (valid && e.kind == NetKind::Vehicle)
                        valid = scarlett::abi::IsModelAVehicle64(base, e.modelHash);
                    if (valid && e.kind == NetKind::Ped)
                        valid = scarlett::abi::IsModelAPed64(base, e.modelHash);
                    if (valid) {
                        e.handle = created;
                        byHandle_[MakeHandleKey(created)] = e.netId;
                        e.createTask = 0;
                        e.nextCreateMs = 0;
                    } else {
                        e.createTask = 0;
                        e.createTaskStartMs = 0;
                        e.nextCreateMs = nowMs + 1000ULL;
                    }
                    createTaskNetId_ = 0;
                } else if (state == 6 || state == 7 ||
                           (e.createTaskStartMs != 0 && nowMs - e.createTaskStartMs > 6000ULL)) {
                    e.createTask = 0;
                    e.createTaskStartMs = 0;
                    e.nextCreateMs = nowMs + 1000ULL;
                    createTaskNetId_ = 0;
                }
            }
        }
        if (createTaskNetId_ != 0) return;
        for (auto& kv : byNet_) {
            EntityState& e = kv.second;
            if (!e.created || e.handle.IsValid() || e.isOwner) continue;
            if (TryBeginCreate(base, e.netId, nowMs, pedTaskTypeId)) return;
        }
    }

    void handlePermitGranted(
        uintptr_t base, const scarlett::net::SpawnPermit& permit,
        const PendingSpawn& pending, ULONGLONG nowMs, const std::string& selfId) {
        (void)base; (void)nowMs;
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
    }

    void ApplyOwnerTransfer(EntityState& e, const scarlett::net::OwnerTransfer& ot, const std::string& selfId) {
        if (ot.ownerEpoch <= e.ownerEpoch) return;
        const uint32_t previousEpoch = e.ownerEpoch;
        const bool wasOwner = e.isOwner;
        bool newOwner = (ot.ownerPeerId == selfId);
        bool ownerChanged = (ot.ownerPeerId != e.ownerPeerId);
        e.ownerPeerId = ot.ownerPeerId;
        e.ownerEpoch = ot.ownerEpoch;
        e.origin = ot.origin;
        e.isOwner = newOwner;
        if (newOwner && (ownerChanged || previousEpoch != e.ownerEpoch || !wasOwner)) {
            e.nextSnapshotSequence = 0;
            e.nextSnapshotMs = 0;
        }
        if (newOwner) {
            pendingClaims_.erase(e.netId);
        }
    }

    void HandlePermit(uintptr_t base, const scarlett::net::SpawnPermit& permit, ULONGLONG nowMs, const std::string& selfId) {
        auto pIt = pendingSpawnByRequest_.find(permit.requestId);
        if (pIt == pendingSpawnByRequest_.end()) return;
        PendingSpawn pending = pIt->second;
        pendingSpawnByRequest_.erase(pIt);
        pendingRequestByHandle_.erase(MakeHandleKey(pending.handle));
        if (permit.result == scarlett::net::SpawnPermitResult::Granted) {
            handlePermitGranted(base, permit, pending, nowMs, selfId);
            return;
        }
        HandleKey key = MakeHandleKey(pending.handle);
        ULONGLONG delay = 750ULL;
        if (permit.result == scarlett::net::SpawnPermitResult::RateLimit ||
            permit.result == scarlett::net::SpawnPermitResult::Quota) {
            delay = (std::min)(6000ULL, 750ULL * static_cast<ULONGLONG>((std::max)(1, static_cast<int>(pending.requestId & 3u))));
        } else if (permit.result == scarlett::net::SpawnPermitResult::NotSpawner ||
                   permit.result == scarlett::net::SpawnPermitResult::Model ||
                   permit.result == scarlett::net::SpawnPermitResult::Scope) {
            delay = 3000ULL;
        }
        spawnBackoffUntil_[key] = nowMs + delay;
    }

    void HandleCreate(uintptr_t base, const scarlett::net::EntityCreate& c, ULONGLONG nowMs, const std::string& selfId) {
        auto it = byNet_.find(c.netId);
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
        (void)base; (void)nowMs;
    }

    void HandleOwnerTransfer(const scarlett::net::OwnerTransfer& ot, const std::string& selfId) {
        auto it = byNet_.find(ot.netId);
        if (it == byNet_.end()) {
            auto d = deferredOwner_.find(ot.netId);
            if (d == deferredOwner_.end() || ot.ownerEpoch >= d->second.ownerEpoch)
                deferredOwner_[ot.netId] = ot;
            return;
        }
        ApplyOwnerTransfer(it->second, ot, selfId);
    }

    void HandleDespawn(uintptr_t base, const scarlett::net::EntityDespawn& d, NativeHandle localPed, NativeHandle localVehicle) {
        auto it = byNet_.find(d.netId);
        if (it == byNet_.end()) {
            deferredOwner_.erase(d.netId);
            pendingClaims_.erase(d.netId);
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
        if (!base || !e.handle.IsValid() || e.handle == localPed || e.handle == localVehicle) return;
        if (!scarlett::abi::DoesEntityExist(base, e.handle)) return;
        if (e.kind == NetKind::Vehicle) {
            NativeHandle h = e.handle;
            scarlett::abi::SafeDeleteVehicle(base, h);
        } else {
            NativeHandle h = e.handle;
            scarlett::abi::SafeDeletePed(base, h);
        }
    }

    void HandleSnapshot(const scarlett::net::EntitySnapshot& s, const std::string& selfId) {
        auto it = byNet_.find(s.netId);
        if (it == byNet_.end()) return;
        EntityState& e = it->second;
        if (e.isOwner) return;
        if (s.ownerEpoch < e.ownerEpoch) return;
        if (s.ownerEpoch == e.ownerEpoch && s.sequence != 0 && s.sequence <= e.lastSequence) return;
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
        if (ownerClaimFn_) ownerClaimFn_(req);
        (void)selfId;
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

    void ApplyCloneState(uintptr_t base, NativeHandle localPed, NativeHandle localVehicle) {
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
                    e.nextCreateMs = 0;
                }
                continue;
            }
            if (e.handle == localPed) continue;
            if (e.kind == NetKind::Vehicle) {
                if (e.linkedNetId != 0) {
                    // Linked trailers are driven by RAGE's native attachment. Applying
                    // independent coords/velocity would detach or fight the parent.
                    if (e.health > 0) scarlett::abi::SetEntityHealth(base, e.handle, e.health);
                    continue;
                }
                scarlett::abi::SetEntityCoordsNoOffset(base, e.handle, e.x, e.y, e.z);
                scarlett::abi::SetEntityRotation(base, e.handle, e.pitchDeg, e.rollDeg, e.yawRad, 2);
                scarlett::abi::SetEntityVelocity(base, e.handle, e.velX, e.velY, e.velZ);
                scarlett::abi::SetVehicleForwardSpeed(base, e.handle, e.fwdSpeed, false);
                if (e.hasSnapshotState) {
                    scarlett::abi::SetVehicleEngineOn(
                        base, e.handle, (e.stateFlags & kStateFlagEngineOn) != 0, true, false);
                    scarlett::abi::SetVehicleSiren(
                        base, e.handle, (e.stateFlags & kStateFlagSirenOn) != 0);
                }
                if (e.health > 0) scarlett::abi::SetEntityHealth(base, e.handle, e.health);
            } else {
                bool inVehicle = scarlett::abi::IsPedInAnyVehicle(base, e.handle);
                if (!inVehicle) {
                    scarlett::abi::SetEntityCoordsNoOffset(base, e.handle, e.x, e.y, e.z);
                    scarlett::abi::SetEntityRotation(base, e.handle, e.pitchDeg, e.rollDeg, e.yawRad, 2);
                    scarlett::abi::SetEntityVelocity(base, e.handle, e.velX, e.velY, e.velZ);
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

    void SendOwnerSnapshots(uintptr_t base, ULONGLONG nowMs, const std::string& selfId) {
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
            e.nextSnapshotMs = nowMs + kOwnerSnapshotIntervalMs;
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
            }
            if (snapshotFn_) snapshotFn_(s);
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
    std::atomic<bool> active_{false};
    NativeHandle localVehicleHandle_{};
    uint32_t nextRequestId_ = 0;
    uint32_t createTaskNetId_ = 0;
    ULONGLONG ambientWindowStartMs_ = 0;
    int ambientWindowCount_ = 0;
};

} // namespace scarlett::entities
