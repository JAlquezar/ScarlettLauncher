// SPDX-License-Identifier: Apache-2.0
// Concrete IGameBackend implementation for Build 1.0.2.1 (autonomous, zero external runtime dependency).
#pragma once

#include "GameBackend.h"
#include "NativeInvoker.h"
#include "StoryPurge.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace scarlett::backend {

class Backend_Scarlett1021 final : public IGameBackend {
public:
    const char* BackendName() const override { return "Backend_Scarlett1021"; }
    const char* BuildTag() const override { return "1.0.2.1"; }

    bool Initialize(
        uintptr_t gameBase,
        const std::wstring& modDir,
        std::string& outSummary) override {
        gameBase_ = gameBase;
        modDir_ = modDir;
        storyPurge_.Reset();

        aob::SignatureProfile profile{};
        std::wstring sigPath = modDir.empty() ? L"scarlett-signatures.json" : (modDir + L"\\scarlett-signatures.json");
        bool loadedExternalSig = aob::LoadSignatureProfileFromFile(sigPath, profile);
        if (!loadedExternalSig) {
            profile = aob::DefaultBuild1021Profile();
        }
        bool aobOk = aob::ResolveFromProfile(gameBase_, profile, rvas_, outSummary);
        if (loadedExternalSig) {
            outSummary += " [profile:external]";
        } else {
            outSummary += " [profile:builtin]";
        }

        std::wstring dbPath = modDir.empty() ? L"scarlett-nativedb.json" : (modDir + L"\\scarlett-nativedb.json");
        bool loadedDb = invoker_.LoadDatabaseFromFile(dbPath);
        outSummary += loadedDb
            ? (" [nativedb:" + std::to_string(invoker_.EntryCount()) + "]")
            : (" [nativedb:core-fallback(" + std::to_string(invoker_.EntryCount()) + ")]");

        initialized_ = (gameBase_ != 0 && aobOk);
        return initialized_;
    }

    void Shutdown() override {
        UninstallTickHook();
        storyPurge_.Reset();
        initialized_ = false;
        gameBase_ = 0;
    }

    bool IsInitialized() const override { return initialized_; }
    uintptr_t GameBase() const override { return gameBase_; }
    const aob::ResolvedCoreRvas& ResolvedRvas() const override { return rvas_; }

    bool InstallTickHook(hook::TickCallbackFn callback) override {
        if (!gameBase_ || !callback) return false;
        return tickHook_.Install(gameBase_, callback, rvas_.scriptTickThunk);
    }

    void UninstallTickHook() override {
        tickHook_.Uninstall();
    }

    bool ConsumeTickException(DWORD& outCode, uintptr_t& outRva) override {
        return tickHook_.ConsumeException(outCode, outRva);
    }

    INativeInvoker& Invoker() override { return invoker_; }

