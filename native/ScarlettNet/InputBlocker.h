// SPDX-License-Identifier: Apache-2.0
// Clean-room Win32 IAT input blocker (GetAsyncKeyState + XInputGetState) and Z-ROX hold integration.
#pragma once

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <string>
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

// ---- What a page of a resource holds.

inline std::atomic<bool> g_pageKeys{false}, g_pageMouse{false};
inline std::atomic<bool> g_pagePointer{false};  // the cursor of Windows belongs to the page
inline std::atomic<uint32_t> g_mouseHeld{0}, g_keysHeld{0};
/// Keys that were down when the page let go: the game does not hear them until they are pressed again.
inline std::atomic<bool> g_stale[256];
/// The same for the buttons of each gamepad: closing a page with B is not an order for the game.
inline std::atomic<uint32_t> g_stalePad[4];
/// A page in the phone of the game only takes the keys of the phone, so that the player can walk meanwhile. Which ones they are: see NuiPhoneKeys.h.
inline std::atomic<bool> g_phoneHeld{false};
inline std::atomic<uint8_t> g_phoneKeys[256];
/// The buttons of the phone: the cross, A and B.
inline constexpr uint32_t kPhoneButtons = 0x300FU;

inline bool HeldByPhone(int vKey) { return vKey > 0 && vKey < 256 && g_phoneHeld.load(std::memory_order_acquire) && g_phoneKeys[vKey].load(std::memory_order_relaxed) != 0; }

/// The key that is being pressed for the player in the title of the game, that waits for one behind the loading screen. 0: none. See NuiArrival.h.
inline std::atomic<int> g_knock{0};

inline bool IsMouseKey(int vKey) { return vKey == VK_LBUTTON || vKey == VK_RBUTTON || vKey == VK_MBUTTON || vKey == VK_XBUTTON1 || vKey == VK_XBUTTON2; }
/// Whether the page keeps this key from the game.
inline bool HeldByPage(int vKey, SHORT raw) {
    if (vKey <= 0 || vKey > 255) return false;
    if (IsMouseKey(vKey) ? g_pageMouse.load(std::memory_order_acquire) : g_pageKeys.load(std::memory_order_acquire) || HeldByPhone(vKey)) return true;
    if (!g_stale[vKey].load(std::memory_order_relaxed)) return false;
    if ((raw & 0x8000) != 0) return true;
    g_stale[vKey].store(false, std::memory_order_relaxed);
    return false;
}

/// The functions of Windows themselves, never through imports that may have been redirected.
struct RealUser32 {
    decltype(&::GetRawInputData) rawData;
    decltype(&::GetRawInputBuffer) rawBuffer;
    decltype(&::ClipCursor) clip;
    decltype(&::SetCursorPos) place;
    decltype(&::ShowCursor) show;
    decltype(&::SetCursor) set;
    decltype(&::GetCursorPos) where;
};
/// Not constant only for the checks, that must not move the mouse of anybody.
inline RealUser32& Real() {
    static RealUser32 real = [] {
        const HMODULE u = GetModuleHandleW(L"user32.dll");
        const auto at = [u](const char* name) { return reinterpret_cast<void*>(GetProcAddress(u, name)); };
        return RealUser32{reinterpret_cast<decltype(&::GetRawInputData)>(at("GetRawInputData")), reinterpret_cast<decltype(&::GetRawInputBuffer)>(at("GetRawInputBuffer")),
                          reinterpret_cast<decltype(&::ClipCursor)>(at("ClipCursor")), reinterpret_cast<decltype(&::SetCursorPos)>(at("SetCursorPos")),
                          reinterpret_cast<decltype(&::ShowCursor)>(at("ShowCursor")), reinterpret_cast<decltype(&::SetCursor)>(at("SetCursor")),
                          reinterpret_cast<decltype(&::GetCursorPos)>(at("GetCursorPos"))};
    }();
    return real;
}

/// What the game asked of the cursor meanwhile, to give it back.
struct CursorWishes {
    std::mutex mu;
    bool clipAsked = false, clipped = false;
    RECT clip{};
    int count = 0;
};
inline CursorWishes& Wishes() { static CursorWishes w; return w; }

