// SPDX-License-Identifier: Apache-2.0
// What a resource sends to this client: a list with the SHA-256 of each file. The digest of the list comes
// through the encrypted channel, so nothing that somebody changed on the way, or on this disk, gets to run.
#pragma once

#include "Snet2Crypto.h"
#include "ScriptWire.h"

#include <atomic>
#include <condition_variable>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <system_error>
#include <thread>

namespace scarlett::script {

constexpr size_t kMaxResources = 64, kMaxFiles = 1024;
constexpr uint64_t kMaxPackageBytes = 64ull << 20, kMaxScriptBytes = 16ull << 20, kMaxListBytes = 1ull << 20;

struct PackageFile { std::string sha, path; uint64_t bytes = 0; bool script = false; };

struct Package {
    std::string id, version;
    std::vector<PackageFile> files;  // the scripts in the order in which they load
    std::vector<std::string> exports;
    std::vector<std::pair<std::string, std::string>> metadata;  // in the order of the manifest: a field may appear many times

    /// Null when there is no such entry. The name does not mind the capital letters.
    const std::string* Meta(const std::string& key, int64_t index = 0) const {
        for (const auto& m : metadata) if (_stricmp(m.first.c_str(), key.c_str()) == 0 && index-- == 0) return &m.second;
        return nullptr;
    }
    int64_t MetaCount(const std::string& key) const {
        return std::count_if(metadata.begin(), metadata.end(), [&](const auto& m) { return _stricmp(m.first.c_str(), key.c_str()) == 0; });
    }
    bool Provides(const std::string& name) const {
        return std::any_of(metadata.begin(), metadata.end(), [&](const auto& m) { return m.first == "provide" && _stricmp(m.second.c_str(), name.c_str()) == 0; });
    }

    const PackageFile* Find(const std::string& path) const {
        for (const PackageFile& f : files) if (f.path == path) return &f;
        return nullptr;
    }
};

inline std::string HexOf(const Bytes& data) {
    const auto h = net::crypto::Sha256(data.data(), data.size());
    return net::crypto::ToHex(h.data(), h.size());
}

inline bool IsSha(const std::string& s) {
    return s.size() == 64 && std::all_of(s.begin(), s.end(), [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); });
}

/// The names only identify: no path of a server is ever used on this disk.
inline bool IsPackagePath(const std::string& p) {
    if (p.empty() || p.size() > 512 || p.front() == '/' || p.back() == '/') return false;
    if (std::any_of(p.begin(), p.end(), [](char c) { return uint8_t(c) < 32 || c == '\\' || c == ':'; })) return false;
    return ("/" + p + "/").find("/../") == std::string::npos && p.find("//") == std::string::npos;
}

inline bool ParsePackage(const Bytes& text, const std::string& id, Package& out, std::string& why) {
    out = Package{};
    uint64_t total = 0;
    size_t at = 0, line = 0;
    while (at < text.size()) {
        size_t end = at;
        while (end < text.size() && text[end] != '\n') ++end;
        const std::string s(text.begin() + ptrdiff_t(at), text.begin() + ptrdiff_t(end));
        at = end + 1;
        const size_t sp = s.find(' ');
        const std::string word = s.substr(0, sp), rest = sp == std::string::npos ? "" : s.substr(sp + 1);
        if (line++ == 0) {
            if (s != "scarlett-package 1") { why = "unknown kind of package"; return false; }
        } else if (word == "id") out.id = rest;
        else if (word == "version") out.version = rest;
        else if (word == "script" || word == "file") {
            const size_t a = rest.find(' '), b = a == std::string::npos ? a : rest.find(' ', a + 1);
            PackageFile f;
            f.script = word == "script";
            if (b != std::string::npos) {
                f.sha = rest.substr(0, a);
                const std::string size = rest.substr(a + 1, b - a - 1);
                f.path = rest.substr(b + 1);
                f.bytes = !size.empty() && size.size() <= 9 && size.find_first_not_of("0123456789") == std::string::npos ? std::stoull(size) : UINT64_MAX;
            }
            if (!IsSha(f.sha) || !IsPackagePath(f.path) || f.bytes > (f.script ? kMaxScriptBytes : kMaxPackageBytes)) { why = "a file of the package is not valid"; return false; }
            total += f.bytes;
            out.files.push_back(std::move(f));
            if (out.files.size() > kMaxFiles || total > kMaxPackageBytes) { why = "the package is too big"; return false; }
        } else if (word == "export") out.exports.push_back(rest);
        else if (word == "meta") {
            const size_t k = rest.find(' ');
            if (k != std::string::npos) out.metadata.emplace_back(rest.substr(0, k), rest.substr(k + 1));
        }  // other words belong to later versions
    }
    if (out.id != id) { why = "the package belongs to another resource"; return false; }
    return true;
}

