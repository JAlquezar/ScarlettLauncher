// SPDX-License-Identifier: Apache-2.0
// Clean-room x64 thunk-chained hook for Build 1.0.2.1 (leaves 0x03DE2550 prologue untouched for VISE).
#pragma once

#include "GameAbi.h"
#include <atomic>
#include <cstring>
#include <psapi.h>
#include <windows.h>

namespace scarlett::hook {

using TickCallbackFn = void (*)(uintptr_t gameBase, void* scrVmContext);
using ScriptTickFn = void(__fastcall*)(void* a1, void* a2, void* a3, void* a4);

constexpr size_t kThunkBytes = 16;
inline constexpr uint8_t kScriptTickThunkBytes[kThunkBytes] = {
    0xE9, 0x0B, 0x00, 0x00, 0x00,
    0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC,
};

inline constexpr uint8_t kScriptTickCallBytes[5] = {
    0xE8, 0xEC, 0x04, 0x00, 0x00,
};

inline bool IsReadableExec(const uint8_t* ptr) {
    MEMORY_BASIC_INFORMATION mbi{};
    if (VirtualQuery(ptr, &mbi, sizeof(mbi)) != sizeof(mbi)) return false;
    if (mbi.State != MEM_COMMIT) return false;
    return (mbi.Protect & (PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY)) != 0;
}

inline bool MatchesScriptTickThunk(uintptr_t candidateBase) {
    if (candidateBase < 0x10000) return false;
    const uint8_t* thunkPtr = reinterpret_cast<const uint8_t*>(candidateBase + abi::kRvaScriptTickThunk);
    const uint8_t* callPtr = reinterpret_cast<const uint8_t*>(candidateBase + abi::kRvaScriptTickCallSite);
    if (!IsReadableExec(thunkPtr) || !IsReadableExec(callPtr)) return false;
    return std::memcmp(thunkPtr, kScriptTickThunkBytes, kThunkBytes) == 0 &&
           std::memcmp(callPtr, kScriptTickCallBytes, sizeof(kScriptTickCallBytes)) == 0;
}

inline uintptr_t LocateGameBase() {
    if (MatchesScriptTickThunk(abi::kPreferredBase)) {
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
        if (MatchesScriptTickThunk(base)) {
            return base;
        }
    }
    return 0;
}

class ScriptTickHook {
public:
    bool Install(uintptr_t gameBase, TickCallbackFn callback) {
        if (installed_ || !gameBase || !callback) return false;
        if (!MatchesScriptTickThunk(gameBase)) return false;

        gameBase_ = gameBase;
        callback_ = callback;
        target_ = reinterpret_cast<uint8_t*>(gameBase + abi::kRvaScriptTickThunk);
        std::memcpy(saved_, target_, kThunkBytes);
        s_instance_ = this;

        DWORD oldProtect = 0;
        if (!VirtualProtect(target_, kThunkBytes, PAGE_EXECUTE_READWRITE, &oldProtect)) {
            s_instance_ = nullptr;
            target_ = nullptr;
            return false;
        }

        WriteAbsJump(target_, reinterpret_cast<uintptr_t>(&Detour));
        VirtualProtect(target_, kThunkBytes, oldProtect, &oldProtect);
        FlushInstructionCache(GetCurrentProcess(), target_, kThunkBytes);

        installed_ = true;
        return true;
    }

    void Uninstall() {
        if (!installed_) return;
        DWORD oldProtect = 0;
        if (target_ && VirtualProtect(target_, kThunkBytes, PAGE_EXECUTE_READWRITE, &oldProtect)) {
            std::memcpy(target_, saved_, kThunkBytes);
            VirtualProtect(target_, kThunkBytes, oldProtect, &oldProtect);
            FlushInstructionCache(GetCurrentProcess(), target_, kThunkBytes);
        }
        target_ = nullptr;
        s_instance_ = nullptr;
        installed_ = false;
    }

    bool IsInstalled() const { return installed_; }

    bool ConsumeException(DWORD& outCode, uintptr_t& outRva) {
        DWORD code = lastException_.exchange(0);
        if (code == 0) return false;
        outCode = code;
        outRva = lastExceptionRva_.exchange(0);
        return true;
    }

private:
    static bool IsRunnableScriptContext(void* a1) {
        if (!a1) return false;
        const uintptr_t ctxAddr = reinterpret_cast<uintptr_t>(a1);
        if (*reinterpret_cast<const volatile uint8_t*>(ctxAddr + 0x10) != 1) return false;
        const void* owner = *reinterpret_cast<void* const volatile*>(ctxAddr + 0x08);
        if (!owner) return false;
        const uintptr_t ownerAddr = reinterpret_cast<uintptr_t>(owner);
        if (*reinterpret_cast<const volatile uint8_t*>(ownerAddr + 0x344) > 3) return false;
        return *reinterpret_cast<void* const volatile*>(ownerAddr + 0x378) != nullptr;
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

    static DWORD CaptureExceptionRva(EXCEPTION_POINTERS* ep, uintptr_t base, DWORD& outCode, uintptr_t& outRva) {
        outCode = (ep && ep->ExceptionRecord) ? ep->ExceptionRecord->ExceptionCode : 0;
        uintptr_t addr = (ep && ep->ExceptionRecord)
            ? reinterpret_cast<uintptr_t>(ep->ExceptionRecord->ExceptionAddress)
            : 0;
        outRva = (addr >= base) ? (addr - base) : addr;
        return EXCEPTION_EXECUTE_HANDLER;
    }

    static bool TryRunGuarded(
        uintptr_t base,
        void* scrVmContext,
        TickCallbackFn cb,
        DWORD& outExcCode,
        uintptr_t& outExcRva) {
        outExcCode = 0;
        outExcRva = 0;
        __try {
            cb(base, scrVmContext);
            return true;
        } __except (CaptureExceptionRva(GetExceptionInformation(), base, outExcCode, outExcRva)) {
            return false;
        }
    }

    static void __fastcall Detour(void* a1, void* a2, void* a3, void* a4) {
        thread_local bool inDetour = false;
        ScriptTickHook* self = s_instance_;
        if (!inDetour && self && !self->faulted_.load() && self->callback_ && self->installed_ &&
            IsRunnableScriptContext(a1) && abi::GetCurrentScriptHandler(self->gameBase_) != nullptr) {
            inDetour = true;
            DWORD excCode = 0;
            uintptr_t excRva = 0;
            if (!TryRunGuarded(self->gameBase_, a1, self->callback_, excCode, excRva) && excCode != 0) {
                self->lastExceptionRva_.store(excRva);
                self->lastException_.store(excCode);
                self->faulted_.store(true);
            }
            inDetour = false;
        }
        if (self && self->gameBase_) {
            auto nextFn = reinterpret_cast<ScriptTickFn>(self->gameBase_ + abi::kRvaScriptTick);
            nextFn(a1, a2, a3, a4);
        }
    }

    static inline ScriptTickHook* s_instance_ = nullptr;
    uintptr_t gameBase_ = 0;
    uint8_t* target_ = nullptr;
    uint8_t saved_[kThunkBytes]{};
    TickCallbackFn callback_ = nullptr;
    bool installed_ = false;
    std::atomic<bool> faulted_{false};
    std::atomic<DWORD> lastException_{0};
    std::atomic<uintptr_t> lastExceptionRva_{0};
};

}  // namespace scarlett::hook