inline void CleanRaw(RAWINPUT& r) {
    if (r.header.dwType == RIM_TYPEMOUSE && g_pageMouse.load(std::memory_order_acquire)) {
        const bool moved = r.data.mouse.lLastX != 0 || r.data.mouse.lLastY != 0 || r.data.mouse.usButtonFlags != 0;
        const USHORT up = r.data.mouse.usButtonFlags & (RI_MOUSE_LEFT_BUTTON_UP | RI_MOUSE_RIGHT_BUTTON_UP | RI_MOUSE_MIDDLE_BUTTON_UP | RI_MOUSE_BUTTON_4_UP | RI_MOUSE_BUTTON_5_UP);
        r.data.mouse.usFlags = MOUSE_MOVE_RELATIVE;
        r.data.mouse.lLastX = r.data.mouse.lLastY = 0;
        r.data.mouse.usButtonFlags = up;  // a button that was down before the page may still be let go
        r.data.mouse.usButtonData = 0;
        if (moved) g_mouseHeld.fetch_add(1, std::memory_order_relaxed);
    } else if (r.header.dwType == RIM_TYPEKEYBOARD) {
        const int vKey = r.data.keyboard.VKey & 0xFF;
        const bool stale = g_stale[vKey].load(std::memory_order_relaxed);
        if ((r.data.keyboard.Flags & RI_KEY_BREAK) != 0) { if (stale) g_stale[vKey].store(false, std::memory_order_relaxed); return; }
        if (!stale && !g_pageKeys.load(std::memory_order_acquire) && !HeldByPhone(vKey)) return;
        r.data.keyboard.VKey = 0xFF;  // the number with which Windows marks a key that is none
        r.data.keyboard.MakeCode = 0;
        r.data.keyboard.Message = WM_NULL;
        g_keysHeld.fetch_add(1, std::memory_order_relaxed);
    }
}
inline UINT WINAPI HookedGetRawInputData(HRAWINPUT h, UINT command, LPVOID data, PUINT size, UINT header) {
    const UINT n = Real().rawData(h, command, data, size, header);
    if (command == RID_INPUT && data && n != UINT(-1) && n >= sizeof(RAWINPUTHEADER)) CleanRaw(*static_cast<RAWINPUT*>(data));
    return n;
}
inline UINT WINAPI HookedGetRawInputBuffer(PRAWINPUT data, PUINT size, UINT header) {
    const UINT n = Real().rawBuffer(data, size, header);
    if (data && n != UINT(-1)) {
        RAWINPUT* r = data;
        for (UINT i = 0; i < n; ++i) {
            CleanRaw(*r);
            r = reinterpret_cast<RAWINPUT*>((reinterpret_cast<uintptr_t>(r) + r->header.dwSize + sizeof(void*) - 1) & ~(sizeof(void*) - 1));
        }
    }
    return n;
}
inline BOOL WINAPI HookedClipCursor(const RECT* rect) {
    if (!g_pagePointer.load(std::memory_order_acquire)) return Real().clip(rect);
    CursorWishes& w = Wishes();
    std::lock_guard<std::mutex> lock(w.mu);
    w.clipAsked = true;
    w.clipped = rect != nullptr;
    if (rect) w.clip = *rect;
    return TRUE;
}
inline BOOL WINAPI HookedSetCursorPos(int x, int y) { return g_pagePointer.load(std::memory_order_acquire) ? TRUE : Real().place(x, y); }
inline int WINAPI HookedShowCursor(BOOL show) {
    if (!g_pagePointer.load(std::memory_order_acquire)) return Real().show(show);
    CursorWishes& w = Wishes();
    std::lock_guard<std::mutex> lock(w.mu);
    return w.count += show ? 1 : -1;
}
inline HCURSOR WINAPI HookedSetCursor(HCURSOR cursor) { return g_pagePointer.load(std::memory_order_acquire) ? ::GetCursor() : Real().set(cursor); }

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

    if (vKey > 0 && vKey == g_knock.load(std::memory_order_acquire)) return static_cast<SHORT>(0x8001);
    if (HeldByPage(vKey, raw)) return 0;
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
    if (IsCaptureOrGrace() || g_pageKeys.load(std::memory_order_acquire)) {
        st->wButtons = 0;
        st->bLeftTrigger = 0;
        st->bRightTrigger = 0;
        st->sThumbLX = 0;
        st->sThumbLY = 0;
        st->sThumbRX = 0;
        st->sThumbRY = 0;
        return rc;
    }
    if (dwUserIndex < 4) if (const uint32_t stale = g_stalePad[dwUserIndex].load(std::memory_order_relaxed); stale != 0) {
        g_stalePad[dwUserIndex].store(stale & st->wButtons, std::memory_order_relaxed);
        st->wButtons = static_cast<WORD>(st->wButtons & ~stale);
    }
    if (g_phoneHeld.load(std::memory_order_acquire)) st->wButtons = static_cast<WORD>(st->wButtons & ~kPhoneButtons);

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

