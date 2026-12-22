// SPDX-License-Identifier: Apache-2.0
// One log file per game session. The previous one moves to the "logs" folder with its date.
#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

namespace scarlett::trace {

/// "scarlett_net" + ".log" -> logs\scarlett_net-20261222-183000.log. Returns the new path, or empty if there was nothing.
inline std::wstring ArchiveSessionLog(const std::wstring& dir, const std::wstring& name, const std::wstring& extension, size_t keep) {
    const std::wstring from = dir + L"\\" + name + extension;
    WIN32_FILE_ATTRIBUTE_DATA info{};
    if (!GetFileAttributesExW(from.c_str(), GetFileExInfoStandard, &info) || (info.nFileSizeHigh == 0 && info.nFileSizeLow == 0)) return {};
    const std::wstring folder = dir + L"\\logs";
    CreateDirectoryW(folder.c_str(), nullptr);
    FILETIME local{};
    SYSTEMTIME t{};
    FileTimeToLocalFileTime(&info.ftLastWriteTime, &local);
    FileTimeToSystemTime(&local, &t);
    wchar_t stamp[32]{};
    std::swprintf(stamp, 32, L"-%04u%02u%02u-%02u%02u%02u", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
    std::wstring to = folder + L"\\" + name + stamp + extension;
    for (int i = 2; GetFileAttributesW(to.c_str()) != INVALID_FILE_ATTRIBUTES && i < 100; ++i)
        to = folder + L"\\" + name + stamp + L"-" + std::to_wstring(i) + extension;
    if (!MoveFileExW(from.c_str(), to.c_str(), 0)) return {};

    // The date is part of the name, so the order of the names is the order of the sessions.
    std::vector<std::wstring> old;
    WIN32_FIND_DATAW found{};
    const HANDLE h = FindFirstFileW((folder + L"\\" + name + L"-*" + extension).c_str(), &found);
    if (h != INVALID_HANDLE_VALUE) {
        do old.push_back(found.cFileName);
        while (FindNextFileW(h, &found));
        FindClose(h);
    }
    std::sort(old.begin(), old.end());
    for (size_t i = 0; i + keep < old.size(); ++i) DeleteFileW((folder + L"\\" + old[i]).c_str());
    return to;
}

}  // namespace scarlett::trace
