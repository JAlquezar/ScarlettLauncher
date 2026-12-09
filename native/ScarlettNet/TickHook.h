// SPDX-License-Identifier: Apache-2.0
// Clean-room x64 trampoline hook for Build 1.0.2.1 script_tick.
#pragma once

#include "GameAbi.h"
#include <atomic>
#include <windows.h>
#include <psapi.h>
#include <cstring>

namespace scarlett::hook {

using TickCallbackFn = void (*)(uintptr_t gameBase);
using ScriptTickFn = void(__fastcall*)(void* a1, void* a2, void* a3, void* a4);

constexpr size_t kPatchLen = 19;
inline constexpr uint8_t kScriptTickPrologue[kPatchLen] = {
    0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54,
    0x56, 0x57, 0x55, 0x53, 0x48, 0x81, 0xEC, 0xD8, 0x04, 0x00, 0x00
};

inline bool MatchesScriptTickPrologue(uintptr_t candidateBase) {
    if (candidateBase < 0x10000) return false;
    const uint8_t* ptr = reinterpret_cast<const uint8_t*>(candidateBase + abi::kRvaScriptTick);
    MEMORY_BASIC_INFORMATION mbi{};
    if (VirtualQuery(ptr, &mbi, sizeof(mbi)) != sizeof(mbi)) return false;
    if (mbi.State != MEM_COMMIT) return false;
    if ((mbi.Protect & (PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY)) == 0) {
        return false;
    }
    return std::memcmp(ptr, kScriptTickPrologue, kPatchLen) == 0;
}

inline uintptr_t LocateGameBase() {
    if (MatchesScriptTickPrologue(abi::kPreferredBase)) {
        return abi::kPreferredBase;
    }

    HMODULE mods[512]{};
    DWORD needed = 0;
    HANDLE proc = GetCurrentProcess();
    if (!EnumProcessModules(proc, mods, sizeof(mods), &needed)) {
        return 0;
    }

    DWORD count = needed / sizeof(HMODULE);
    if (count > 512) count = 512;
    for (DWORD i = 0; i < count; ++i) {
        MODULEINFO mi{};
        if (!GetModuleInformation(proc, mods[i], &mi, sizeof(mi))) continue;
        if (mi.SizeOfImage < 0x08000000) continue;
        uintptr_t base = reinterpret_cast<uintptr_t>(mi.lpBaseOfDll);
        if (MatchesScriptTickPrologue(base)) {
            return base;
        }
    }
    return 0;
}

class ScriptTickHook {
public:
    bool Install(uintptr_t gameBase, TickCallbackFn callback) {
        if (installed_ || !gameBase || !callback) return false;
        if (!MatchesScriptTickPrologue(gameBase)) return false;

        gameBase_ = gameBase;
        callback_ = callback;
        target_ = reinterpret_cast<uint8_t*>(gameBase + abi::kRvaScriptTick);
        std::memcpy(saved_, target_, kPatchLen);

        trampoline_ = static_cast<uint8_t*>(VirtualAlloc(nullptr, 64, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
        if (!trampoline_) return false;

        // Trampoline: original 19 bytes + absolute 64-bit jump to (target + 19)
        std::memcpy(trampoline_, saved_, kPatchLen);
        WriteAbsJump(trampoline_ + kPatchLen, reinterpret_cast<uintptr_t>(target_ + kPatchLen));
        original_ = reinterpret_cast<ScriptTickFn>(trampoline_);

        s_instance_ = this;

        DWORD oldProtect = 0;
        if (!VirtualProtect(target_, kPatchLen, PAGE_EXECUTE_READWRITE, &oldProtect)) {
            VirtualFree(trampoline_, 0, MEM_RELEASE);
            trampoline_ = nullptr;
            s_instance_ = nullptr;
            return false;
        }

        WriteAbsJump(target_, reinterpret_cast<uintptr_t>(&Detour));
        for (size_t i = 14; i < kPatchLen; ++i) {
            target_[i] = 0x90;  // NOP pad remaining bytes of prologue
        }
        VirtualProtect(target_, kPatchLen, oldProtect, &oldProtect);
        FlushInstructionCache(GetCurrentProcess(), target_, kPatchLen);

        installed_ = true;
        return true;
    }

    void Uninstall() {
        if (!installed_) return;
        DWORD oldProtect = 0;
        if (target_ && VirtualProtect(target_, kPatchLen, PAGE_EXECUTE_READWRITE, &oldProtect)) {
            std::memcpy(target_, saved_, kPatchLen);
            VirtualProtect(target_, kPatchLen, oldProtect, &oldProtect);
            FlushInstructionCache(GetCurrentProcess(), target_, kPatchLen);
        }
        if (trampoline_) {
            VirtualFree(trampoline_, 0, MEM_RELEASE);
            trampoline_ = nullptr;
        }
        original_ = nullptr;
        target_ = nullptr;
        s_instance_ = nullptr;
        installed_ = false;
    }

    bool IsInstalled() const { return installed_; }
    DWORD ConsumeExceptionCode() { return lastException_.exchange(0); }

private:
    static bool IsRunnableScriptContext(void* a1) {
        if (!a1) return false;
        const uintptr_t ctxAddr = reinterpret_cast<uintptr_t>(a1);
        const uint8_t vmState = *reinterpret_cast<const volatile uint8_t*>(ctxAddr + 0x10);
        if (vmState != 1) return false;
        const void* owner = *reinterpret_cast<void* const volatile*>(ctxAddr + 0x08);
        if (!owner) return false;
        const uint8_t threadState = *reinterpret_cast<const volatile uint8_t*>(reinterpret_cast<uintptr_t>(owner) + 0x344);
        return threadState <= 3;
    }

    static void WriteAbsJump(uint8_t* dst, uintptr_t addr) {
        dst[0] = 0xFF;
        dst[1] = 0x25;
        dst[2] = 0x00;
        dst[3] = 0x00;
        dst[4] = 0x00;
        dst[5] = 0x00;
        std::memcpy(dst + 6, &addr, sizeof(addr));
    }

    static bool TryRunGuarded(uintptr_t base, TickCallbackFn cb, DWORD& outExcCode) {
        outExcCode = 0;
        __try {
            cb(base);
            return true;
        } __except (outExcCode = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) {
            return false;
        }
    }

    static void __fastcall Detour(void* a1, void* a2, void* a3, void* a4) {
        thread_local bool inDetour = false;
        ScriptTickHook* self = s_instance_;
        const bool canRunBridge = !inDetour && self && self->callback_ && self->installed_ && IsRunnableScriptContext(a1);
        if (self && self->original_) {
            self->original_(a1, a2, a3, a4);
        }
        if (canRunBridge) {
            inDetour = true;
            DWORD excCode = 0;
            if (!TryRunGuarded(self->gameBase_, self->callback_, excCode) && excCode != 0) {
                self->lastException_.store(excCode);
            }
            inDetour = false;
        }
    }

    static inline ScriptTickHook* s_instance_ = nullptr;
    uintptr_t gameBase_ = 0;
    uint8_t* target_ = nullptr;
    uint8_t* trampoline_ = nullptr;
    uint8_t saved_[kPatchLen]{};
    ScriptTickFn original_ = nullptr;
    TickCallbackFn callback_ = nullptr;
    bool installed_ = false;
    std::atomic<DWORD> lastException_{0};
};

}  // namespace scarlett::hook