/// The one of Windows, found the first time. The checks put another one here.
inline std::atomic<GetAsyncKeyStateFn> g_rawKeys{nullptr};

}  // namespace detail

inline SHORT RawGetAsyncKeyState(int vKey) {
    detail::GetAsyncKeyStateFn fn = detail::g_rawKeys.load(std::memory_order_acquire);
    if (!fn) {
        HMODULE u32 = GetModuleHandleW(L"user32.dll");
        if (!u32) u32 = LoadLibraryW(L"user32.dll");
        fn = u32 ? reinterpret_cast<detail::GetAsyncKeyStateFn>(GetProcAddress(u32, "GetAsyncKeyState")) : nullptr;
        if (!fn) return 0;
        detail::g_rawKeys.store(fn, std::memory_order_release);
    }
    return fn(vKey);
}

/// A key for our own menus and actions: what is typed in a page is not for them.
inline bool PlayerKeyDown(int vKey) {
    const SHORT raw = RawGetAsyncKeyState(vKey);
    return !detail::HeldByPage(vKey, raw) && (raw & 0x8000) != 0;
}
/// The keyboard and the gamepad are of a page.
inline bool PageHasKeys() { return detail::g_pageKeys.load(std::memory_order_acquire); }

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

namespace detail {

/// Points the imports of one module at the functions above. True when it changed something.
inline bool PatchModule(HMODULE module) {
    const auto base = reinterpret_cast<uintptr_t>(module);
    auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return false;
    auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(base + static_cast<uintptr_t>(dos->e_lfanew));
    if (nt->Signature != IMAGE_NT_SIGNATURE) return false;
    const IMAGE_DATA_DIRECTORY& imports = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (imports.VirtualAddress == 0 || imports.Size < sizeof(IMAGE_IMPORT_DESCRIPTOR)) return false;
    struct Route { bool user32; const char* name; uintptr_t hook; };
    const Route routes[] = {
        {true, "GetAsyncKeyState", reinterpret_cast<uintptr_t>(&HookedGetAsyncKeyState)}, {false, "XInputGetState", reinterpret_cast<uintptr_t>(&HookedXInputGetState)},
        {true, "GetRawInputData", reinterpret_cast<uintptr_t>(&HookedGetRawInputData)}, {true, "GetRawInputBuffer", reinterpret_cast<uintptr_t>(&HookedGetRawInputBuffer)},
        {true, "ClipCursor", reinterpret_cast<uintptr_t>(&HookedClipCursor)}, {true, "SetCursorPos", reinterpret_cast<uintptr_t>(&HookedSetCursorPos)},
        {true, "ShowCursor", reinterpret_cast<uintptr_t>(&HookedShowCursor)}, {true, "SetCursor", reinterpret_cast<uintptr_t>(&HookedSetCursor)}};
    bool changed = false;
    for (auto* d = reinterpret_cast<const IMAGE_IMPORT_DESCRIPTOR*>(base + imports.VirtualAddress); d->Name != 0; ++d) {
        const char* dll = reinterpret_cast<const char*>(base + d->Name);
        const bool user32 = _stricmp(dll, "user32.dll") == 0;
        const bool xinput = _stricmp(dll, "xinput1_4.dll") == 0 || _stricmp(dll, "xinput9_1_0.dll") == 0 || _stricmp(dll, "xinput1_3.dll") == 0;
        const uintptr_t names = d->OriginalFirstThunk ? d->OriginalFirstThunk : d->FirstThunk;
        if ((!user32 && !xinput) || !names || !d->FirstThunk) continue;
        auto* name = reinterpret_cast<const IMAGE_THUNK_DATA64*>(base + names);
        auto* slot = reinterpret_cast<uintptr_t*>(base + d->FirstThunk);
        for (size_t i = 0; name[i].u1.AddressOfData != 0 && slot[i] != 0; ++i) {
            if (IMAGE_SNAP_BY_ORDINAL64(name[i].u1.Ordinal)) continue;
            const char* fn = reinterpret_cast<const IMAGE_IMPORT_BY_NAME*>(base + static_cast<uintptr_t>(name[i].u1.AddressOfData))->Name;
            for (const Route& r : routes) {
                if (r.user32 != user32 || std::strcmp(fn, r.name) != 0 || slot[i] == r.hook) continue;
                uintptr_t before = 0;
                if (!WriteIatSlot(&slot[i], r.hook, before)) continue;
                GetAsyncKeyStateFn noKey = nullptr;
                XInputGetStateFn noPad = nullptr;
                if (r.hook == routes[0].hook) g_origGetAsyncKeyState.compare_exchange_strong(noKey, reinterpret_cast<GetAsyncKeyStateFn>(before));
                if (r.hook == routes[1].hook) g_origXInputGetState.compare_exchange_strong(noPad, reinterpret_cast<XInputGetStateFn>(before));
                PatchedSlots().push_back(PatchedSlot{&slot[i], before});
                changed = true;
            }
        }
    }
    return changed;
}

inline std::wstring LowerPath(HMODULE module) {
    wchar_t path[1024] = {};
    GetModuleFileNameW(module, path, 1023);
    CharLowerW(path);
    return path;
}

}  // namespace detail

