// SPDX-License-Identifier: Apache-2.0
// Clean-room Layer 1 pluggable backend & bounded native invoker interfaces for ScarlettNet.
#pragma once

#include "AobScanner.h"
#include "GameAbi.h"
#include "TickHook.h"

#include <cstdint>
#include <functional>
#include <string>

namespace scarlett::backend {

struct VehicleVisualDamageState {
    int32_t engHp = 1000;
    int32_t bodyHp = 1000;
    uint8_t tyreMask = 0;
    uint8_t doorMask = 0;
    uint8_t winMask = 0;
    uint8_t deformZones[8]{};
};

struct NativeInvokeRequest {
    uint64_t hash = 0;
    uint64_t args[16]{};
    int32_t argCount = 0;
};

struct NativeInvokeResult {
    bool ok = false;
    int32_t errorCode = 0;
    uint64_t ret[3]{};
};

class INativeInvoker {
public:
    virtual ~INativeInvoker() = default;

    virtual bool LoadDatabaseFromFile(const std::wstring& path) = 0;
    virtual bool LoadDatabaseFromJson(const std::string& json) = 0;
    virtual size_t EntryCount() const = 0;
    virtual bool HasNative(uint64_t hash) const = 0;
    virtual uint64_t ResolveHashByName(const char* name) const = 0;

    virtual bool InvokeImmediate(
        uintptr_t gameBase,
        uint64_t hash,
        const uint64_t* args,
        int32_t argCount,
        uint64_t* outRet) = 0;

    virtual bool EnqueueInvoke(
        const NativeInvokeRequest& req,
        std::function<void(const NativeInvokeResult&)> onComplete) = 0;

    // Drains at most kMaxInvokesPerTick (16) queued requests on the script thread.
    virtual size_t DrainTick(uintptr_t gameBase) = 0;

    virtual int32_t GuidToScriptHandle(abi::NativeHandle h) = 0;
    virtual bool ScriptHandleToGuid(int32_t handle, abi::NativeHandle& out) const = 0;
    virtual void ReleaseScriptHandle(int32_t handle) = 0;
};

class IGameBackend {
public:
    virtual ~IGameBackend() = default;

    virtual const char* BackendName() const = 0;
    virtual const char* BuildTag() const = 0;

    virtual bool Initialize(
        uintptr_t gameBase,
        const std::wstring& modDir,
        std::string& outSummary) = 0;

    virtual void Shutdown() = 0;
    virtual bool IsInitialized() const = 0;
    virtual uintptr_t GameBase() const = 0;
    virtual const aob::ResolvedCoreRvas& ResolvedRvas() const = 0;

    virtual bool InstallTickHook(hook::TickCallbackFn callback) = 0;
    virtual void UninstallTickHook() = 0;
    virtual bool ConsumeTickException(DWORD& outCode, uintptr_t& outRva) = 0;

    virtual INativeInvoker& Invoker() = 0;

    virtual bool SampleVehicleVisualDamage(
        abi::NativeHandle veh,
        VehicleVisualDamageState& outState) = 0;

    virtual void ApplyVehicleVisualDamageIncremental(
        abi::NativeHandle veh,
        const VehicleVisualDamageState& target,
        VehicleVisualDamageState& applied) = 0;

    virtual void ResetVehicleVisualDamage(
        abi::NativeHandle veh,
        VehicleVisualDamageState& applied) = 0;

    virtual void TickOnlinePauseAndStoryPurge(
        bool gameplayReady,
        bool studioActive,
        bool allowLegacyPause,
        bool allowPartnerSwap,
        uint32_t authoritativeCash,
        bool hasAuthoritativeCash,
        ULONGLONG nowMs,
        bool& outPauseOverlayNotice) = 0;
};

}  // namespace scarlett::backend
