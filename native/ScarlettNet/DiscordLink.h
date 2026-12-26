// SPDX-License-Identifier: Apache-2.0
// What the Discord of this player shows under their name, when a resource of the server asks for it. It speaks with the program that is
// open in this computer through its pipe, as its public documentation of Rich Presence says. There is no account nor key here.
#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>

namespace scarlett::script {

struct Presence {
    std::string app, text, state, large, largeText, little, littleText;
    struct Button { std::string label, url; } buttons[2];
    bool Shown() const { return !app.empty() && !text.empty(); }
    bool operator==(const Presence& o) const {
        return app == o.app && text == o.text && state == o.state && large == o.large && largeText == o.largeText && little == o.little && littleText == o.littleText &&
            buttons[0].label == o.buttons[0].label && buttons[0].url == o.buttons[0].url && buttons[1].label == o.buttons[1].label && buttons[1].url == o.buttons[1].url;
    }
};

inline std::string JsonQuote(const std::string& s) {
    std::string out = "\"";
    for (const char c : s) {
        if (c == '"' || c == '\\') { out += '\\'; out += c; }
        else if (static_cast<unsigned char>(c) < 0x20) { char t[8]; std::snprintf(t, sizeof(t), "\\u%04x", unsigned(static_cast<unsigned char>(c))); out += t; }
        else out += c;
    }
    return out + "\"";
}

/// The order for Discord. Its texts have from 2 to 128 letters, and it refuses the whole activity when one does not.
inline std::string PresenceOrder(const Presence& p, uint32_t pid, int64_t since, uint32_t nonce) {
    const auto text = [](const std::string& s) { return s.size() < 2 ? s + std::string(2 - s.size(), ' ') : s; };
    std::string a = "null";
    if (p.Shown()) {
        a = "{\"details\":" + JsonQuote(text(p.text));
        if (!p.state.empty()) a += ",\"state\":" + JsonQuote(text(p.state));
        a += ",\"timestamps\":{\"start\":" + std::to_string(since) + "}";
        if (!p.large.empty() || !p.little.empty()) {
            std::string images;
            const auto add = [&](const char* key, const std::string& value) { if (!value.empty()) images += (images.empty() ? "\"" : ",\"") + std::string(key) + "\":" + JsonQuote(text(value)); };
            add("large_image", p.large);
            if (!p.large.empty()) add("large_text", p.largeText);
            add("small_image", p.little);
            if (!p.little.empty()) add("small_text", p.littleText);
            a += ",\"assets\":{" + images + "}";
        }
        std::string buttons;
        for (const auto& b : p.buttons) if (!b.label.empty() && !b.url.empty()) buttons += (buttons.empty() ? "" : ",") + std::string("{\"label\":") + JsonQuote(b.label) + ",\"url\":" + JsonQuote(b.url) + "}";
        if (!buttons.empty()) a += ",\"buttons\":[" + buttons + "]";
        a += "}";
    }
    return "{\"cmd\":\"SET_ACTIVITY\",\"args\":{\"pid\":" + std::to_string(pid) + ",\"activity\":" + a + "},\"nonce\":\"" + std::to_string(nonce) + "\"}";
}

class DiscordLink {
public:
    static constexpr DWORD kGapMs = 4000, kRetryMs = 30000;  // Discord takes five changes every twenty seconds

    ~DiscordLink() { Stop(); }