    bool SampleVehicleVisualDamage(
        abi::NativeHandle veh,
        VehicleVisualDamageState& outState) override {
        outState = VehicleVisualDamageState{};
        if (!gameBase_ || !veh.IsValid() || !abi::DoesEntityExist(gameBase_, veh)) {
            return false;
        }
        outState.engHp = static_cast<int32_t>(abi::GetVehicleEngineHealth(gameBase_, veh));
        outState.bodyHp = static_cast<int32_t>(abi::GetVehicleBodyHealth(gameBase_, veh));

        uint8_t tyres = 0;
        for (int32_t w = 0; w < 8; ++w) {
            if (abi::IsVehicleTyreBurst(gameBase_, veh, w, false)) {
                tyres |= static_cast<uint8_t>(1u << w);
            }
        }
        outState.tyreMask = tyres;

        uint8_t doors = 0;
        for (int32_t d = 0; d < 6; ++d) {
            if (abi::IsVehicleDoorDamaged(gameBase_, veh, d)) {
                doors |= static_cast<uint8_t>(1u << d);
            }
        }
        outState.doorMask = doors;

        uint8_t windows = 0;
        for (int32_t wi = 0; wi < 6; ++wi) {
            if (!abi::IsVehicleWindowIntact(gameBase_, veh, wi)) {
                windows |= static_cast<uint8_t>(1u << wi);
            }
        }
        outState.winMask = windows;

        // Quantize Build 1.0.2.1 vehicle deformation & part-group damage into the 8 compact SNET2 zones.
        auto quantize = [](float v, float scale) -> uint8_t {
            if (!std::isfinite(v) || v <= 0.0f) return 0;
            int q = static_cast<int>(std::lround((std::min)(1.0f, v / scale) * 255.0f));
            return static_cast<uint8_t>((std::max)(0, (std::min)(255, q)));
        };
        float permDeform = abi::GetVehiclePermanentDeformation(gameBase_, veh);
        float bodyLvl = abi::GetVehicleBodyDamageLevel(gameBase_, veh);
        float engLvl = abi::GetVehicleEngineDamageLevel(gameBase_, veh);
        float grpBody = abi::GetVehiclePartGroupDamage(gameBase_, veh, abi::kVehDmgGroupBody);
        float grpEng = abi::GetVehiclePartGroupDamage(gameBase_, veh, abi::kVehDmgGroupEngine);
        float grpTank = abi::GetVehiclePartGroupDamage(gameBase_, veh, abi::kVehDmgGroupPetrolTank);
        bool leftHl = abi::IsLeftHeadlightDamaged(gameBase_, veh);
        bool rightHl = abi::IsRightHeadlightDamaged(gameBase_, veh);

        outState.deformZones[0] = quantize(permDeform, 1.0f);
        outState.deformZones[1] = quantize(bodyLvl, 1.0f);
        outState.deformZones[2] = quantize(engLvl, 1.0f);
        outState.deformZones[3] = quantize(grpBody, 1000.0f);
        outState.deformZones[4] = quantize(grpEng, 1000.0f);
        outState.deformZones[5] = quantize(grpTank, 1000.0f);
        outState.deformZones[6] = leftHl ? 255 : 0;
        outState.deformZones[7] = rightHl ? 255 : 0;
        return true;
    }

