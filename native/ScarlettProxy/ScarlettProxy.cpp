// SPDX-License-Identifier: Apache-2.0
// Clean-room optional proxy DLL loader (version.dll / xinput1_4.dll) for Scarlett Launcher.
// Pure system passthrough in Single-Player; loads mods/ScarlettNet.asi off Loader Lock
// via Win32 threadpool only when SCARLETT_MP=1, scarlett-mp.enabled, or scarlett_session.json exists.

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

namespace {

std::atomic<HMODULE> g_realSystemDll{nullptr};
std::atomic<HMODULE> g_scarlettNetMod{nullptr};
std::atomic<bool> g_initDispatched{false};
HMODULE g_selfMod = nullptr;

#if defined(SCARLETT_PROXY_XINPUT)
constexpr const wchar_t* kSystemDllName = L"xinput1_4.dll";
#else
constexpr const wchar_t* kSystemDllName = L"version.dll";
#endif

std::wstring GetSelfDirectory(HMODULE mod) {
    wchar_t buf[MAX_PATH]{};
    DWORD n = GetModuleFileNameW(mod, buf, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) return L".";
    std::wstring s(buf, n);
    size_t pos = s.find_last_of(L"\\/");
    return (pos == std::wstring::npos) ? L"." : s.substr(0, pos);
}

bool FileExistsW(const std::wstring& path) {
    DWORD a = GetFileAttributesW(path.c_str());
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

void AppendProxyLog(const std::wstring& modDir, const char* msg) {
    CreateDirectoryW(modDir.c_str(), nullptr);
    std::wstring logPath = modDir + L"\\scarlett_proxy.log";
    FILE* fp = nullptr;
    if (_wfopen_s(&fp, logPath.c_str(), L"ab") == 0 && fp != nullptr) {
        SYSTEMTIME st{};
        GetLocalTime(&st);
        char hdr[48];
        std::snprintf(hdr, sizeof(hdr), "[%02u:%02u:%02u] ", st.wHour, st.wMinute, st.wSecond);
        fwrite(hdr, 1, std::strlen(hdr), fp);
        fwrite(msg, 1, std::strlen(msg), fp);
        fwrite("\n", 1, 1, fp);
        fclose(fp);
    }
}

HMODULE EnsureRealSystemDll() {
    HMODULE cur = g_realSystemDll.load(std::memory_order_acquire);
    if (cur != nullptr) return cur;

    wchar_t sysDir[MAX_PATH]{};
    UINT n = GetSystemDirectoryW(sysDir, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) return nullptr;
    std::wstring full = std::wstring(sysDir, n) + L"\\" + kSystemDllName;
    HMODULE loaded = LoadLibraryW(full.c_str());
    if (!loaded) return nullptr;

    HMODULE expected = nullptr;
    if (!g_realSystemDll.compare_exchange_strong(expected, loaded, std::memory_order_acq_rel)) {
        FreeLibrary(loaded);
        return expected;
    }
    return loaded;
}

template <typename Fn>
Fn ResolveRealProc(const char* procName) {
    HMODULE mod = EnsureRealSystemDll();
    if (!mod) return nullptr;
    return reinterpret_cast<Fn>(GetProcAddress(mod, procName));
}

bool IsMultiplayerRequested(const std::wstring& dir) {
    wchar_t envVal[16]{};
    DWORD n = GetEnvironmentVariableW(L"SCARLETT_MP", envVal, 16);
    if (n > 0 && envVal[0] == L'1') return true;
    if (FileExistsW(dir + L"\\scarlett-mp.enabled")) return true;
    if (FileExistsW(dir + L"\\mods\\scarlett_session.json")) return true;
    return false;
}

VOID CALLBACK OnThreadpoolInit(PTP_CALLBACK_INSTANCE, PVOID ctx, PTP_WORK) {
    HMODULE self = static_cast<HMODULE>(ctx);
    (void)EnsureRealSystemDll();

    std::wstring dir = GetSelfDirectory(self);
    if (!IsMultiplayerRequested(dir)) {
        return;  // Pure Single-Player passthrough
    }

    std::wstring modDir = dir + L"\\mods";
    std::wstring candidate1 = modDir + L"\\ScarlettNet.asi";
    std::wstring candidate2 = dir + L"\\ScarlettNet.asi";
    std::wstring target = FileExistsW(candidate1) ? candidate1 : (FileExistsW(candidate2) ? candidate2 : L"");
    if (target.empty()) {
        AppendProxyLog(modDir, "ScarlettProxy active (MP), but ScarlettNet.asi not found.");
        return;
    }

    HMODULE asi = GetModuleHandleW(L"ScarlettNet.asi");
    if (!asi) {
        asi = LoadLibraryW(target.c_str());
    }
    if (asi) {
        g_scarlettNetMod.store(asi, std::memory_order_release);
        AppendProxyLog(modDir, "ScarlettProxy loaded ScarlettNet.asi cleanly off Loader Lock.");
    } else {
        char buf[96];
        std::snprintf(buf, sizeof(buf), "ScarlettProxy failed LoadLibraryW (err=%lu)", GetLastError());
        AppendProxyLog(modDir, buf);
    }
}

}  // namespace

BOOL APIENTRY DllMain(HMODULE hModule, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_selfMod = hModule;
        DisableThreadLibraryCalls(hModule);
        if (!g_initDispatched.exchange(true, std::memory_order_acq_rel)) {
            TrySubmitThreadpoolCallback(
                [](PTP_CALLBACK_INSTANCE inst, PVOID ctx) { OnThreadpoolInit(inst, ctx, nullptr); },
                hModule,
                nullptr);
        }
    } else if (reason == DLL_PROCESS_DETACH) {
        HMODULE net = g_scarlettNetMod.exchange(nullptr, std::memory_order_acq_rel);
        if (net) {
            FreeLibrary(net);
        }
        HMODULE sys = g_realSystemDll.exchange(nullptr, std::memory_order_acq_rel);
        if (sys) {
            FreeLibrary(sys);
        }
    }
    return TRUE;
}