    /// From the thread of the game. The first one that shows something starts the thread.
    void Show(const Presence& p) {
        {
            std::lock_guard<std::mutex> lock(mu_);
            if (p == wanted_) return;
            wanted_ = p;
            changed_ = true;
        }
        if (allowed_.load() && p.Shown() && !thread_.joinable()) thread_ = std::thread([this] { Run(); });
        wake_.notify_all();
    }
    /// The player decides, whatever the server asks for.
    void Allow(bool on) {
        allowed_.store(on);
        Presence now;
        { std::lock_guard<std::mutex> lock(mu_); changed_ = true; now = wanted_; }
        if (on && now.Shown() && !thread_.joinable()) thread_ = std::thread([this] { Run(); });
        wake_.notify_all();
    }
    bool Allowed() const { return allowed_.load(); }
    void Stop() {
        { std::lock_guard<std::mutex> lock(mu_); stop_ = true; }
        wake_.notify_all();
        if (thread_.joinable()) { CancelSynchronousIo(thread_.native_handle()); thread_.join(); }
    }
#ifdef SCARLETT_FAKE_GAME
    std::wstring pipe = L"\\\\.\\pipe\\discord-ipc-";
#else
    const std::wstring pipe = L"\\\\.\\pipe\\discord-ipc-";
#endif

private:
    bool Write(uint32_t code, const std::string& body) {
        std::string raw(8, '\0');
        const uint32_t size = uint32_t(body.size());
        std::memcpy(&raw[0], &code, 4);
        std::memcpy(&raw[4], &size, 4);
        raw += body;
        DWORD n = 0;
        return WriteFile(link_, raw.data(), DWORD(raw.size()), &n, nullptr) && n == raw.size();
    }
    /// What Discord says is thrown away, but it has to be read or its pipe fills up. False when it closed.
    bool Listen() {
        DWORD there = 0;
        while (PeekNamedPipe(link_, nullptr, 0, nullptr, &there, nullptr) && there >= 8) {
            uint32_t head[2]{};
            DWORD n = 0;
            if (!ReadFile(link_, head, 8, &n, nullptr) || n != 8 || head[1] > 65536) return false;
            std::string body(head[1], '\0');
            if (head[1] != 0 && (!ReadFile(link_, &body[0], head[1], &n, nullptr) || n != head[1])) return false;
            if (head[0] == 2) return false;
            if (head[0] == 3 && !Write(4, body)) return false;
        }
        return GetLastError() != ERROR_BROKEN_PIPE;
    }
    bool Open(const std::string& app) {
        for (int i = 0; i < 10; ++i) {
            link_ = CreateFileW((pipe + std::to_wstring(i)).c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION, nullptr);
            if (link_ == INVALID_HANDLE_VALUE) continue;
            if (Write(0, "{\"v\":1,\"client_id\":" + JsonQuote(app) + "}")) { app_ = app; return true; }
            Close();
        }
        return false;
    }
    void Close() {
        if (link_ != INVALID_HANDLE_VALUE) CloseHandle(link_);
        link_ = INVALID_HANDLE_VALUE;
        app_.clear();
    }
    void Run() {
        FILETIME t{};
        GetSystemTimeAsFileTime(&t);
        const int64_t since = int64_t((uint64_t(t.dwHighDateTime) << 32 | t.dwLowDateTime) / 10000000ULL - 11644473600ULL);
        uint32_t nonce = 0;
        for (;;) {
            Presence p;
            {
                std::unique_lock<std::mutex> lock(mu_);
                wake_.wait_for(lock, std::chrono::milliseconds(kRetryMs), [this] { return stop_ || changed_; });
                if (stop_) break;
                p = wanted_;
                changed_ = false;
            }
            if (!allowed_.load()) p = Presence{};
            SetLastError(0);
            if (link_ != INVALID_HANDLE_VALUE && (!Listen() || (p.Shown() && p.app != app_))) Close();  // another application is another door
            const bool begin = link_ == INVALID_HANDLE_VALUE;
            if (begin && (!p.Shown() || !Open(p.app))) continue;
            if (!begin && p == shown_) continue;
            if (!Write(1, PresenceOrder(p, GetCurrentProcessId(), since, ++nonce))) { Close(); continue; }
            shown_ = p;
            std::unique_lock<std::mutex> lock(mu_);
            if (wake_.wait_for(lock, std::chrono::milliseconds(kGapMs), [this] { return stop_; })) break;
        }
        Close();  // Discord takes the activity away when the pipe closes
    }

    std::mutex mu_;
    std::condition_variable wake_;
    std::thread thread_;
    Presence wanted_, shown_;
    bool changed_ = false, stop_ = false;
    std::atomic<bool> allowed_{true};
    HANDLE link_ = INVALID_HANDLE_VALUE;
    std::string app_;
};

}  // namespace scarlett::script
