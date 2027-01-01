// SPDX-License-Identifier: Apache-2.0
// What the plugin knows of the launcher. Only the launcher has the identity of the player, so only it can enter a server.
#pragma once

#include <windows.h>

#include <string>

namespace scarlett::launcher {

/// With two games in a PC each one has its launcher. The one that opened this game says which it is.
inline std::wstring Own(std::wstring name) {
    wchar_t profile[32]{};
    const DWORD n = GetEnvironmentVariableW(L"SCARLETT_LAUNCHER", profile, 32);
    if (n > 0 && n < 32) name.append(L".").append(profile);
    return name;
}

/// The launcher keeps this name from when it opens until it closes, so that there is only one.
inline bool IsOpen() {
    HANDLE h = OpenMutexW(SYNCHRONIZE, FALSE, Own(L"Local\\ScarlettLauncher.SingleInstance").c_str());
    if (h == nullptr) return GetLastError() == ERROR_ACCESS_DENIED;  // it is there, and it runs as administrator
    CloseHandle(h);
    return true;
}

}  // namespace scarlett::launcher