/// The program of the game and what came with it, such as the library that reads its mouse. Not Windows, nor the mods.
/// It can be called again: some libraries arrive later. It says in which modules it did something.
inline std::vector<std::string> Install() {
    std::lock_guard<std::mutex> lock(detail::PatchMutex());
    std::vector<std::string> changed;
    HMODULE exe = GetModuleHandleW(nullptr);
    if (!exe) return changed;
    const std::wstring program = detail::LowerPath(exe), folder = program.substr(0, program.rfind(L'\\') + 1), mods = folder + L"mods\\";
    HMODULE modules[1024];
    DWORD bytes = 0;
    static const auto list = reinterpret_cast<BOOL(WINAPI*)(HANDLE, HMODULE*, DWORD, LPDWORD)>(GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "K32EnumProcessModules"));
    if (!list || !list(GetCurrentProcess(), modules, sizeof(modules), &bytes)) { modules[0] = exe; bytes = sizeof(HMODULE); }
    for (size_t i = 0; i < (std::min)(size_t(bytes) / sizeof(HMODULE), size_t(1024)); ++i) {
        const std::wstring path = detail::LowerPath(modules[i]);
        if (path.compare(0, folder.size(), folder) != 0 || path.compare(0, mods.size(), mods) == 0) continue;
        const std::wstring name = path.substr(folder.size());
        if (detail::PatchModule(modules[i])) { std::string plain; for (const wchar_t c : name) plain += c < 128 ? char(c) : (char)0x3F; changed.push_back(plain); }
    }
    detail::g_installed.store(true, std::memory_order_release);
    return changed;
}

/// What the page holds. When it lets go, the keys that are still down do not reach the game: closing with Escape does not open its menu.
/// @param phone  of the keyboard and the gamepad, only what the phone uses
inline void SetPageHold(bool keys, bool mouse, bool pointer, bool phone = false) {
    const bool hadKeys = detail::g_pageKeys.load(), hadMouse = detail::g_pageMouse.load(), hadPhone = detail::g_phoneHeld.load();
    for (int vk = 1; vk < 256; ++vk) {
        const bool ofPhone = detail::g_phoneKeys[vk].load() != 0;
        const bool lets = detail::IsMouseKey(vk) ? hadMouse && !mouse : (hadKeys || (hadPhone && ofPhone)) && !keys && !(phone && ofPhone);
        if (lets && (RawGetAsyncKeyState(vk) & 0x8000) != 0) detail::g_stale[vk].store(true);
    }
    // The next time that the game asks, only those that are down.
    if (hadKeys && !keys) for (auto& pad : detail::g_stalePad) pad.store(0xFFFF);
    else if (hadPhone && !phone && !keys) for (auto& pad : detail::g_stalePad) pad.fetch_or(detail::kPhoneButtons);
    detail::g_phoneHeld.store(phone, std::memory_order_release);
    detail::g_pageKeys.store(keys, std::memory_order_release);
    detail::g_pageMouse.store(mouse, std::memory_order_release);
    detail::g_pagePointer.store(pointer, std::memory_order_release);
}

inline void Uninstall() {
    detail::g_captureActive.store(false, std::memory_order_release);
    detail::g_captureGraceUntilMs.store(0, std::memory_order_release);
    detail::g_antiPauseActive.store(false, std::memory_order_release);
    detail::g_pageKeys = detail::g_pageMouse = detail::g_pagePointer = detail::g_phoneHeld = false;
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
