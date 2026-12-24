// SPDX-License-Identifier: Apache-2.0
// A log that stays open. Opening and closing the file for every line took up to several milliseconds of the game, because the
// antivirus looks at it each time. What is written is with Windows at once, so a crash of the game loses nothing.
#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <string>

namespace scarlett::trace {

/// Whoever uses it takes care that only one thread writes at a time.
class LineFile {
public:
    LineFile() = default;
    LineFile(const LineFile&) = delete;
    LineFile& operator=(const LineFile&) = delete;
    ~LineFile() { Close(); }

    void Append(const std::wstring& path, const std::string& line) {
        if (h_ == INVALID_HANDLE_VALUE || path != path_) {
            Close();
            // Others may read it, move it and delete it meanwhile, like the launcher does.
            h_ = CreateFileW(path.c_str(), FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
            path_ = path;
        }
        DWORD written = 0;
        if (h_ != INVALID_HANDLE_VALUE && !WriteFile(h_, line.data(), static_cast<DWORD>(line.size()), &written, nullptr)) Close();
    }

    void Close() {
        if (h_ != INVALID_HANDLE_VALUE) CloseHandle(h_);
        h_ = INVALID_HANDLE_VALUE;
    }

private:
    HANDLE h_ = INVALID_HANDLE_VALUE;
    std::wstring path_;
};

}  // namespace scarlett::trace