/// Downloads and keeps the files by their digest. Its thread does the slow work; the game only takes what is ready.
class PackageStore {
public:
    /// Content with that digest, up to that size. It runs in the threads of the store, several at once.
    using Fetch = std::function<bool(const std::string& sha, uint64_t maxBytes, Bytes& out)>;
    static constexpr uint64_t kCacheBytes = 2ull << 30;
    static constexpr int kTries = 4;
    static constexpr size_t kLanes = 6;  // files on their way at once: with a server far away, what takes long is waiting for each one

    struct Ready {
        uint32_t ticket = 0;
        std::string error;  // empty when it is complete
        std::shared_ptr<const Package> package;
        std::vector<Bytes> scripts;
    };

    PackageStore() = default;
    PackageStore(const PackageStore&) = delete;
    PackageStore& operator=(const PackageStore&) = delete;
    /// When the process ends its threads are already gone, and waiting for them would block it.
    ~PackageStore() { if (thread_.joinable()) thread_.detach(); }

    void Open(std::wstring directory, Fetch fetch) {
        directory_ = std::move(directory);
        fetch_ = std::move(fetch);
    }

    void Want(uint32_t ticket, std::string id, const Bytes& digest) {
        std::lock_guard<std::mutex> lock(mu_);
        jobs_.push_back(Job{ticket, epoch_, std::move(id), net::crypto::ToHex(digest.data(), digest.size())});
        if (!thread_.joinable()) thread_ = std::thread([this] { Work(); });
        wake_.notify_one();
    }

    /// Nobody waits for what was asked before.
    void Cancel() {
        std::lock_guard<std::mutex> lock(mu_);
        ++epoch_;
        jobs_.clear();
        ready_.clear();
        wake_.notify_all();
    }

    std::vector<Ready> Take() {
        std::lock_guard<std::mutex> lock(mu_);
        return std::exchange(ready_, {});
    }

    void Stop() {
        {
            std::lock_guard<std::mutex> lock(mu_);
            stop_ = true;
            ++epoch_;
            wake_.notify_all();
        }
        if (thread_.joinable()) thread_.join();
        stop_ = false;
    }

    /// Something of the plugin itself. Its digest, or nothing when it could not be written.
    std::string Add(const Bytes& data) const {
        const std::string sha = HexOf(data);
        Bytes there;
        if (ReadCached(sha, data.size(), there)) return sha;
        Keep(sha, data);
        return ReadCached(sha, data.size(), there) ? sha : std::string();
    }

    /// From what is already on this disk, checked again. Any thread.
    bool ReadCached(const std::string& sha, uint64_t maxBytes, Bytes& out) const {
        if (!IsSha(sha) || !ReadWhole(PathOf(sha), maxBytes, out)) return false;
        return HexOf(out) == sha;
    }

private:
    struct Job { uint32_t ticket; uint32_t epoch; std::string id, sha; };

    void Work() {
        TrimCache();
        std::unique_lock<std::mutex> lock(mu_);
        while (!stop_) {
            if (jobs_.empty()) { wake_.wait(lock); continue; }
            const Job job = std::move(jobs_.front());
            jobs_.pop_front();
            lock.unlock();
            Ready r = Get(job);
            lock.lock();
            if (job.epoch == epoch_) ready_.push_back(std::move(r));
        }
    }

    Ready Get(const Job& job) {
        Ready r;
        r.ticket = job.ticket;
        Bytes text;
        auto package = std::make_shared<Package>();
        if (!Obtain(job, job.sha, kMaxListBytes, UINT64_MAX, text, r.error) || !ParsePackage(text, job.id, *package, r.error)) return r;
        const std::vector<PackageFile>& files = package->files;
        std::vector<Bytes> got(files.size());
        std::vector<std::string> why(files.size());
        std::atomic<size_t> next{0};
        std::atomic<bool> bad{false};
        const auto lane = [&] {
            for (size_t i = next++; i < files.size() && !bad; i = next++) {
                if (!Obtain(job, files[i].sha, files[i].bytes, files[i].bytes, got[i], why[i])) bad = true;
                else if (!files[i].script) Bytes().swap(got[i]);  // it is on the disk, for whoever asks
            }
        };
        std::vector<std::thread> others;
        try {
            while (others.size() + 1 < (std::min)(kLanes, files.size())) others.emplace_back(lane);
        } catch (const std::system_error&) { /* no more threads: the ones that there are do it */ }
        lane();
        for (std::thread& t : others) t.join();
        for (size_t i = 0; i < files.size(); ++i)
            if (!why[i].empty()) { r.error = files[i].path + ": " + why[i]; return r; }
        for (size_t i = 0; i < files.size(); ++i)
            if (files[i].script) r.scripts.push_back(std::move(got[i]));
        r.package = std::move(package);
        return r;
    }