#if defined(SCARLETT_PROXY_XINPUT)

extern "C" {

DWORD WINAPI Proxy_XInputGetState(DWORD dwUserIndex, void* pState) {
    using Fn = DWORD(WINAPI*)(DWORD, void*);
    static Fn s_fn = nullptr;
    if (!s_fn) s_fn = ResolveRealProc<Fn>("XInputGetState");
    return s_fn ? s_fn(dwUserIndex, pState) : ERROR_DEVICE_NOT_CONNECTED;
}

DWORD WINAPI Proxy_XInputSetState(DWORD dwUserIndex, void* pVibration) {
    using Fn = DWORD(WINAPI*)(DWORD, void*);
    static Fn s_fn = nullptr;
    if (!s_fn) s_fn = ResolveRealProc<Fn>("XInputSetState");
    return s_fn ? s_fn(dwUserIndex, pVibration) : ERROR_DEVICE_NOT_CONNECTED;
}

DWORD WINAPI Proxy_XInputGetCapabilities(DWORD dwUserIndex, DWORD dwFlags, void* pCapabilities) {
    using Fn = DWORD(WINAPI*)(DWORD, DWORD, void*);
    static Fn s_fn = nullptr;
    if (!s_fn) s_fn = ResolveRealProc<Fn>("XInputGetCapabilities");
    return s_fn ? s_fn(dwUserIndex, dwFlags, pCapabilities) : ERROR_DEVICE_NOT_CONNECTED;
}

void WINAPI Proxy_XInputEnable(BOOL enable) {
    using Fn = void(WINAPI*)(BOOL);
    static Fn s_fn = nullptr;
    if (!s_fn) s_fn = ResolveRealProc<Fn>("XInputEnable");
    if (s_fn) s_fn(enable);
}

DWORD WINAPI Proxy_XInputGetBatteryInformation(DWORD dwUserIndex, BYTE devType, void* pBatteryInformation) {
    using Fn = DWORD(WINAPI*)(DWORD, BYTE, void*);
    static Fn s_fn = nullptr;
    if (!s_fn) s_fn = ResolveRealProc<Fn>("XInputGetBatteryInformation");
    return s_fn ? s_fn(dwUserIndex, devType, pBatteryInformation) : ERROR_DEVICE_NOT_CONNECTED;
}

DWORD WINAPI Proxy_XInputGetKeystroke(DWORD dwUserIndex, DWORD dwReserved, void* pKeystroke) {
    using Fn = DWORD(WINAPI*)(DWORD, DWORD, void*);
    static Fn s_fn = nullptr;
    if (!s_fn) s_fn = ResolveRealProc<Fn>("XInputGetKeystroke");
    return s_fn ? s_fn(dwUserIndex, dwReserved, pKeystroke) : ERROR_DEVICE_NOT_CONNECTED;
}

DWORD WINAPI Proxy_XInputGetAudioDeviceIds(DWORD dwUserIndex, LPWSTR pRenderId, UINT* pRenderCount, LPWSTR pCaptureId, UINT* pCaptureCount) {
    using Fn = DWORD(WINAPI*)(DWORD, LPWSTR, UINT*, LPWSTR, UINT*);
    static Fn s_fn = nullptr;
    if (!s_fn) s_fn = ResolveRealProc<Fn>("XInputGetAudioDeviceIds");
    return s_fn ? s_fn(dwUserIndex, pRenderId, pRenderCount, pCaptureId, pCaptureCount) : ERROR_DEVICE_NOT_CONNECTED;
}

DWORD WINAPI Proxy_XInputGetStateEx(DWORD dwUserIndex, void* pState) {
    using Fn = DWORD(WINAPI*)(DWORD, void*);
    static Fn s_fn = nullptr;
    if (!s_fn) s_fn = ResolveRealProc<Fn>(MAKEINTRESOURCEA(100));
    if (!s_fn) s_fn = ResolveRealProc<Fn>("XInputGetState");
    return s_fn ? s_fn(dwUserIndex, pState) : ERROR_DEVICE_NOT_CONNECTED;
}

}  // extern "C"

