// SPDX-License-Identifier: Apache-2.0
// Clean-room remote vehicle visual damage & health audit helpers for ScarlettNet.
#pragma once

#include "GameAbi.h"
#include "GameBackend.h"
#include "RemotePeerTypes.h"
#include "SyncTraceLog.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace scarlett::peers::detail {

inline uint8_t ReadActualTyreMask(uintptr_t base, scarlett::abi::NativeHandle veh) {
    if (!base || !veh.IsValid()) return 0;
    uint8_t mask = 0;
    for (int32_t w = 0; w < 8; ++w) {
        if (scarlett::abi::IsVehicleTyreBurst(base, veh, w, false)) {
            mask |= static_cast<uint8_t>(1u << w);
        }
    }
    return mask;
}

inline void ApplyRemoteVehicleDamageUnlocked(
    uintptr_t base,
    RemotePeer& peer,
    scarlett::backend::IGameBackend* backend,
    std::vector<std::string>* outLogs = nullptr) {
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

    const bool wantsReset =
        (target.engHp >= 990 && target.bodyHp >= 990 &&
         target.tyreMask == 0 && target.doorMask == 0 && target.winMask == 0 &&
         (applied.engHp < 900 || applied.tyreMask != 0 || applied.doorMask != 0 || applied.winMask != 0 ||
          applied.deformZones[3] > 20 || applied.deformZones[4] > 20));
    const bool maskOrResetChanged =
        wantsReset ||
        (applied.tyreMask != target.tyreMask) ||
        (applied.doorMask != target.doorMask) ||
        (applied.winMask != target.winMask);
    const bool pendingChange =
        maskOrResetChanged ||
        (std::abs(applied.engHp - target.engHp) > 25) ||
        (std::abs(applied.bodyHp - target.bodyHp) > 25) ||
        (std::abs(int(target.deformZones[3]) - int(applied.deformZones[3])) > 12) ||
        (std::abs(int(target.deformZones[4]) - int(applied.deformZones[4])) > 12) ||
        (std::abs(int(target.deformZones[5]) - int(applied.deformZones[5])) > 12);
    if (!pendingChange) return;

    // RAGE 9 ignores SetVehicleTyreBurst / DoorBroken / SmashWindow / PartGroupDamage while
    // SetEntityInvincible(true) is active; temporarily drop invincibility for damage mutation.
    if (peer.appliedVehInvincible) {
        scarlett::abi::SetEntityInvincible(base, peer.vehicle, false);
        scarlett::abi::SetEntityCanBeDamaged(base, peer.vehicle, true);
    }

    if (backend != nullptr) {
        backend->ApplyVehicleVisualDamageIncremental(peer.vehicle, target, applied);
    } else {
        if (wantsReset) {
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
                for (int32_t w = 0; w < 8; ++w) {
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

    if (peer.appliedVehInvincible) {
        scarlett::abi::SetEntityInvincible(base, peer.vehicle, true);
    }

    peer.appliedEngHp = applied.engHp;
    peer.appliedBodyHp = applied.bodyHp;
    peer.appliedTyreMask = applied.tyreMask;
    peer.appliedDoorMask = applied.doorMask;
    peer.appliedWinMask = applied.winMask;
    std::memcpy(peer.appliedDeformZones, applied.deformZones, sizeof(peer.appliedDeformZones));

    if (maskOrResetChanged) {
        uint8_t actualTyres = ReadActualTyreMask(base, peer.vehicle);
        char logBuf[224];
        std::snprintf(
            logBuf,
            sizeof(logBuf),
            "[veh-dmg-apply] peer=%s netId=0x%08X eng=%d body=%d wantTyres=0x%02X actualTyres=0x%02X doors=0x%02X wins=0x%02X invinc=%d",
            peer.displayName.c_str(),
            peer.vehNetId,
            target.engHp,
            target.bodyHp,
            static_cast<unsigned int>(target.tyreMask),
            static_cast<unsigned int>(actualTyres),
            static_cast<unsigned int>(target.doorMask),
            static_cast<unsigned int>(target.winMask),
            peer.appliedVehInvincible ? 1 : 0);
        if (outLogs != nullptr) {
            outLogs->push_back(logBuf);
        }
        char extraBuf[160];
        std::snprintf(
            extraBuf,
            sizeof(extraBuf),
            "eng=%d body=%d wantT=0x%02X actT=0x%02X d=0x%02X w=0x%02X inv=%d",
            target.engHp,
            target.bodyHp,
            static_cast<unsigned int>(target.tyreMask),
            static_cast<unsigned int>(actualTyres),
            static_cast<unsigned int>(target.doorMask),
            static_cast<unsigned int>(target.winMask),
            peer.appliedVehInvincible ? 1 : 0);
        scarlett::trace::GlobalSyncTrace().Emit(
            "veh_dmg", "apply", peer.id, peer.vehModel, peer.vehNetId,
            peer.targetX, peer.targetY, peer.targetZ, extraBuf);
    }
}

inline void AuditRemoteVehicleHealthUnlocked(
    uintptr_t base,
    RemotePeer& peer,
    ULONGLONG nowMs,
    scarlett::backend::IGameBackend* backend,
    std::vector<std::string>* outLogs = nullptr) {
    if (peer.vehicleIsShared || peer.seat != 0 || !peer.vehicle.IsValid()) return;
    if (scarlett::abi::ElapsedMs(nowMs, peer.lastVehDmgAuditMs) < 500ULL) return;
    peer.lastVehDmgAuditMs = nowMs;

    float curEng = scarlett::abi::GetVehicleEngineHealth(base, peer.vehicle);
    float curBody = scarlett::abi::GetVehicleBodyHealth(base, peer.vehicle);
    int32_t expEng = peer.hasVehDamage ? peer.dmgEngHp : 1000;
    int32_t expBody = peer.hasVehDamage ? peer.dmgBodyHp : 1000;
    if ((expEng >= 850 && expBody >= 850) && (curEng < 750.0f || curBody < 750.0f)) {
        if (peer.appliedVehInvincible) {
            scarlett::abi::SetEntityInvincible(base, peer.vehicle, false);
            scarlett::abi::SetEntityCanBeDamaged(base, peer.vehicle, true);
        }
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
        for (int32_t w = 0; w < 8; ++w) {
            if ((peer.dmgTyreMask & (1u << w)) != 0) {
                scarlett::abi::SetVehicleTyreBurst(base, peer.vehicle, w, true, 1000.0f);
            }
        }
        for (int32_t d = 0; d < 6; ++d) {
            if ((peer.dmgDoorMask & (1u << d)) != 0) {
                scarlett::abi::SetVehicleDoorBroken(base, peer.vehicle, d, false);
            }
        }
        for (int32_t wi = 0; wi < 6; ++wi) {
            if ((peer.dmgWinMask & (1u << wi)) != 0) {
                scarlett::abi::SmashVehicleWindow(base, peer.vehicle, wi);
            }
        }
        if (peer.appliedVehInvincible) {
            scarlett::abi::SetEntityInvincible(base, peer.vehicle, true);
        }
        peer.appliedEngHp = expEng;
        peer.appliedBodyHp = expBody;
        peer.appliedTyreMask = peer.dmgTyreMask;
        peer.appliedDoorMask = peer.dmgDoorMask;
        peer.appliedWinMask = peer.dmgWinMask;
    } else if (peer.hasVehDamage && std::fabs(curEng - static_cast<float>(expEng)) > 80.0f) {
        if (peer.appliedVehInvincible) {
            scarlett::abi::SetEntityInvincible(base, peer.vehicle, false);
            scarlett::abi::SetEntityCanBeDamaged(base, peer.vehicle, true);
        }
        scarlett::abi::SetVehicleEngineHealth(base, peer.vehicle, static_cast<float>(expEng));
        if (peer.appliedVehInvincible) {
            scarlett::abi::SetEntityInvincible(base, peer.vehicle, true);
        }
        peer.appliedEngHp = expEng;
    }

    if (peer.hasVehDamage) {
        uint8_t actualTyres = ReadActualTyreMask(base, peer.vehicle);
        if (actualTyres != peer.dmgTyreMask) {
            if (peer.appliedVehInvincible) {
                scarlett::abi::SetEntityInvincible(base, peer.vehicle, false);
                scarlett::abi::SetEntityCanBeDamaged(base, peer.vehicle, true);
            }
            for (int32_t w = 0; w < 8; ++w) {
                uint8_t bit = static_cast<uint8_t>(1u << w);
                bool wantB = (peer.dmgTyreMask & bit) != 0;
                bool hasB = (actualTyres & bit) != 0;
                if (wantB && !hasB) {
                    scarlett::abi::SetVehicleTyreBurst(base, peer.vehicle, w, true, 1000.0f);
                } else if (!wantB && hasB) {
                    scarlett::abi::SetVehicleTyreFixed(base, peer.vehicle, w);
                }
            }
            if (peer.appliedVehInvincible) {
                scarlett::abi::SetEntityInvincible(base, peer.vehicle, true);
            }
            uint8_t afterTyres = ReadActualTyreMask(base, peer.vehicle);
            peer.appliedTyreMask = afterTyres;

            if (scarlett::abi::ElapsedMs(nowMs, peer.lastVehDmgAuditLogMs) >= 3000ULL) {
                peer.lastVehDmgAuditLogMs = nowMs;
                char auditBuf[200];
                std::snprintf(
                    auditBuf,
                    sizeof(auditBuf),
                    "[veh-dmg-audit] peer=%s netId=0x%08X wantTyres=0x%02X before=0x%02X after=0x%02X invinc=%d",
                    peer.displayName.c_str(),
                    peer.vehNetId,
                    static_cast<unsigned int>(peer.dmgTyreMask),
                    static_cast<unsigned int>(actualTyres),
                    static_cast<unsigned int>(afterTyres),
                    peer.appliedVehInvincible ? 1 : 0);
                if (outLogs != nullptr) {
                    outLogs->push_back(auditBuf);
                }
                char extraBuf[128];
                std::snprintf(
                    extraBuf,
                    sizeof(extraBuf),
                    "wantT=0x%02X before=0x%02X after=0x%02X inv=%d",
                    static_cast<unsigned int>(peer.dmgTyreMask),
                    static_cast<unsigned int>(actualTyres),
                    static_cast<unsigned int>(afterTyres),
                    peer.appliedVehInvincible ? 1 : 0);
                scarlett::trace::GlobalSyncTrace().Emit(
                    "veh_dmg", "audit", peer.id, peer.vehModel, peer.vehNetId,
                    peer.targetX, peer.targetY, peer.targetZ, extraBuf);
            }
        }
    }
}

}  // namespace scarlett::peers::detail
