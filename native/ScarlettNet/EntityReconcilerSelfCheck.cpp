// SPDX-License-Identifier: Apache-2.0
// Headless checks for the SNET2 main-thread adoption state machine.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "EntityReconciler.h"

#include <cstdio>
#include <vector>

using namespace scarlett::entities;

static int failures = 0;

static void Check(bool condition, const char* message) {
    if (!condition) {
        std::printf("FAIL %s\n", message);
        ++failures;
    }
}

static scarlett::net::Snet2InboundResults PermitResult(
    uint32_t requestId, uint32_t netId, uint32_t epoch,
    scarlett::net::SpawnPermitResult result,
    scarlett::net::EntityKind kind,
    scarlett::net::EntityOrigin origin) {
    scarlett::net::Snet2InboundResults res{};
    scarlett::net::SpawnPermit permit{};
    permit.requestId = requestId;
    permit.netId = netId;
    permit.ownerEpoch = epoch;
    permit.result = result;
    permit.kind = kind;
    permit.origin = origin;
    res.spawnPermits.push_back(permit);
    return res;
}

int main() {
    Check((scarlett::net::kCapsAllImplemented & scarlett::net::kCapEntityRegistryV1) != 0,
        "EntityRegistryV1 capability advertised");

    {
        EntityReconciler r;
        r.SetLocalPlayerId("local");
        r.SetActive(true);
        std::vector<scarlett::net::EntitySpawnReq> sent;
        r.SetSendCallbacks(
            [&](const scarlett::net::EntitySpawnReq& req) { sent.push_back(req); },
            [](const scarlett::net::OwnerClaimReq&) {},
            [](const scarlett::net::EntitySnapshot&) {});
        NativeHandle handle{10, 20};
        Check(r.RequestSpawnForHandle(
            scarlett::net::EntityKind::Vehicle, scarlett::net::EntityOrigin::Ambient,
            0xABC, 7.0f, 8.0f, 9.0f, 0.5f, handle, 250, 1000),
            "first ambient spawn request queued");
        Check(!r.RequestSpawnForHandle(
            scarlett::net::EntityKind::Vehicle, scarlett::net::EntityOrigin::Ambient,
            0xABC, 7.0f, 8.0f, 9.0f, 0.5f, handle, 250, 1000),
            "duplicate NativeHandle request deduplicated");
        Check(sent.size() == 1, "exactly one spawn request emitted");
        Check(r.PendingSpawnCount() == 1, "request pending is tracked by request id");
        if (!sent.empty()) {
            scarlett::net::Snet2InboundResults res = PermitResult(
                sent[0].requestId, 900, 7, scarlett::net::SpawnPermitResult::Granted,
                scarlett::net::EntityKind::Vehicle, scarlett::net::EntityOrigin::Ambient);
            r.Enqueue(res);
            r.Tick(0, 1100, -1, NativeHandle{}, NativeHandle{}, true);
            uint32_t netId = 0;
            Check(r.TryGetNetIdForHandle(handle, netId) && netId == 900,
                "SPAWN_PERMIT binds the existing native handle");
            scarlett::net::Snet2InboundResults createRes{};
            scarlett::net::EntityCreate create{};
            create.netId = 900;
            create.kind = scarlett::net::EntityKind::Vehicle;
            create.origin = scarlett::net::EntityOrigin::Ambient;
            create.modelHash = 0xABC;
            create.ownerPeerId = "local";
            create.ownerEpoch = 7;
            create.x = 999.0;
            create.y = 999.0;
            create.z = 999.0;
            createRes.entityCreates.push_back(create);
            r.Enqueue(createRes);
            r.Tick(0, 1200, -1, NativeHandle{}, NativeHandle{}, true);
            EntityInfo info{};
            Check(r.TryGetEntityInfo(900, info) && info.isOwner && info.created,
                "ENTITY_CREATE confirms owner scope");
            Check(info.x == 7.0f && info.y == 8.0f && info.z == 9.0f,
                "ENTITY_CREATE does not overwrite local owner transform");
        }
    }

    {
        EntityReconciler r;
        r.SetLocalPlayerId("local");
        r.SetActive(true);
        int sent = 0;
        r.SetSendCallbacks(
            [&](const scarlett::net::EntitySpawnReq&) { ++sent; },
            [](const scarlett::net::OwnerClaimReq&) {},
            [](const scarlett::net::EntitySnapshot&) {});
        for (uint64_t i = 0; i < 10; ++i) {
            NativeHandle handle{100 + i, 200};
            r.RequestSpawnForHandle(
                scarlett::net::EntityKind::Ped, scarlett::net::EntityOrigin::Ambient,
                0x222, 0.0f, 0.0f, 0.0f, 0.0f, handle, 200, 2000);
        }
        Check(sent == kAmbientSpawnRequestsPerWindow,
            "ambient spawn requests are paced to the 3/s per-kind budget");
        int pedSent = sent;
        int vehicleSent = 0;
        r.SetSendCallbacks(
            [&](const scarlett::net::EntitySpawnReq&) { ++vehicleSent; },
            [](const scarlett::net::OwnerClaimReq&) {},
            [](const scarlett::net::EntitySnapshot&) {});
        for (uint64_t i = 0; i < 10; ++i) {
            NativeHandle handle{300 + i, 400};
            r.RequestSpawnForHandle(
                scarlett::net::EntityKind::Vehicle, scarlett::net::EntityOrigin::Ambient,
                0x444, 0.0f, 0.0f, 0.0f, 0.0f, handle, 200, 2000);
        }
        Check(vehicleSent == kAmbientSpawnRequestsPerWindow,
            "vehicle ambient budget is independent from the ped budget");
        Check(pedSent == kAmbientSpawnRequestsPerWindow,
            "ped ambient budget was not consumed by vehicles");
        int playerSent = 0;
        r.SetSendCallbacks(
            [&](const scarlett::net::EntitySpawnReq&) { ++playerSent; },
            [](const scarlett::net::OwnerClaimReq&) {},
            [](const scarlett::net::EntitySnapshot&) {});
        NativeHandle playerHandle{999, 1};
        r.RequestSpawnForHandle(
            scarlett::net::EntityKind::Vehicle, scarlett::net::EntityOrigin::Player,
            0x333, 1.0f, 2.0f, 3.0f, 0.0f, playerHandle, 1000, 2000);
        Check(playerSent == 1, "Origin=Player bypasses the ambient budget");
    }

    {
        EntityReconciler r;
        r.SetLocalPlayerId("local");
        r.SetActive(true);
        int sent = 0;
        r.SetSendCallbacks(
            [&](const scarlett::net::EntitySpawnReq&) { ++sent; },
            [](const scarlett::net::OwnerClaimReq&) {},
            [](const scarlett::net::EntitySnapshot&) {});
        NativeHandle handle{55, 66};
        uint32_t requestId = 0;
        r.SetSendCallbacks(
            [&](const scarlett::net::EntitySpawnReq& req) { ++sent; requestId = req.requestId; },
            [](const scarlett::net::OwnerClaimReq&) {},
            [](const scarlett::net::EntitySnapshot&) {});
        r.RequestSpawnForHandle(
            scarlett::net::EntityKind::Vehicle, scarlett::net::EntityOrigin::Ambient,
            0x444, 0.0f, 0.0f, 0.0f, 0.0f, handle, 100, 3000);
        scarlett::net::Snet2InboundResults res = PermitResult(
            requestId, 0, 0, scarlett::net::SpawnPermitResult::RateLimit,
            scarlett::net::EntityKind::Vehicle, scarlett::net::EntityOrigin::Ambient);
        r.Enqueue(res);
        r.Tick(0, 3100, -1, NativeHandle{}, NativeHandle{}, true);
        int before = sent;
        r.RequestSpawnForHandle(
            scarlett::net::EntityKind::Vehicle, scarlett::net::EntityOrigin::Ambient,
            0x444, 0.0f, 0.0f, 0.0f, 0.0f, handle, 100, 3200);
        Check(sent == before, "RateLimit applies soft backoff before retry");
        Check(r.PendingSpawnCount() == 0, "denied request leaves no pending request");
    }

    {
        EntityReconciler r;
        r.SetLocalPlayerId("local");
        r.SetActive(true);
        scarlett::net::Snet2InboundResults transferOnly{};
        scarlett::net::OwnerTransfer transfer{};
        transfer.netId = 77;
        transfer.ownerEpoch = 2;
        transfer.origin = scarlett::net::EntityOrigin::Player;
        transfer.ownerPeerId = "local";
        transferOnly.ownerTransfers.push_back(transfer);
        r.Enqueue(transferOnly);
        r.Tick(0, 4000, -1, NativeHandle{}, NativeHandle{}, true);

        scarlett::net::Snet2InboundResults createRes{};
        scarlett::net::EntityCreate create{};
        create.netId = 77;
        create.kind = scarlett::net::EntityKind::Vehicle;
        create.origin = scarlett::net::EntityOrigin::Player;
        create.ownerPeerId = "other";
        create.ownerEpoch = 1;
        create.modelHash = 0x555;
        createRes.entityCreates.push_back(create);
        r.Enqueue(createRes);
        r.Tick(0, 4100, -1, NativeHandle{}, NativeHandle{}, true);
        EntityInfo info{};
        Check(r.TryGetEntityInfo(77, info) && info.ownerPeerId == "local" && info.ownerEpoch == 2,
            "OWNER_TRANSFER received before ENTITY_CREATE is retained");

        scarlett::net::Snet2InboundResults stale{};
        scarlett::net::OwnerTransfer old{};
        old.netId = 77;
        old.ownerEpoch = 1;
        old.ownerPeerId = "other";
        old.origin = scarlett::net::EntityOrigin::Player;
        stale.ownerTransfers.push_back(old);
        r.Enqueue(stale);
        r.Tick(0, 4200, -1, NativeHandle{}, NativeHandle{}, true);
        Check(r.TryGetEntityInfo(77, info) && info.ownerPeerId == "local" && info.ownerEpoch == 2,
            "stale OWNER_TRANSFER epoch is ignored");
    }

    {
        EntityReconciler r;
        r.SetLocalPlayerId("local");
        r.SetActive(true);
        r.SetSendCallbacks(
            [](const scarlett::net::EntitySpawnReq&) {},
            [](const scarlett::net::OwnerClaimReq&) {},
            [](const scarlett::net::EntitySnapshot&) {});
        scarlett::net::Snet2InboundResults createRes{};
        scarlett::net::EntityCreate create{};
        create.netId = 88;
        create.kind = scarlett::net::EntityKind::Vehicle;
        create.origin = scarlett::net::EntityOrigin::Ambient;
        create.ownerPeerId = "other";
        create.ownerEpoch = 1;
        create.modelHash = 0x666;
        createRes.entityCreates.push_back(create);
        r.Enqueue(createRes);
        r.Tick(0, 5000, -1, NativeHandle{}, NativeHandle{}, true);

        scarlett::net::Snet2InboundResults snapshotRes{};
        scarlett::net::EntitySnapshot snapshot{};
        snapshot.netId = 88;
        snapshot.ownerEpoch = 1;
        snapshot.sequence = 5;
        snapshotRes.entitySnapshots.push_back(snapshot);
        r.Enqueue(snapshotRes);
        r.Tick(0, 5100, -1, NativeHandle{}, NativeHandle{}, true);

        scarlett::net::Snet2InboundResults transferRes{};
        scarlett::net::OwnerTransfer transfer{};
        transfer.netId = 88;
        transfer.ownerPeerId = "other";
        transfer.ownerEpoch = 2;
        transfer.origin = scarlett::net::EntityOrigin::Ambient;
        transferRes.ownerTransfers.push_back(transfer);
        r.Enqueue(transferRes);
        r.Tick(0, 5200, -1, NativeHandle{}, NativeHandle{}, true);

        scarlett::net::Snet2InboundResults newEpochRes{};
        scarlett::net::EntitySnapshot newEpochSnapshot{};
        newEpochSnapshot.netId = 88;
        newEpochSnapshot.ownerEpoch = 2;
        newEpochSnapshot.sequence = 1;
        newEpochRes.entitySnapshots.push_back(newEpochSnapshot);
        r.Enqueue(newEpochRes);
        r.Tick(0, 5300, -1, NativeHandle{}, NativeHandle{}, true);
        Check(r.GetDiagnostics().snapshotsDiscardedSequence == 0,
            "owner epoch change resets the receiver snapshot sequence gate");
    }

    if (failures != 0) {
        std::printf("ENTITY RECONCILER SELF-CHECK FAILED: %d\n", failures);
        return 1;
    }
    std::printf("ENTITY RECONCILER SELF-CHECK OK\n");
    return 0;
}