#else  // version.dll proxy

extern "C" {

BOOL WINAPI Proxy_GetFileVersionInfoA(LPCSTR lptstrFilename, DWORD dwHandle, DWORD dwLen, LPVOID lpData) {
    using Fn = BOOL(WINAPI*)(LPCSTR, DWORD, DWORD, LPVOID);
    static Fn s_fn = nullptr;
    if (!s_fn) s_fn = ResolveRealProc<Fn>("GetFileVersionInfoA");
    return s_fn ? s_fn(lptstrFilename, dwHandle, dwLen, lpData) : FALSE;
}

BOOL WINAPI Proxy_GetFileVersionInfoW(LPCWSTR lptstrFilename, DWORD dwHandle, DWORD dwLen, LPVOID lpData) {
    using Fn = BOOL(WINAPI*)(LPCWSTR, DWORD, DWORD, LPVOID);
    static Fn s_fn = nullptr;
    if (!s_fn) s_fn = ResolveRealProc<Fn>("GetFileVersionInfoW");
    return s_fn ? s_fn(lptstrFilename, dwHandle, dwLen, lpData) : FALSE;
}

int WINAPI Proxy_GetFileVersionInfoByHandle(int hMem, LPCWSTR lpFileName, int v1, int v2) {
    using Fn = int(WINAPI*)(int, LPCWSTR, int, int);
    static Fn s_fn = nullptr;
    if (!s_fn) s_fn = ResolveRealProc<Fn>("GetFileVersionInfoByHandle");
    return s_fn ? s_fn(hMem, lpFileName, v1, v2) : 0;
}

BOOL WINAPI Proxy_GetFileVersionInfoExA(DWORD dwFlags, LPCSTR lpwstrFilename, DWORD dwHandle, DWORD dwLen, LPVOID lpData) {
    using Fn = BOOL(WINAPI*)(DWORD, LPCSTR, DWORD, DWORD, LPVOID);
    static Fn s_fn = nullptr;
    if (!s_fn) s_fn = ResolveRealProc<Fn>("GetFileVersionInfoExA");
    return s_fn ? s_fn(dwFlags, lpwstrFilename, dwHandle, dwLen, lpData) : FALSE;
}

BOOL WINAPI Proxy_GetFileVersionInfoExW(DWORD dwFlags, LPCWSTR lpwstrFilename, DWORD dwHandle, DWORD dwLen, LPVOID lpData) {
    using Fn = BOOL(WINAPI*)(DWORD, LPCWSTR, DWORD, DWORD, LPVOID);
    static Fn s_fn = nullptr;
    if (!s_fn) s_fn = ResolveRealProc<Fn>("GetFileVersionInfoExW");
    return s_fn ? s_fn(dwFlags, lpwstrFilename, dwHandle, dwLen, lpData) : FALSE;
}

DWORD WINAPI Proxy_GetFileVersionInfoSizeA(LPCSTR lptstrFilename, LPDWORD lpdwHandle) {
    using Fn = DWORD(WINAPI*)(LPCSTR, LPDWORD);
    static Fn s_fn = nullptr;
    if (!s_fn) s_fn = ResolveRealProc<Fn>("GetFileVersionInfoSizeA");
    return s_fn ? s_fn(lptstrFilename, lpdwHandle) : 0;
}

DWORD WINAPI Proxy_GetFileVersionInfoSizeW(LPCWSTR lptstrFilename, LPDWORD lpdwHandle) {
    using Fn = DWORD(WINAPI*)(LPCWSTR, LPDWORD);
    static Fn s_fn = nullptr;
    if (!s_fn) s_fn = ResolveRealProc<Fn>("GetFileVersionInfoSizeW");
    return s_fn ? s_fn(lptstrFilename, lpdwHandle) : 0;
}

DWORD WINAPI Proxy_GetFileVersionInfoSizeExA(DWORD dwFlags, LPCSTR lpwstrFilename, LPDWORD lpdwHandle) {
    using Fn = DWORD(WINAPI*)(DWORD, LPCSTR, LPDWORD);
    static Fn s_fn = nullptr;
    if (!s_fn) s_fn = ResolveRealProc<Fn>("GetFileVersionInfoSizeExA");
    return s_fn ? s_fn(dwFlags, lpwstrFilename, lpdwHandle) : 0;
}

DWORD WINAPI Proxy_GetFileVersionInfoSizeExW(DWORD dwFlags, LPCWSTR lpwstrFilename, LPDWORD lpdwHandle) {
    using Fn = DWORD(WINAPI*)(DWORD, LPCWSTR, LPDWORD);
    static Fn s_fn = nullptr;
    if (!s_fn) s_fn = ResolveRealProc<Fn>("GetFileVersionInfoSizeExW");
    return s_fn ? s_fn(dwFlags, lpwstrFilename, lpdwHandle) : 0;
}

DWORD WINAPI Proxy_VerFindFileA(DWORD uFlags, LPCSTR szFileName, LPCSTR szWinDir, LPCSTR szAppDir, LPSTR szCurDir, PUINT puCurDirLen, LPSTR szDestDir, PUINT puDestDirLen) {
    using Fn = DWORD(WINAPI*)(DWORD, LPCSTR, LPCSTR, LPCSTR, LPSTR, PUINT, LPSTR, PUINT);
    static Fn s_fn = nullptr;
    if (!s_fn) s_fn = ResolveRealProc<Fn>("VerFindFileA");
    return s_fn ? s_fn(uFlags, szFileName, szWinDir, szAppDir, szCurDir, puCurDirLen, szDestDir, puDestDirLen) : 0;
}

DWORD WINAPI Proxy_VerFindFileW(DWORD uFlags, LPCWSTR szFileName, LPCWSTR szWinDir, LPCWSTR szAppDir, LPWSTR szCurDir, PUINT puCurDirLen, LPWSTR szDestDir, PUINT puDestDirLen) {
    using Fn = DWORD(WINAPI*)(DWORD, LPCWSTR, LPCWSTR, LPCWSTR, LPWSTR, PUINT, LPWSTR, PUINT);
    static Fn s_fn = nullptr;
    if (!s_fn) s_fn = ResolveRealProc<Fn>("VerFindFileW");
    return s_fn ? s_fn(uFlags, szFileName, szWinDir, szAppDir, szCurDir, puCurDirLen, szDestDir, puDestDirLen) : 0;
}

DWORD WINAPI Proxy_VerInstallFileA(DWORD uFlags, LPCSTR szSrcFileName, LPCSTR szDestFileName, LPCSTR szSrcDir, LPCSTR szDestDir, LPCSTR szCurDir, LPSTR szTmpFile, PUINT puTmpFileLen) {
    using Fn = DWORD(WINAPI*)(DWORD, LPCSTR, LPCSTR, LPCSTR, LPCSTR, LPCSTR, LPSTR, PUINT);
    static Fn s_fn = nullptr;
    if (!s_fn) s_fn = ResolveRealProc<Fn>("VerInstallFileA");
    return s_fn ? s_fn(uFlags, szSrcFileName, szDestFileName, szSrcDir, szDestDir, szCurDir, szTmpFile, puTmpFileLen) : 0;
}

DWORD WINAPI Proxy_VerInstallFileW(DWORD uFlags, LPCWSTR szSrcFileName, LPCWSTR szDestFileName, LPCWSTR szSrcDir, LPCWSTR szDestDir, LPCWSTR szCurDir, LPWSTR szTmpFile, PUINT puTmpFileLen) {
    using Fn = DWORD(WINAPI*)(DWORD, LPCWSTR, LPCWSTR, LPCWSTR, LPCWSTR, LPCWSTR, LPWSTR, PUINT);
    static Fn s_fn = nullptr;
    if (!s_fn) s_fn = ResolveRealProc<Fn>("VerInstallFileW");
    return s_fn ? s_fn(uFlags, szSrcFileName, szDestFileName, szSrcDir, szDestDir, szCurDir, szTmpFile, puTmpFileLen) : 0;
}

DWORD WINAPI Proxy_VerLanguageNameA(DWORD wLang, LPSTR szLang, DWORD cchLang) {
    using Fn = DWORD(WINAPI*)(DWORD, LPSTR, DWORD);
    static Fn s_fn = nullptr;
    if (!s_fn) s_fn = ResolveRealProc<Fn>("VerLanguageNameA");
    return s_fn ? s_fn(wLang, szLang, cchLang) : 0;
}

DWORD WINAPI Proxy_VerLanguageNameW(DWORD wLang, LPWSTR szLang, DWORD cchLang) {
    using Fn = DWORD(WINAPI*)(DWORD, LPWSTR, DWORD);
    static Fn s_fn = nullptr;
    if (!s_fn) s_fn = ResolveRealProc<Fn>("VerLanguageNameW");
    return s_fn ? s_fn(wLang, szLang, cchLang) : 0;
}

BOOL WINAPI Proxy_VerQueryValueA(LPCVOID pBlock, LPCSTR lpSubBlock, LPVOID* lplpBuffer, PUINT puLen) {
    using Fn = BOOL(WINAPI*)(LPCVOID, LPCSTR, LPVOID*, PUINT);
    static Fn s_fn = nullptr;
    if (!s_fn) s_fn = ResolveRealProc<Fn>("VerQueryValueA");
    return s_fn ? s_fn(pBlock, lpSubBlock, lplpBuffer, puLen) : FALSE;
}

BOOL WINAPI Proxy_VerQueryValueW(LPCVOID pBlock, LPCWSTR lpSubBlock, LPVOID* lplpBuffer, PUINT puLen) {
    using Fn = BOOL(WINAPI*)(LPCVOID, LPCWSTR, LPVOID*, PUINT);
    static Fn s_fn = nullptr;
    if (!s_fn) s_fn = ResolveRealProc<Fn>("VerQueryValueW");
    return s_fn ? s_fn(pBlock, lpSubBlock, lplpBuffer, puLen) : FALSE;
}

}  // extern "C"

#endif
