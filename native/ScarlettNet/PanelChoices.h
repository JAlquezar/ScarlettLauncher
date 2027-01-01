// SPDX-License-Identifier: Apache-2.0
// What the player changes inside of the game. The launcher is who keeps the settings: here they wait until it has them, in a file, so
// that closing the game does not lose them. Until then they are over what the session says.
#pragma once

#include "PanelText.h"

#include <windows.h>

#include <mutex>
#include <string>

namespace scarlett::panel {

class Choices {
public:
    static constexpr const wchar_t* kFile = L"scarlett_choices.txt";  // the launcher reads it with this name
    static constexpr size_t kMax = 64, kMaxValue = 64;

    void Open(const std::wstring& directory) {
        std::lock_guard<std::mutex> lock(mu_);
        path_ = directory + L"\\" + kFile;
        waiting_.clear();
        FILE* f = nullptr;
        if (_wfopen_s(&f, path_.c_str(), L"rb") != 0 || !f) return;
        char line[256];
        while (waiting_.size() < kMax && std::fgets(line, sizeof(line), f)) {
            std::string s(line);
            while (!s.empty() && uint8_t(s.back()) <= 32) s.pop_back();
            const size_t cut = s.find('=');
            if (cut != std::string::npos && Fits(s.substr(0, cut), s.substr(cut + 1))) waiting_[s.substr(0, cut)] = s.substr(cut + 1);
        }
        std::fclose(f);
    }

    bool Set(const std::string& name, const std::string& value) {
        std::lock_guard<std::mutex> lock(mu_);
        if (!Fits(name, value) || (waiting_.size() >= kMax && waiting_.count(name) == 0)) return false;
        waiting_[name] = value;
        Save();
        return true;
    }
    Values Waiting() const { std::lock_guard<std::mutex> lock(mu_); return waiting_; }

    /// The launcher has them. One that changed again since it was sent still waits.
    void Taken(const Values& sent, const Values& names) {
        std::lock_guard<std::mutex> lock(mu_);
        bool any = false;
        for (const auto& kv : names) {
            const auto mine = waiting_.find(kv.first);
            const auto then = sent.find(kv.first);
            if (mine == waiting_.end() || then == sent.end() || then->second != mine->second) continue;
            waiting_.erase(mine);
            any = true;
        }
        if (any) Save();
    }

private:
    static bool Fits(const std::string& name, const std::string& value) {
        const auto plain = [](const std::string& s) { for (const char c : s) if (uint8_t(c) <= 32 || uint8_t(c) > 126 || c == '=') return false; return true; };
        return !name.empty() && name.size() <= 32 && value.size() <= kMaxValue && plain(name) && plain(value);
    }
    void Save() const {
        if (path_.empty()) return;
        if (waiting_.empty()) { DeleteFileW(path_.c_str()); return; }
        const std::wstring part = path_ + L".part";
        FILE* f = nullptr;
        if (_wfopen_s(&f, part.c_str(), L"wb") != 0 || !f) return;
        for (const auto& kv : waiting_) std::fprintf(f, "%s=%s\n", kv.first.c_str(), kv.second.c_str());
        if (std::fclose(f) == 0) MoveFileExW(part.c_str(), path_.c_str(), MOVEFILE_REPLACE_EXISTING);
    }

    mutable std::mutex mu_;
    std::wstring path_;
    Values waiting_;
};

}  // namespace scarlett::panel
