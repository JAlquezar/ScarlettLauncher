// SPDX-License-Identifier: Apache-2.0
// The life of everything that is not a player: when it appears and disappears here, how far away, and why. One line per event, with
// the time of the server and the same names as the log of the server, so both can be read as one.
#pragma once

#include "LineFile.h"
#include "ServerClock.h"
#include "SessionLogs.h"

#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <mutex>
#include <string>
#include <vector>

namespace scarlett::trace {

/// One line of JSON. The names are ours and need no escaping.
class JsonLine {
public:
    JsonLine() { s_.reserve(224); s_ = "{"; }
    JsonLine& Text(const char* name, const std::string& v) {
        Name(name);
        s_ += '"';
        for (unsigned char c : v) {
            if (c == '"' || c == '\\') s_ += '\\';
            if (c >= 0x20) s_ += static_cast<char>(c);
        }
        s_ += '"';
        return *this;
    }
    JsonLine& Int(const char* name, long long v) { Name(name); s_ += std::to_string(v); return *this; }
    JsonLine& Num(const char* name, double v, int decimals = 1) { Name(name); s_ += Number(v, decimals); return *this; }
    JsonLine& Hex(const char* name, uint64_t v) {
        char b[24];
        std::snprintf(b, sizeof(b), "\"0x%llX\"", static_cast<unsigned long long>(v));
        Name(name);
        s_ += b;
        return *this;
    }
    /// Already written as JSON.
    JsonLine& Raw(const char* name, const std::string& v) { Name(name); s_ += v; return *this; }
    std::string End() const { return s_ + "}\n"; }

    static std::string Number(double v, int decimals) {
        char b[32];
        std::snprintf(b, sizeof(b), "%.*f", decimals, std::isfinite(v) ? v : 0.0);
        return b;
    }

private:
    void Name(const char* name) {
        if (s_.size() > 1) s_ += ',';
        s_ += '"';
        s_ += name;
        s_ += "\":";
    }
    std::string s_;
};

class WorldLog {
public:
    static constexpr size_t kSessionsKept = 10, kMostWaiting = 4 * 1024 * 1024;
    static constexpr uint64_t kMostBytes = 48ULL * 1024ULL * 1024ULL;

    static WorldLog& Global() { static WorldLog log; return log; }

    void Configure(const std::wstring& dir) {
        std::lock_guard<std::mutex> file(fileMu_);
        dir_ = dir.empty() ? L"." : dir;
        StartFile();
        on_.store(true, std::memory_order_release);
    }

    /// For the tests: the lines stay here instead of going to a file.
    void Keep(std::vector<std::string>* lines) {
        std::lock_guard<std::mutex> lock(mu_);
        kept_ = lines;
        on_.store(lines != nullptr, std::memory_order_release);
    }
    bool On() const { return on_.load(std::memory_order_acquire); }

    /// Beginning of every line. "tag" is what to filter by: car, npc, me, peer, act.
    static JsonLine Event(const char* tag, const char* ev) {
        JsonLine l;
        l.Int("t", ServerClock::Global().NowMs());
        if (!ServerClock::Global().Known()) l.Int("local", 1);
        l.Text("tag", tag).Text("ev", ev);
        return l;
    }

    void Write(const JsonLine& line) {
        if (!On()) return;
        const std::string text = line.End();
        std::lock_guard<std::mutex> lock(mu_);
        if (kept_ != nullptr) kept_->push_back(text);
        else if (pending_.size() < kMostWaiting) pending_ += text;
    }

    /// From another thread than the one of the game: a busy street gives many lines per frame, and the disk may take its time.
    void Flush() {
        std::lock_guard<std::mutex> file(fileMu_);
        std::string text;
        { std::lock_guard<std::mutex> lock(mu_); text.swap(pending_); }
        if (text.empty() || path_.empty()) return;
        file_.Append(path_, text);
        written_ += text.size();
        if (written_ >= kMostBytes) StartFile();
    }

private:
    void StartFile() {
        file_.Close();
        path_ = dir_ + L"\\scarlett_world.jsonl";
        ArchiveSessionLog(dir_, L"scarlett_world", L".jsonl", kSessionsKept);
        written_ = 0;
    }

    std::mutex mu_, fileMu_;
    LineFile file_;
    std::wstring dir_, path_;
    std::string pending_;
    std::vector<std::string>* kept_ = nullptr;
    uint64_t written_ = 0;
    std::atomic<bool> on_{false};
};

}  // namespace scarlett::trace
