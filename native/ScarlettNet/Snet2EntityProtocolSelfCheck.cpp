// SPDX-License-Identifier: Apache-2.0
// Standalone wire check for the Commit 1 entity registry protocol.
// Build/run manually with MSVC; it is not part of the ScarlettNet.asi target.
#include "Snet2Protocol.h"

#include <cassert>
#include <cstdio>
#include <vector>

using namespace scarlett::net;

static bool Eq(const std::vector<uint8_t>& a, std::initializer_list<uint8_t> b) {
    return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin());
}

int main() {
    EntityDespawn d{};
    d.netId = 0x11223344u;
    d.reason = EntityDespawnReason::AmbientNoScope;
    if (!Eq(wire::EncodeEntityDespawn(d), {0x44,0x33,0x22,0x11,0x02,0x00,0x00,0x00})) return 1;

    SpawnPermit p{};
    p.requestId = 0x01020304u;
    p.netId = 0xA0B0C0D0u;
    p.ownerEpoch = 7;
    p.result = SpawnPermitResult::Granted;
    p.kind = EntityKind::Ped;
    p.origin = EntityOrigin::Ambient;
    if (!Eq(wire::EncodeSpawnPermit(p), {
        0x04,0x03,0x02,0x01,0xD0,0xC0,0xB0,0xA0,0x07,0x00,0x00,0x00,0x00,0x02,0x01,0x00
    })) return 2;

    OwnerClaimReq c{};
    c.netId = 0x11223344u; c.requestId = 0x55667788u;
    c.reason = OwnerClaimReason::DriverSeat; c.requestedSeat = 0;
    if (!Eq(wire::EncodeOwnerClaimReq(c), {
        0x44,0x33,0x22,0x11,0x88,0x77,0x66,0x55,0x01,0x00,0x00,0x00
    })) return 3;

    EntityCreate ec{};
    ec.netId = 0x12345678u; ec.bucket = 7; ec.kind = EntityKind::Vehicle;
    ec.origin = EntityOrigin::Player; ec.modelHash = 0x1122334455667788ULL;
    ec.ownerPeerId = "pA"; ec.ownerEpoch = 9;
    ec.x = 1.234; ec.y = -5.678; ec.z = 10.0;
    ec.yawRad = 1.2; ec.pitchDeg = 3.5; ec.rollDeg = -2.25;
    ec.velX = 4.5; ec.velY = -1.5; ec.velZ = 0.25;
    ec.health = 173; ec.stateFlags = 5; ec.steer = -0.25f; ec.fwdSpeed = 12.5f;
    ec.linkedNetId = 0x01020304u;
    ec.seats.push_back(EntitySeatOccupant{0, 2, 0, "pA"});
    ec.seats.push_back(EntitySeatOccupant{1, 1, 0xAABBCCDDu, ""});
    ec.metadata = {0xAA, 0xBB, 0xCC};
    ec.hasDamage = true;
    ec.damage.engHp = 900; ec.damage.bodyHp = 950;
    ec.damage.tyreMask = 0x12; ec.damage.doorMask = 0x34; ec.damage.winMask = 0x56;
    for (int i = 0; i < 8; ++i) ec.damage.deformZones[i] = uint8_t(i + 1);
    ec.isTrailer = true;
    std::vector<uint8_t> cw = wire::EncodeEntityCreate(ec);
    if (cw.size() < 72 || cw[20] != 2 || cw[21] != 'p' || cw[22] != 'A' ||
        cw[23] != 9 || cw[11] != 3 || cw[71] != 2) return 4;
    EntityCreate cd{};
    if (!wire::TryDecodeEntityCreate(cw.data(), cw.size(), cd) ||
        cd.netId != ec.netId || cd.kind != ec.kind || cd.ownerPeerId != "pA" ||
        cd.seats.size() != 2 || cd.seats[0].peerId != "pA" ||
        cd.seats[1].entityNetId != 0xAABBCCDDu || cd.metadata != ec.metadata ||
        !cd.hasDamage || cd.isTrailer != true || cd.serverOwned != false) return 5;

    EntitySpawnReq sr{};
    sr.requestId = 7; sr.kind = EntityKind::Ped; sr.origin = EntityOrigin::Ambient;
    sr.flags = 1; sr.modelHash = 0xABCDEF1234567890ULL;
    sr.x = -100.5; sr.y = 200.25; sr.z = 3.5;
    sr.headingRad = 1.25; sr.health = 200; sr.metadata = {9, 8, 7};
    std::vector<uint8_t> sw = wire::EncodeEntitySpawnReq(sr);
    if (sw.size() != 41) return 6;
    EntitySpawnReq sd{};
    if (!wire::TryDecodeEntitySpawnReq(sw.data(), sw.size(), sd) ||
        sd.modelHash != sr.modelHash || sd.metadata != sr.metadata ||
        std::fabs(sd.headingRad - sr.headingRad) > 0.001) return 7;

    EntitySnapshot snap{};
    snap.netId = 1; snap.ownerEpoch = 2; snap.sequence = 3;
    snap.x = 1; snap.y = 2; snap.z = 3; snap.health = 100;
    std::vector<uint8_t> bw = wire::EncodeEntitySnapshot(snap);
    if (bw.size() != 60) return 8;
    EntitySnapshot bd{};
    if (!wire::TryDecodeEntitySnapshot(bw.data(), bw.size(), bd) ||
        bd.hasSeats || bd.hasMetadata || bd.hasDamage) return 9;

    snap.hasSeats = true;
    snap.seats.push_back(EntitySeatOccupant{0, 2, 0, "pB"});
    snap.hasMetadata = true;
    snap.metadata = {0x01, 0x02, 0x03, 0x04};
    snap.hasDamage = true;
    snap.damage.engHp = 700; snap.damage.bodyHp = 800;
    std::vector<uint8_t> fw = wire::EncodeEntitySnapshot(snap);
    EntitySnapshot fd{};
    if (!wire::TryDecodeEntitySnapshot(fw.data(), fw.size(), fd) ||
        !fd.hasSeats || fd.seats.size() != 1 || fd.seats[0].peerId != "pB" ||
        !fd.hasMetadata || fd.metadata != snap.metadata ||
        !fd.hasDamage || fd.damage.engHp != 700) return 10;

    std::printf("SNET2 ENTITY PROTOCOL SELF-CHECK OK\n");
    return 0;
}
