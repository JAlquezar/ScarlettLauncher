// SPDX-License-Identifier: Apache-2.0
// What a player writes with /bug in the chat: their words, where they were and the last seconds of our logs, in a folder of its own.
// The launcher puts it in the ZIP that it makes for whoever mends this.
#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

namespace scarlett::bug {

inline constexpr size_t kTailBytes = 512 * 1024, kFolders = 20;
inline constexpr uint64_t kSeconds = 90;

inline std::string Tail(const std::wstring& path) {
    const HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return {};
    LARGE_INTEGER size{}, from{};
    GetFileSizeEx(h, &size);
    from.QuadPart = (std::max<LONGLONG>)(0, size.QuadPart - static_cast<LONGLONG>(kTailBytes));
    SetFilePointerEx(h, from, nullptr, FILE_BEGIN);
    std::string s(static_cast<size_t>(size.QuadPart - from.QuadPart), '\0');
    DWORD n = 0;
    ReadFile(h, s.data(), static_cast<DWORD>(s.size()), &n, nullptr);
    CloseHandle(h);
    s.resize(n);
    if (from.QuadPart > 0) s.erase(0, s.find('\n') == std::string::npos ? 0 : s.find('\n') + 1);
    return s;
}

/// The lines since some moment. Each begins with "[date +<ms of the PC>ms] "; one without it goes with the line before.
inline std::string Since(const std::string& log, uint64_t ms) {
    for (size_t i = 0; i < log.size();) {
        const size_t end = (std::min)(log.find('\n', i), log.size()), plus = log.find(" +", i);
        if (log[i] == '[' && plus < end && std::strtoull(log.c_str() + plus + 2, nullptr, 10) >= ms) return log.substr(i);
        i = end + 1;
    }
    return {};
}

inline bool Put(const std::wstring& path, const std::string& text) {
    FILE* f = nullptr;
    if (_wfopen_s(&f, path.c_str(), L"wb") != 0 || f == nullptr) return false;
    const bool ok = std::fwrite(text.data(), 1, text.size(), f) == text.size();
    return std::fclose(f) == 0 && ok;
}

/// @param facts one per line: the place, the version, how full the world is
/// @return the name of the folder inside mods\scarlett_bugs, or empty if it could not be written
inline std::wstring Save(const std::wstring& dir, const std::string& words, const std::string& facts, uint64_t now) {
    static constexpr const wchar_t* kFiles[] = {L"\\report.txt", L"\\scarlett_net.log", L"\\scarlett_world.jsonl"};
    const std::wstring all = dir + L"\\scarlett_bugs";
    CreateDirectoryW(all.c_str(), nullptr);
    SYSTEMTIME t{};
    GetLocalTime(&t);
    wchar_t name[32]{};
    std::swprintf(name, 32, L"%04u%02u%02u-%02u%02u%02u", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
    const std::wstring folder = all + L"\\" + name;
    if (!CreateDirectoryW(folder.c_str(), nullptr) && GetLastError() != ERROR_ALREADY_EXISTS) return {};
    if (!Put(folder + kFiles[0], words + "\r\n\r\n" + facts)) return {};
    Put(folder + kFiles[1], Since(Tail(dir + L"\\scarlett_net.log"), now > kSeconds * 1000 ? now - kSeconds * 1000 : 0));
    std::string world = Tail(dir + L"\\scarlett_world.jsonl");
    if (world.size() > 64 * 1024) { world.erase(0, world.size() - 64 * 1024); world.erase(0, world.find('\n') + 1); }
    Put(folder + kFiles[2], world);

    // The name is a date, so the first ones are the oldest. Only what this wrote is taken away.
    std::vector<std::wstring> old;
    WIN32_FIND_DATAW found{};
    const HANDLE h = FindFirstFileW((all + L"\\????????-??????").c_str(), &found);
    if (h != INVALID_HANDLE_VALUE) {
        do { if ((found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) old.push_back(found.cFileName); } while (FindNextFileW(h, &found));
        FindClose(h);
    }
    std::sort(old.begin(), old.end());
    for (size_t i = 0; i + kFolders < old.size(); ++i) {
        for (const wchar_t* file : kFiles) DeleteFileW((all + L"\\" + old[i] + file).c_str());
        RemoveDirectoryW((all + L"\\" + old[i]).c_str());
    }
    return name;
}

}  // namespace scarlett::bug