    bool Obtain(const Job& job, const std::string& sha, uint64_t maxBytes, uint64_t exact, Bytes& out, std::string& why) {
        if (ReadCached(sha, maxBytes, out)) return true;
        bool altered = false;
        for (int i = 0; i < kTries; ++i) {
            {
                std::unique_lock<std::mutex> lock(mu_);
                if (i > 0) wake_.wait_for(lock, std::chrono::milliseconds(300 << i), [&] { return stop_ || epoch_ != job.epoch; });
                if (stop_ || epoch_ != job.epoch) { why = "cancelled"; return false; }
            }
            out.clear();
            if (!fetch_ || !fetch_(sha, maxBytes, out)) continue;
            if (HexOf(out) == sha && (exact == UINT64_MAX || out.size() == exact)) { Keep(sha, out); return true; }
            altered = true;
        }
        why = altered ? "what arrived is not what the server announced" : "it could not be downloaded";
        return false;
    }

    std::wstring PathOf(const std::string& sha) const {
        return directory_ + L"\\" + std::wstring(sha.begin(), sha.begin() + 2) + L"\\" + std::wstring(sha.begin(), sha.end());
    }

    static bool ReadWhole(const std::wstring& path, uint64_t maxBytes, Bytes& out) {
        HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (h == INVALID_HANDLE_VALUE) return false;
        LARGE_INTEGER size{};
        bool ok = GetFileSizeEx(h, &size) && uint64_t(size.QuadPart) <= maxBytes;
        if (ok) {
            out.resize(size_t(size.QuadPart));
            DWORD read = 0;
            ok = out.empty() || (ReadFile(h, out.data(), DWORD(out.size()), &read, nullptr) && read == out.size());
        }
        CloseHandle(h);
        return ok;
    }

    /// First with another name: a file cut halfway never carries the name of a digest.
    void Keep(const std::string& sha, const Bytes& data) const {
        const std::wstring path = PathOf(sha), part = path + L".part" + std::to_wstring(GetCurrentThreadId());
        CreateDirectoryW(directory_.c_str(), nullptr);
        CreateDirectoryW(path.substr(0, path.rfind(L'\\')).c_str(), nullptr);
        HANDLE h = CreateFileW(part.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (h == INVALID_HANDLE_VALUE) return;
        DWORD written = 0;
        const bool ok = data.empty() || (WriteFile(h, data.data(), DWORD(data.size()), &written, nullptr) && written == data.size());
        CloseHandle(h);
        if (!ok || !MoveFileExW(part.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING)) DeleteFileW(part.c_str());
    }

    /// Over the limit, what was downloaded longest ago goes first. Only files that this class wrote.
    void TrimCache() const {
        struct Old { uint64_t time, bytes; std::wstring path; };
        std::vector<Old> all;
        uint64_t total = 0;
        for (int i = 0; i < 256; ++i) {
            wchar_t folder[4];
            swprintf_s(folder, L"%02x", i);
            const std::wstring dir = directory_ + L"\\" + folder + L"\\";
            WIN32_FIND_DATAW f{};
            HANDLE h = FindFirstFileW((dir + L"*").c_str(), &f);
            if (h == INVALID_HANDLE_VALUE) continue;
            do {
                const std::wstring name = f.cFileName;
                if ((f.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || name.size() != 64) continue;
                const uint64_t bytes = uint64_t(f.nFileSizeHigh) << 32 | f.nFileSizeLow;
                all.push_back(Old{uint64_t(f.ftLastWriteTime.dwHighDateTime) << 32 | f.ftLastWriteTime.dwLowDateTime, bytes, dir + name});
                total += bytes;
            } while (FindNextFileW(h, &f));
            FindClose(h);
        }
        if (total <= kCacheBytes) return;
        std::sort(all.begin(), all.end(), [](const Old& a, const Old& b) { return a.time < b.time; });
        for (const Old& o : all) {
            if (total <= kCacheBytes / 4 * 3) break;
            if (DeleteFileW(o.path.c_str())) total -= o.bytes;
        }
    }

    std::wstring directory_;
    Fetch fetch_;
    mutable std::mutex mu_;
    std::condition_variable wake_;
    std::deque<Job> jobs_;
    std::vector<Ready> ready_;
    std::thread thread_;
    uint32_t epoch_ = 0;
    bool stop_ = false;
};

}  // namespace scarlett::script
