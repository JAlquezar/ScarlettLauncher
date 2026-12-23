// SPDX-License-Identifier: Apache-2.0
// Clean-room Online Pause (live world without freeze + tab/action guards) and Story Purge
// (suppresses SP dual-wallet drift, protagonist switch wheel, story cutscenes & mission HUD).
#pragma once

#include "GameAbi.h"
#include "InputBlocker.h"

#include <cstdint>

namespace scarlett::backend {

class StoryPurgeController {
public:
    // Verified JOAAT control hashes in RAGE 9 / GTA VI Build 1.0.2.1 PAD namespace
    static constexpr uint32_t kCtrlCharacterWheel = 0x972F8D1EU;  // INPUT_CHARACTER_WHEEL
    static constexpr uint32_t kCtrlSwitchPlayer   = 0x1B4FFDDFU;  // INPUT_SWITCH_PLAYER
    static constexpr uint32_t kCtrlAbility        = 0xCEE12B50U;  // INPUT_SPECIAL_ABILITY
    static constexpr uint32_t kCtrlAbilityPc      = 0x52E60A8BU;  // INPUT_SPECIAL_ABILITY_PC

    void Reset() noexcept {
        perscharPaused_ = false;
        hudSuppressedOnce_ = false;
        lastPurgeMs_ = 0;
        lastHudSyncMs_ = 0;
        lastPauseCheckMs_ = 0;
        wasCutscenePlaying_ = false;
    }

    void Tick(
        uintptr_t base,
        bool gameplayReady,
        bool studioActive,
        bool allowLegacyPause,
        bool allowPartnerSwap,
        uint32_t authoritativeCash,
        bool hasAuthoritativeCash,
        ULONGLONG nowMs,
        bool& outPauseOverlayNotice) {
        outPauseOverlayNotice = false;
        if (!base) return;

        // Keep ScarlettNet script fiber alive even when pause / map UI opens.
        abi::SetThisScriptCanBePaused(base, false);

        if (!allowLegacyPause) {
            if (abi::IsGamePaused(base)) {
                abi::ClearPauseFlags(base);
                if (abi::ElapsedMs(nowMs, lastPauseCheckMs_) >= 1500ULL) {
                    lastPauseCheckMs_ = nowMs;
                    outPauseOverlayNotice = true;
                }
            }
        }

        if (!gameplayReady || studioActive) {
            return;
        }

        // Per-frame Story Purge guards: block SP character switch wheel & pending SP prompts.
        if (!allowPartnerSwap) {
            abi::DisableControlAction(base, 0, kCtrlCharacterWheel, true);
            abi::DisableControlAction(base, 0, kCtrlSwitchPlayer, true);
            if (abi::IsPlayerSwitchInProgress(base)) {
                abi::StopPlayerSwitch(base);
            }
        }
        abi::DisablePendingItemsThisFrame(base);

        // Throttled Story Purge (every 250 ms): mission HUD suppression, SP perschar spawning & wallet sync.
        if (!hudSuppressedOnce_ || abi::ElapsedMs(nowMs, lastPurgeMs_) >= 250ULL) {
            lastPurgeMs_ = nowMs;
            hudSuppressedOnce_ = true;

            if (!allowPartnerSwap && abi::IsSwitchPartnerActive(base)) {
                abi::SetIsSwitchPartnerActive(base, false);
            }

            abi::SetMissionHudTrackerEnabled(base, false);
            abi::SetMissionHudObjectiveVisible(base, false);
            abi::SetMissionHudNotifVisible(base, false);
            abi::SetMissionHudListVisible(base, false);

            if (!perscharPaused_) {
                abi::PauseAllPerscharSpawning(base);
                perscharPaused_ = true;
            }

            if (abi::IsCutscenePlaying(base)) {
                if (!wasCutscenePlaying_) {
                    wasCutscenePlaying_ = true;
                    abi::CloseAllUiApps(base);
                }
            } else {
                wasCutscenePlaying_ = false;
            }
        }

        // Keep SP protagonist wallet aligned with authoritative server cash so dual-wallet SP drift never sticks.
        if (hasAuthoritativeCash && abi::ElapsedMs(nowMs, lastHudSyncMs_) >= 1000ULL) {
            lastHudSyncMs_ = nowMs;
            abi::NativeHandle ped = abi::GetLocalPlayerPed(base);
            if (ped.IsValid()) {
                uint32_t curMoney = abi::GetPedMoney(base, ped);
                if (curMoney != authoritativeCash) {
                    abi::SetPedMoney(base, ped, static_cast<int32_t>(authoritativeCash));
                }
            }
        }
    }

private:
    bool perscharPaused_ = false;
    bool hudSuppressedOnce_ = false;
    bool wasCutscenePlaying_ = false;
    ULONGLONG lastPurgeMs_ = 0;
    ULONGLONG lastHudSyncMs_ = 0;
    ULONGLONG lastPauseCheckMs_ = 0;
};

}  // namespace scarlett::backend
