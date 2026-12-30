// SPDX-License-Identifier: Apache-2.0
// Something that could close the game leaves a file while it is being tried. If the file is still there the next time, the game fell.
// Another version of the plugin begins again from zero.
#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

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

}  // namespace scarlett
