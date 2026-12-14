// SPDX-License-Identifier: Apache-2.0
// Clean-room remote vehicle visual damage & health audit helpers for ScarlettNet.
#pragma once

#include "GameAbi.h"
#include "GameBackend.h"
#include "RemotePeerTypes.h"

#include <cmath>
#include <cstring>

namespace scarlett::peers::detail {

inline void ApplyRemoteVehicleDamageUnlocked(
    uintptr_t base,
    RemotePeer& peer,
    scarlett::backend::IGameBackend* backend) {
    if (!peer.hasVehDamage || !peer.vehicle.IsValid()) return;

    scarlett::backend::VehicleVisualDamageState target{};
    target.engHp = peer.dmgEngHp;
    target.bodyHp = peer.dmgBodyHp;
    target.tyreMask = peer.dmgTyreMask;
    target.doorMask = peer.dmgDoorMask;
    target.winMask = peer.dmgWinMask;
    std::memcpy(target.deformZones, peer.dmgDeformZones, sizeof(target.deformZones));

    scarlett::backend::VehicleVisualDamageState applied{};
    applied.engHp = peer.appliedEngHp;
    applied.bodyHp = peer.appliedBodyHp;
    applied.tyreMask = peer.appliedTyreMask;
    applied.doorMask = peer.appliedDoorMask;
    applied.winMask = peer.appliedWinMask;
    std::memcpy(applied.deformZones, peer.appliedDeformZones, sizeof(applied.deformZones));

    if (backend != nullptr) {
        backend->ApplyVehicleVisualDamageIncremental(peer.vehicle, target, applied);
    } else {
        if (target.engHp >= 990 && target.bodyHp >= 990 &&
            target.tyreMask == 0 && target.doorMask == 0 && target.winMask == 0 &&
            (applied.engHp < 900 || applied.tyreMask != 0 || applied.doorMask != 0 || applied.winMask != 0)) {
            scarlett::abi::SetVehicleFixed(base, peer.vehicle);
            scarlett::abi::ClearVehicleDamage(base, peer.vehicle);
            applied = scarlett::backend::VehicleVisualDamageState{};
        } else {
            if (std::abs(applied.engHp - target.engHp) > 25) {
                scarlett::abi::SetVehicleEngineHealth(base, peer.vehicle, static_cast<float>(target.engHp));
                applied.engHp = target.engHp;
            }
            if (std::abs(applied.bodyHp - target.bodyHp) > 25) {
                scarlett::abi::SetVehicleBodyHealth(base, peer.vehicle, static_cast<float>(target.bodyHp));
                applied.bodyHp = target.bodyHp;
            }
            if (applied.tyreMask != target.tyreMask) {
                for (int32_t w = 0; w < 6; ++w) {
                    uint8_t bit = static_cast<uint8_t>(1u << w);
                    bool wantB = (target.tyreMask & bit) != 0;
                    bool hadB = (applied.tyreMask & bit) != 0;
                    if (wantB && !hadB) scarlett::abi::SetVehicleTyreBurst(base, peer.vehicle, w, true, 1000.0f);
                    else if (!wantB && hadB) scarlett::abi::SetVehicleTyreFixed(base, peer.vehicle, w);
                }
                applied.tyreMask = target.tyreMask;
            }
            if (applied.doorMask != target.doorMask) {
                for (int32_t d = 0; d < 6; ++d) {
                    uint8_t bit = static_cast<uint8_t>(1u << d);
                    if ((target.doorMask & bit) != 0 && (applied.doorMask & bit) == 0) {
                        scarlett::abi::SetVehicleDoorBroken(base, peer.vehicle, d, false);
                    }
                }
                applied.doorMask = target.doorMask;
            }
            if (applied.winMask != target.winMask) {
                for (int32_t w = 0; w < 6; ++w) {
                    uint8_t bit = static_cast<uint8_t>(1u << w);
                    if ((target.winMask & bit) != 0 && (applied.winMask & bit) == 0) {
                        scarlett::abi::SmashVehicleWindow(base, peer.vehicle, w);
                    }
                }
                applied.winMask = target.winMask;
            }
        }
    }

    peer.appliedEngHp = applied.engHp;
    peer.appliedBodyHp = applied.bodyHp;
    peer.appliedTyreMask = applied.tyreMask;
    peer.appliedDoorMask = applied.doorMask;
    peer.appliedWinMask = applied.winMask;
    std::memcpy(peer.appliedDeformZones, applied.deformZones, sizeof(peer.appliedDeformZones));
}

inline void AuditRemoteVehicleHealthUnlocked(
    uintptr_t base,
    RemotePeer& peer,
    ULONGLONG nowMs,
    scarlett::backend::IGameBackend* backend) {
    if (peer.vehicleIsShared || peer.seat != 0 || !peer.vehicle.IsValid()) return;
    if (scarlett::abi::ElapsedMs(nowMs, peer.lastVehDmgAuditMs) < 500ULL) return;
    peer.lastVehDmgAuditMs = nowMs;

    float curEng = scarlett::abi::GetVehicleEngineHealth(base, peer.vehicle);
    float curBody = scarlett::abi::GetVehicleBodyHealth(base, peer.vehicle);
    int32_t expEng = peer.hasVehDamage ? peer.dmgEngHp : 1000;
    int32_t expBody = peer.hasVehDamage ? peer.dmgBodyHp : 1000;
    if ((expEng >= 850 && expBody >= 850) && (curEng < 750.0f || curBody < 750.0f)) {
        if (backend != nullptr) {
            scarlett::backend::VehicleVisualDamageState resetApplied{};
            backend->ResetVehicleVisualDamage(peer.vehicle, resetApplied);
            peer.appliedEngHp = resetApplied.engHp;
            peer.appliedBodyHp = resetApplied.bodyHp;
            peer.appliedTyreMask = resetApplied.tyreMask;
            peer.appliedDoorMask = resetApplied.doorMask;
            peer.appliedWinMask = resetApplied.winMask;
            std::memcpy(peer.appliedDeformZones, resetApplied.deformZones, sizeof(peer.appliedDeformZones));
        } else {
            scarlett::abi::SetVehicleFixed(base, peer.vehicle);
        }
        if (expEng < 990) {
            scarlett::abi::SetVehicleEngineHealth(base, peer.vehicle, static_cast<float>(expEng));
        }
        if (expBody < 990) {
            scarlett::abi::SetVehicleBodyHealth(base, peer.vehicle, static_cast<float>(expBody));
        }
        for (int32_t w = 0; w < 6; ++w) {
            if ((peer.dmgTyreMask & (1u << w)) != 0) {
                scarlett::abi::SetVehicleTyreBurst(base, peer.vehicle, w, true, 1000.0f);
            }
        }
        peer.appliedEngHp = expEng;
        peer.appliedBodyHp = expBody;
    } else if (peer.hasVehDamage && std::fabs(curEng - static_cast<float>(expEng)) > 80.0f) {
        scarlett::abi::SetVehicleEngineHealth(base, peer.vehicle, static_cast<float>(expEng));
        peer.appliedEngHp = expEng;
    }
}

}  // namespace scarlett::peers::detail
