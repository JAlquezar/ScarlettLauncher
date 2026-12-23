// SPDX-License-Identifier: Apache-2.0
// What the scripts of a server leave saved in this computer. Each server and resource has its own file,
// and a script never writes a path: the names of the files are digests.
#pragma once

#include "ScriptPackage.h"

namespace scarlett::script {

class KvpStore {
public:
    static constexpr size_t kMaxBytes = 256 << 10, kMaxKeyBytes = 256;
    static constexpr uint64_t kSaveEveryMs = 2000;

    void Open(const std::wstring& directory, const std::string& server) {
        SaveAll();
        rows_.clear();
        directory_ = directory;
        server_ = server;
    }

    const std::string* Get(const std::string& resource, const std::string& key) {
        const auto& rows = Of(resource).rows;
        const auto it = rows.find(key);
        return it == rows.end() ? nullptr : &it->second;
    }
    void Set(const std::string& resource, const std::string& key, const std::string& value) {
        if (key.empty() || key.size() > kMaxKeyBytes) throw mp::Error("the key is empty or too long");
        Saved& s = Of(resource);
        size_t used = key.size() + value.size();
        for (const auto& kv : s.rows) if (kv.first != key) used += kv.first.size() + kv.second.size();
        if (used > kMaxBytes) throw mp::Error("this resource has already saved " + std::to_string(kMaxBytes >> 10) + " KB in this computer");
        s.rows[key] = value;
        s.changed = true;
    }
    void Erase(const std::string& resource, const std::string& key) {
        Saved& s = Of(resource);
        s.changed = s.rows.erase(key) != 0 || s.changed;
    }
    std::vector<std::string> Find(const std::string& resource, const std::string& prefix) {
        std::vector<std::string> keys;
        const auto& rows = Of(resource).rows;
        for (auto it = rows.lower_bound(prefix); it != rows.end() && it->first.compare(0, prefix.size(), prefix) == 0; ++it) keys.push_back(it->first);
        return keys;
    }

    void Step(uint64_t now) {
        if (now < next_) return;
        next_ = now + kSaveEveryMs;
        SaveAll();
    }
    void SaveAll() { for (auto& kv : rows_) if (kv.second.changed) Save(kv.first, kv.second); }

private:
    struct Saved { std::map<std::string, std::string> rows; bool changed = false; };

    static std::wstring Digest(const std::string& name) {
        const std::string hex = HexOf(Bytes(name.begin(), name.end())).substr(0, 32);
        return std::wstring(hex.begin(), hex.end());
    }
    std::wstring Folder() const { return directory_ + L"\\" + Digest(server_); }

    Saved& Of(const std::string& resource) {
        const auto it = rows_.find(resource);
        if (it != rows_.end()) return it->second;
        Saved& s = rows_[resource];
        if (directory_.empty()) return s;
        HANDLE h = CreateFileW((Folder() + L"\\" + Digest(resource)).c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (h == INVALID_HANDLE_VALUE) return s;
        Bytes data(kMaxBytes * 2);
        DWORD read = 0;
        const BOOL ok = ReadFile(h, data.data(), DWORD(data.size()), &read, nullptr);
        CloseHandle(h);
        data.resize(ok ? read : 0);
        try {
            mp::Reader r(data);
            for (size_t n = r.Map(); n > 0; --n) { std::string key = r.Text(); s.rows[std::move(key)] = r.Text(); }
        } catch (const mp::Error&) { s.rows.clear(); }  // damaged: as if there were nothing
        return s;
    }

    void Save(const std::string& resource, Saved& s) const {
        s.changed = false;
        if (directory_.empty()) return;
        mp::Writer w;
        w.Map(s.rows.size());
        for (const auto& kv : s.rows) w.Text(kv.first).Text(kv.second);
        CreateDirectoryW(directory_.c_str(), nullptr);
        CreateDirectoryW(Folder().c_str(), nullptr);
        const std::wstring path = Folder() + L"\\" + Digest(resource), part = path + L".part";
        HANDLE h = CreateFileW(part.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (h == INVALID_HANDLE_VALUE) return;
        DWORD written = 0;
        const bool ok = WriteFile(h, w.Data().data(), DWORD(w.Data().size()), &written, nullptr) && written == w.Data().size();
        CloseHandle(h);
        if (!ok || !MoveFileExW(part.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING)) DeleteFileW(part.c_str());
    }

    std::wstring directory_;
    std::string server_;
    std::map<std::string, Saved> rows_;
    uint64_t next_ = 0;
};

}  // namespace scarlett::script