    void ApplyVehicleVisualDamageIncremental(
        abi::NativeHandle veh,
        const VehicleVisualDamageState& target,
        VehicleVisualDamageState& applied) override {
        if (!gameBase_ || !veh.IsValid()) return;
        if (target.engHp >= 990 && target.bodyHp >= 990 &&
            target.tyreMask == 0 && target.doorMask == 0 && target.winMask == 0 &&
            (applied.engHp < 900 || applied.tyreMask != 0 || applied.doorMask != 0 || applied.winMask != 0 ||
             applied.deformZones[3] > 20 || applied.deformZones[4] > 20)) {
            ResetVehicleVisualDamage(veh, applied);
            return;
        }

        if (std::abs(applied.engHp - target.engHp) > 25) {
            abi::SetVehicleEngineHealth(gameBase_, veh, static_cast<float>(target.engHp));
            applied.engHp = target.engHp;
        }
        if (std::abs(applied.bodyHp - target.bodyHp) > 25) {
            abi::SetVehicleBodyHealth(gameBase_, veh, static_cast<float>(target.bodyHp));
            applied.bodyHp = target.bodyHp;
        }
        if (applied.tyreMask != target.tyreMask) {
            for (int32_t w = 0; w < 8; ++w) {
                uint8_t bit = static_cast<uint8_t>(1u << w);
                bool wantB = (target.tyreMask & bit) != 0;
                bool hadB = (applied.tyreMask & bit) != 0;
                if (wantB && !hadB) abi::SetVehicleTyreBurst(gameBase_, veh, w, true, 1000.0f);
                else if (!wantB && hadB) abi::SetVehicleTyreFixed(gameBase_, veh, w);
            }
            applied.tyreMask = target.tyreMask;
        }
        if (applied.doorMask != target.doorMask) {
            for (int32_t d = 0; d < 6; ++d) {
                uint8_t bit = static_cast<uint8_t>(1u << d);
                if ((target.doorMask & bit) != 0 && (applied.doorMask & bit) == 0) {
                    abi::SetVehicleDoorBroken(gameBase_, veh, d, false);
                }
            }
            applied.doorMask = target.doorMask;
        }
        if (applied.winMask != target.winMask) {
            for (int32_t wi = 0; wi < 6; ++wi) {
                uint8_t bit = static_cast<uint8_t>(1u << wi);
                if ((target.winMask & bit) != 0 && (applied.winMask & bit) == 0) {
                    abi::SmashVehicleWindow(gameBase_, veh, wi);
                }
            }
            applied.winMask = target.winMask;
        }
        // Incremental RAGE 9 part-group damage sync for zones 3..5 (body / engine / petrol tank)
        if (std::abs(int(target.deformZones[3]) - int(applied.deformZones[3])) > 12) {
            float dmg = (static_cast<float>(target.deformZones[3]) / 255.0f) * 1000.0f;
            abi::SetVehiclePartGroupDamage(gameBase_, veh, abi::kVehDmgGroupBody, dmg, true, false);
            applied.deformZones[3] = target.deformZones[3];
        }
        if (std::abs(int(target.deformZones[4]) - int(applied.deformZones[4])) > 12) {
            float dmg = (static_cast<float>(target.deformZones[4]) / 255.0f) * 1000.0f;
            abi::SetVehiclePartGroupDamage(gameBase_, veh, abi::kVehDmgGroupEngine, dmg, true, false);
            applied.deformZones[4] = target.deformZones[4];
        }
        if (std::abs(int(target.deformZones[5]) - int(applied.deformZones[5])) > 12) {
            float dmg = (static_cast<float>(target.deformZones[5]) / 255.0f) * 1000.0f;
            abi::SetVehiclePartGroupDamage(gameBase_, veh, abi::kVehDmgGroupPetrolTank, dmg, true, false);
            applied.deformZones[5] = target.deformZones[5];
        }
        applied.deformZones[0] = target.deformZones[0];
        applied.deformZones[1] = target.deformZones[1];
        applied.deformZones[2] = target.deformZones[2];
        applied.deformZones[6] = target.deformZones[6];
        applied.deformZones[7] = target.deformZones[7];
    }

    void ResetVehicleVisualDamage(
        abi::NativeHandle veh,
        VehicleVisualDamageState& applied) override {
        if (!gameBase_ || !veh.IsValid()) return;
        abi::SetVehicleFixed(gameBase_, veh);
        abi::ClearVehicleDamage(gameBase_, veh);
        applied = VehicleVisualDamageState{};
    }

    void TickOnlinePauseAndStoryPurge(
        bool gameplayReady,
        bool studioActive,
        bool allowLegacyPause,
        bool allowPartnerSwap,
        uint32_t authoritativeCash,
        bool hasAuthoritativeCash,
        ULONGLONG nowMs,
        bool& outPauseOverlayNotice) override {
        storyPurge_.Tick(
            gameBase_,
            gameplayReady,
            studioActive,
            allowLegacyPause,
            allowPartnerSwap,
            authoritativeCash,
            hasAuthoritativeCash,
            nowMs,
            outPauseOverlayNotice);
    }

    bool IsTickHookInstalled() const { return tickHook_.IsInstalled(); }
    bool IsTickHookWxProtected() const { return tickHook_.IsRelayWxProtected(); }

private:
    uintptr_t gameBase_ = 0;
    std::wstring modDir_;
    bool initialized_ = false;
    aob::ResolvedCoreRvas rvas_{};
    hook::ScriptTickHook tickHook_{};
    BoundedNativeInvoker invoker_{};
    StoryPurgeController storyPurge_{};
};

}  // namespace scarlett::backend
