// SPDX-License-Identifier: Apache-2.0
// Clean-room Win32 IAT input blocker (GetAsyncKeyState + XInputGetState) and Z-ROX hold integration.
#pragma once

#include <windows.h>

#include <atomic>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <vector>

namespace scarlett::input {

namespace detail {

using GetAsyncKeyStateFn = SHORT(WINAPI*)(int vKey);
using XInputGetStateFn = DWORD(WINAPI*)(DWORD dwUserIndex, void* pState);

struct PatchedSlot {
    uintptr_t* thunkSlot = nullptr;
    uintptr_t origPtr = 0;
};

struct XInputStateLayout {
    DWORD dwPacketNumber;
    WORD wButtons;
    BYTE bLeftTrigger;
    BYTE bRightTrigger;
    SHORT sThumbLX;
    SHORT sThumbLY;
    SHORT sThumbRX;
    SHORT sThumbRY;
};

inline std::mutex& PatchMutex() {
    static std::mutex m;
    return m;
}

inline std::vector<PatchedSlot>& PatchedSlots() {
    static std::vector<PatchedSlot> s;
    return s;
}

inline std::atomic<GetAsyncKeyStateFn> g_origGetAsyncKeyState{nullptr};
inline std::atomic<XInputGetStateFn> g_origXInputGetState{nullptr};
inline std::atomic<bool> g_installed{false};
inline std::atomic<bool> g_captureActive{false};
inline std::atomic<ULONGLONG> g_captureGraceUntilMs{0};
inline std::atomic<bool> g_antiPauseActive{false};
inline std::atomic<bool> g_pauseBlockedNotify{false};
inline std::atomic<ULONGLONG> g_lastPauseToastMs{0};

inline constexpr uintptr_t kLarpTrainerPageAddr = 0x5A524F580000ULL;
inline constexpr uint32_t kLarpTrainerMagic = 0x5A524F58U;

struct LarpTrainerPage {
    volatile LONG magic;
    volatile LONG version;
    volatile LONG buttons;
    volatile LONG menuOpen;
    volatile LONG heartbeat;
};

inline bool IsCaptureOrGrace() {
    if (g_captureActive.load(std::memory_order_acquire)) return true;
    ULONGLONG until = g_captureGraceUntilMs.load(std::memory_order_acquire);
    return until != 0 && GetTickCount64() < until;
}

inline void MarkBlockedPause() {
    ULONGLONG now = GetTickCount64();
    ULONGLONG prev = g_lastPauseToastMs.load(std::memory_order_relaxed);
    if (now - prev >= 2500ULL) {
        g_lastPauseToastMs.store(now, std::memory_order_relaxed);
        g_pauseBlockedNotify.store(true, std::memory_order_release);
    }
}

inline SHORT WINAPI HookedGetAsyncKeyState(int vKey) {
    GetAsyncKeyStateFn orig = g_origGetAsyncKeyState.load(std::memory_order_acquire);
    SHORT raw = orig ? orig(vKey) : ::GetAsyncKeyState(vKey);

    if (IsCaptureOrGrace()) {
        if (vKey == VK_F10) return raw;
        return 0;
    }

    if (g_antiPauseActive.load(std::memory_order_acquire) && (vKey == VK_ESCAPE || vKey == 'P')) {
        if ((raw & 0x8000) != 0) {
            MarkBlockedPause();
        }
        return 0;
    }
    return raw;
}

inline DWORD WINAPI HookedXInputGetState(DWORD dwUserIndex, void* pState) {
    XInputGetStateFn orig = g_origXInputGetState.load(std::memory_order_acquire);
    DWORD rc = orig ? orig(dwUserIndex, pState) : ERROR_DEVICE_NOT_CONNECTED;
    if (rc != ERROR_SUCCESS || pState == nullptr) return rc;

    auto* st = reinterpret_cast<XInputStateLayout*>(pState);
    if (IsCaptureOrGrace()) {
        st->wButtons = 0;
        st->bLeftTrigger = 0;
        st->bRightTrigger = 0;
        st->sThumbLX = 0;
        st->sThumbLY = 0;
        st->sThumbRX = 0;
        st->sThumbRY = 0;
        return rc;
    }

    if (g_antiPauseActive.load(std::memory_order_acquire) && (st->wButtons & 0x0010U) != 0) {
        st->wButtons = static_cast<WORD>(st->wButtons & ~0x0010U);
        MarkBlockedPause();
    }
    return rc;
}

inline bool WriteIatSlot(uintptr_t* slot, uintptr_t newVal, uintptr_t& outOld) {
    if (!slot) return false;
    DWORD oldProt = 0;
    if (!VirtualProtect(slot, sizeof(uintptr_t), PAGE_READWRITE, &oldProt)) {
        return false;
    }
    outOld = *slot;
    *slot = newVal;
    DWORD dummy = 0;
    VirtualProtect(slot, sizeof(uintptr_t), oldProt, &dummy);
    FlushInstructionCache(GetCurrentProcess(), slot, sizeof(uintptr_t));
    return true;
}

}  // namespace detail

inline SHORT RawGetAsyncKeyState(int vKey) {
    static detail::GetAsyncKeyStateFn s_user32Fn = []() -> detail::GetAsyncKeyStateFn {
        HMODULE u32 = GetModuleHandleW(L"user32.dll");
        if (!u32) u32 = LoadLibraryW(L"user32.dll");
        return u32 ? reinterpret_cast<detail::GetAsyncKeyStateFn>(GetProcAddress(u32, "GetAsyncKeyState")) : nullptr;
    }();
    return s_user32Fn ? s_user32Fn(vKey) : ::GetAsyncKeyState(vKey);
}

inline void SetCaptureActive(bool active) {
    bool prev = detail::g_captureActive.exchange(active, std::memory_order_acq_rel);
    if (active || prev) {
        detail::g_captureGraceUntilMs.store(GetTickCount64() + 250ULL, std::memory_order_release);
    }
}

inline void SetAntiPauseActive(bool active) {
    detail::g_antiPauseActive.store(active, std::memory_order_release);
}

inline bool ConsumeBlockedPauseNotify() {
    return detail::g_pauseBlockedNotify.exchange(false, std::memory_order_acq_rel);
}

inline void UpdateLarpTrainerHold(bool holdActive) {
    MEMORY_BASIC_INFORMATION mbi{};
    if (VirtualQuery(reinterpret_cast<LPCVOID>(detail::kLarpTrainerPageAddr), &mbi, sizeof(mbi)) == 0) {
        return;
    }
    if (mbi.State != MEM_COMMIT || (mbi.Protect & (PAGE_GUARD | PAGE_NOACCESS)) != 0) {
        return;
    }
    const DWORD rwMask = PAGE_READWRITE | PAGE_EXECUTE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_WRITECOPY;
    if ((mbi.Protect & rwMask) == 0) {
        return;
    }
    auto* page = reinterpret_cast<detail::LarpTrainerPage*>(detail::kLarpTrainerPageAddr);
    if (static_cast<uint32_t>(page->magic) != detail::kLarpTrainerMagic) {
        return;
    }
    InterlockedExchange(&page->menuOpen, holdActive ? 1L : 0L);
    if (holdActive) {
        InterlockedIncrement(&page->heartbeat);
    }
}

inline void Install() {
    std::lock_guard<std::mutex> lock(detail::PatchMutex());
    if (detail::g_installed.load(std::memory_order_relaxed)) return;

    HMODULE exeMod = GetModuleHandleW(nullptr);
    if (!exeMod) return;
    auto base = reinterpret_cast<uintptr_t>(exeMod);
    auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return;
    auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(base + static_cast<uintptr_t>(dos->e_lfanew));
    if (nt->Signature != IMAGE_NT_SIGNATURE) return;

    const IMAGE_DATA_DIRECTORY& impDir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (impDir.VirtualAddress == 0 || impDir.Size < sizeof(IMAGE_IMPORT_DESCRIPTOR)) return;

    auto* desc = reinterpret_cast<const IMAGE_IMPORT_DESCRIPTOR*>(base + impDir.VirtualAddress);
    for (; desc->Name != 0; ++desc) {
        const char* dllName = reinterpret_cast<const char*>(base + desc->Name);
        if (!dllName) continue;

        bool isUser32 = (_stricmp(dllName, "user32.dll") == 0);
        bool isXInput = (_stricmp(dllName, "xinput1_4.dll") == 0 ||
                         _stricmp(dllName, "xinput9_1_0.dll") == 0 ||
                         _stricmp(dllName, "xinput1_3.dll") == 0);
        if (!isUser32 && !isXInput) continue;

        uintptr_t oftRva = desc->OriginalFirstThunk ? desc->OriginalFirstThunk : desc->FirstThunk;
        if (!oftRva || !desc->FirstThunk) continue;

        auto* oft = reinterpret_cast<const IMAGE_THUNK_DATA64*>(base + oftRva);
        auto* ft = reinterpret_cast<uintptr_t*>(base + desc->FirstThunk);
        for (size_t i = 0; oft[i].u1.AddressOfData != 0 && ft[i] != 0; ++i) {
            if (IMAGE_SNAP_BY_ORDINAL64(oft[i].u1.Ordinal)) continue;
            auto* impByName = reinterpret_cast<const IMAGE_IMPORT_BY_NAME*>(
                base + static_cast<uintptr_t>(oft[i].u1.AddressOfData));
            const char* fnName = impByName->Name;
            if (!fnName) continue;

            if (isUser32 && std::strcmp(fnName, "GetAsyncKeyState") == 0) {
                if (ft[i] != reinterpret_cast<uintptr_t>(&detail::HookedGetAsyncKeyState)) {
                    uintptr_t orig = 0;
                    if (detail::WriteIatSlot(&ft[i], reinterpret_cast<uintptr_t>(&detail::HookedGetAsyncKeyState), orig)) {
                        detail::GetAsyncKeyStateFn expected = nullptr;
                        detail::g_origGetAsyncKeyState.compare_exchange_strong(
                            expected, reinterpret_cast<detail::GetAsyncKeyStateFn>(orig));
                        detail::PatchedSlots().push_back(detail::PatchedSlot{&ft[i], orig});
                    }
                }
            } else if (isXInput && std::strcmp(fnName, "XInputGetState") == 0) {
                if (ft[i] != reinterpret_cast<uintptr_t>(&detail::HookedXInputGetState)) {
                    uintptr_t orig = 0;
                    if (detail::WriteIatSlot(&ft[i], reinterpret_cast<uintptr_t>(&detail::HookedXInputGetState), orig)) {
                        detail::XInputGetStateFn expected = nullptr;
                        detail::g_origXInputGetState.compare_exchange_strong(
                            expected, reinterpret_cast<detail::XInputGetStateFn>(orig));
                        detail::PatchedSlots().push_back(detail::PatchedSlot{&ft[i], orig});
                    }
                }
            }
        }
    }
    detail::g_installed.store(true, std::memory_order_release);
}

inline void Uninstall() {
    detail::g_captureActive.store(false, std::memory_order_release);
    detail::g_captureGraceUntilMs.store(0, std::memory_order_release);
    detail::g_antiPauseActive.store(false, std::memory_order_release);
    UpdateLarpTrainerHold(false);

    std::lock_guard<std::mutex> lock(detail::PatchMutex());
    for (const detail::PatchedSlot& ps : detail::PatchedSlots()) {
        if (ps.thunkSlot && ps.origPtr != 0) {
            uintptr_t dummy = 0;
            detail::WriteIatSlot(ps.thunkSlot, ps.origPtr, dummy);
        }
    }
    detail::PatchedSlots().clear();
    detail::g_installed.store(false, std::memory_order_release);
}

}  // namespace scarlett::input
