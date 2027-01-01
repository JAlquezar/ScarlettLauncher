// SPDX-License-Identifier: Apache-2.0
// Something that could close the game leaves a file while it is being tried. If the file is still there the next time, the game fell.
// Another version of the plugin begins again from zero.
#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <utility>

namespace scarlett {

class Trial {
public:
    void Open(std::wstring path, std::string version) { path_ = std::move(path); version_ = std::move(version); }
    /// How many times it fell in a row with this version.
    int Falls() const {
        FILE* f = nullptr;
        if (path_.empty() || _wfopen_s(&f, path_.c_str(), L"rb") != 0 || !f) return 0;
        char line[64]{};
        const size_t n = std::fread(line, 1, sizeof(line) - 1, f);
        std::fclose(f);
        const std::string s(line, n);
        const size_t space = s.find(' ');
        return space != std::string::npos && s.substr(0, space) == version_ ? std::atoi(s.c_str() + space + 1) : 0;
    }
    void Begin() {
        const int falls = Falls();
        FILE* f = nullptr;
        if (path_.empty() || _wfopen_s(&f, path_.c_str(), L"wb") != 0 || !f) return;
        std::fprintf(f, "%s %d", version_.c_str(), falls + 1);
        std::fclose(f);
    }
    /// It went well, or the game closes in order.
    void Good() const { if (!path_.empty()) DeleteFileW(path_.c_str()); }

private:
    std::wstring path_;
    std::string version_;
};

/// The launcher closes the game without asking it. It leaves this file first: what was being tried did not make it fall.
inline constexpr const wchar_t* kClosedFile = L"scarlett_closed.txt";

/// Before anything is tried. @returns whether the launcher closed it the last time
inline bool ForgetIfClosed(std::wstring directory) {
    if (!directory.empty() && directory.back() != L'\\') directory += L'\\';
    if (!DeleteFileW((directory + kClosedFile).c_str())) return false;
    WIN32_FIND_DATAW one{};
    const HANDLE h = FindFirstFileW((directory + L"scarlett_*.trial").c_str(), &one);
    if (h == INVALID_HANDLE_VALUE) return true;
    do DeleteFileW((directory + one.cFileName).c_str()); while (FindNextFileW(h, &one));
    FindClose(h);
    return true;
}

/// Something that is put in the game once and stays. After a minute without falling it went well.
class Tried {
public:
    static constexpr int kFalls = 2;
    static constexpr ULONGLONG kProvedMs = 60000;

    /// @returns whether it may be put: not if the game fell twice in a row with it
    bool Begin(const std::wstring& directory, const wchar_t* file, const std::string& version, ULONGLONG nowMs) {
        trial_.Open((directory.empty() || directory.back() == L'\\' ? directory : directory + L"\\") + file, version);
        if (trial_.Falls() >= kFalls) return false;
        trial_.Begin();
        sinceMs_ = nowMs;
        if (!trying_.exchange(true)) { next_ = first_.load(); while (!first_.compare_exchange_weak(next_, this)) {} }
        return true;
    }
    /// All of them.
    static void Step(ULONGLONG nowMs) { for (Tried* t = first_.load(); t != nullptr; t = t->next_) if (nowMs > t->sinceMs_ + kProvedMs) t->Good(); }
    /// The game closes in order.
    static void OnExit() { for (Tried* t = first_.load(); t != nullptr; t = t->next_) t->Good(); }

private:
    void Good() { if (trying_ && !good_.exchange(true)) trial_.Good(); }

    static inline std::atomic<Tried*> first_{nullptr};
    Trial trial_;
    Tried* next_ = nullptr;
    ULONGLONG sinceMs_ = 0;
    std::atomic<bool> trying_{false}, good_{false};
};

}  // namespace scarlett
