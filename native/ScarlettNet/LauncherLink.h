// SPDX-License-Identifier: Apache-2.0
// What the plugin knows of the launcher. Only the launcher has the identity of the player, so only it can enter a server.
#pragma once

#include <windows.h>

namespace scarlett::launcher {

/// The launcher keeps this name from when it opens until it closes, so that there is only one.
inline bool IsOpen(const wchar_t* name = L"Local\\ScarlettLauncher.SingleInstance") {
    HANDLE h = OpenMutexW(SYNCHRONIZE, FALSE, name);
    if (h == nullptr) return GetLastError() == ERROR_ACCESS_DENIED;  // it is there, and it runs as administrator
    CloseHandle(h);
    return true;
}

}  // namespace scarlett::launcher
