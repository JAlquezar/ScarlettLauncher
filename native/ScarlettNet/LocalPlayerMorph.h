// SPDX-License-Identifier: Apache-2.0
// Clean-room local player morph/outfit & spawn helpers extracted from ScarlettNet.cpp.
#pragma once

#include "GameAbi.h"

#include <cstdint>
#include <cstdio>
#include <map>
#include <string>
#include <vector>

namespace scarlett::morph {

struct PendingModelSpawn {
    bool active = false;
    std::string name;
    uint64_t modelHash = 0;
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    float heading = 0.0f;
    ULONGLONG startMs = 0;
    uint64_t asyncTaskPtr = 0;
    bool isVehicle = false;
    bool triedObjectFallback = false;
    bool warpInto = false;
};

enum class PlayerMorphPhase {
    None,
    RequestingModel,
    WaitingSpawn,
    WaitingSwap,
};

struct PendingPlayerMorph {
    PlayerMorphPhase phase = PlayerMorphPhase::None;
    uint64_t modelHash = 0;
    std::string label;
    ULONGLONG startMs = 0;
    ULONGLONG lastReqModelMs = 0;
    uint64_t asyncTaskPtr = 0;
    scarlett::abi::NativeHandle spawnedPed{};
    scarlett::abi::NativeHandle oldPed{};
    scarlett::abi::NativeHandle copyOutfitFromPed{};
    scarlett::abi::Vec3 targetPos{};
    float targetHeading = 0.0f;
    bool isRestore = false;
    bool oldPedSettled = false;
    bool quiet = false;  // a resource asked for it, and it is the one that says it
};

struct LocalAppearanceState {
    std::string baseType = "jason";
    std::string modelHash;
    std::map<int, uint32_t> catItems;
    std::vector<uint32_t> restoreQueue;
    float dirt = 0.0f;
    float wetness = 0.0f;
    ULONGLONG nextRestoreMs = 0;
    bool pendingBaseSwitch = false;
};

inline std::string BuildOutfitCsvUnlocked(const LocalAppearanceState& app) {
    std::string csv;
    int count = 0;
    for (const auto& kv : app.catItems) {
        if (kv.second == 0) continue;
        if (!csv.empty()) csv.push_back(',');
        char buf[16];
        std::snprintf(buf, sizeof(buf), "0x%08X", kv.second);
        csv += buf;
        if (++count >= 24) break;
    }
    return csv;
}

inline bool EquipLiveItemOrFallback(
    uintptr_t base,
    scarlett::abi::NativeHandle ped,
    uint32_t itemHash,
    int& outStep,
    uint32_t& outFillRc,
    bool allowCollectionFallback = true) {
    outStep = 0;
    outFillRc = 0;
    if (!base || !ped.IsValid() || itemHash == 0) return false;
    if (scarlett::abi::DressPedLiveItem(base, ped, itemHash, outStep, outFillRc)) return true;
    if (!allowCollectionFallback) return false;
    uint32_t coll = scarlett::abi::RequestOutfitCollection(base);
    if (!scarlett::abi::IsValidOutfitCollection(coll)) return false;
    scarlett::abi::CopyPedOutfitToCollection(base, ped, coll);
    bool ok = false;
    if (scarlett::abi::InsertOutfitCollectionItem(base, coll, itemHash)) {
        ok = scarlett::abi::ForceApplyOutfitAndOverridesFromCollection(base, coll, ped);
        if (!ok) ok = scarlett::abi::ForceApplyOutfitFromCollection(base, coll, ped);
    }
    scarlett::abi::ReleaseOutfitCollection(base, coll);
    return ok;
}

inline bool CopyOutfitBetweenPeds(uintptr_t base, scarlett::abi::NativeHandle src, scarlett::abi::NativeHandle dst) {
    if (!base || !src.IsValid() || !dst.IsValid()) return false;
    uint32_t coll = scarlett::abi::RequestOutfitCollection(base);
    if (!scarlett::abi::IsValidOutfitCollection(coll)) return false;
    bool copied = scarlett::abi::CopyPedOutfitToCollection(base, src, coll);
    bool applied = false;
    if (copied) {
        applied = scarlett::abi::ForceApplyOutfitAndOverridesFromCollection(base, coll, dst);
        if (!applied) {
            applied = scarlett::abi::ForceApplyOutfitFromCollection(base, coll, dst);
        }
    }
    scarlett::abi::ReleaseOutfitCollection(base, coll);
    return applied;
}

inline void ParkStoryProtagonist(uintptr_t base, scarlett::abi::NativeHandle ped) {
    if (!base || !ped.IsValid() || !scarlett::abi::DoesEntityExist(base, ped)) return;
    scarlett::abi::ClearPedTasksImmediately(base, ped);
    scarlett::abi::SetBlockingOfNonTemporaryEvents(base, ped, true);
    scarlett::abi::FreezeEntityPosition(base, ped, true);
    scarlett::abi::SetEntityInvincible(base, ped, true);
    scarlett::abi::SetEntityCollision(base, ped, false, false, false);
    scarlett::abi::SetEntityVisible(base, ped, false);
}

inline void UnparkStoryProtagonist(uintptr_t base, scarlett::abi::NativeHandle ped) {
    if (!base || !ped.IsValid() || !scarlett::abi::DoesEntityExist(base, ped)) return;
    scarlett::abi::SetBlockingOfNonTemporaryEvents(base, ped, false);
    scarlett::abi::FreezeEntityPosition(base, ped, false);
    scarlett::abi::SetEntityInvincible(base, ped, false);
    scarlett::abi::SetEntityCollision(base, ped, true, true, false);
    scarlett::abi::SetEntityVisible(base, ped, true);
}

}  // namespace scarlett::morph
