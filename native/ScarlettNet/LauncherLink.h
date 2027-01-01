// SPDX-License-Identifier: Apache-2.0
// What the plugin knows of the launcher. Only the launcher has the identity of the player, so only it can enter a server.
#pragma once

#include <windows.h>

#include <condition_variable>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace scarlett::launcher {

/// With two games in a PC each one has its launcher. The one that opened this game says which it is.
inline std::wstring Own(std::wstring name) {
    wchar_t profile[32]{};
    const DWORD n = GetEnvironmentVariableW(L"SCARLETT_LAUNCHER", profile, 32);
    if (n > 0 && n < 32) name.append(L".").append(profile);
    return name;
}

/// The launcher keeps this name from when it opens until it closes, so that there is only one.
inline bool IsOpen() {
    HANDLE h = OpenMutexW(SYNCHRONIZE, FALSE, Own(L"Local\\ScarlettLauncher.SingleInstance").c_str());
    if (h == nullptr) return GetLastError() == ERROR_ACCESS_DENIED;  // it is there, and it runs as administrator
    CloseHandle(h);
    return true;
}

/// What the launcher answers: one line of JSON for each one. Its own thread waits for it, and nobody else does.
class Line {
public:
    static constexpr const wchar_t* kPipe = L"\\\\.\\pipe\\";
    static constexpr const wchar_t* kName = L"ScarlettLauncher.Game.v1";
    static constexpr DWORD kPatienceMs = 4000;
    static constexpr size_t kMaxAnswer = 4u << 20, kMaxWaiting = 32;

    struct Answer { bool heard = false; std::string text; };

    Line() = default;
    Line(const Line&) = delete;
    Line& operator=(const Line&) = delete;
    /// When the process ends its thread is already gone, and waiting for it would block it.
    ~Line() { if (thread_.joinable()) thread_.detach(); }

    /// Another name is only for the checks.
    void Start(std::wstring name = Own(kName)) {
        if (thread_.joinable()) return;
        name_ = kPipe + name;
        halt_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        thread_ = std::thread([this] { Work(); });
    }
    void Stop() {
        { std::lock_guard<std::mutex> lock(mu_); stop_ = true; wake_.notify_all(); }
        if (halt_) SetEvent(halt_);
        if (thread_.joinable()) thread_.join();
        if (halt_) { CloseHandle(halt_); halt_ = nullptr; }
    }

    /// Every one that is taken has its answer, also when nobody heard it.
    bool Ask(std::string order) {
        std::lock_guard<std::mutex> lock(mu_);
        if (asked_.size() >= kMaxWaiting) return false;
        asked_.push_back(std::move(order));
        wake_.notify_one();
        return true;
    }
    std::vector<Answer> Take() { std::lock_guard<std::mutex> lock(mu_); return std::exchange(answers_, {}); }

private:
    void Work() {
        std::unique_lock<std::mutex> lock(mu_);
        while (!stop_) {
            if (asked_.empty()) { wake_.wait(lock); continue; }
            const std::string order = std::move(asked_.front());
            asked_.pop_front();
            lock.unlock();
            Answer a;
            a.heard = Once(order + "\n", a.text);
            lock.lock();
            answers_.push_back(std::move(a));
        }
    }

    bool Once(const std::string& order, std::string& out) {
        const ULONGLONG end = GetTickCount64() + kPatienceMs;
        // It attends one at a time, and between two of them there is a moment without anybody.
        HANDLE pipe = INVALID_HANDLE_VALUE;
        for (int i = 0; i < 20 && pipe == INVALID_HANDLE_VALUE; ++i) {
            if (i > 0 && WaitForSingleObject(halt_, 25) == WAIT_OBJECT_0) return false;
            pipe = CreateFileW(name_.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, FILE_FLAG_OVERLAPPED | SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION, nullptr);
            if (pipe == INVALID_HANDLE_VALUE && GetLastError() != ERROR_PIPE_BUSY && GetLastError() != ERROR_FILE_NOT_FOUND) return false;
        }
        if (pipe == INVALID_HANDLE_VALUE) return false;
        const HANDLE done = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        bool whole = false;
        size_t sent = 0;
        while (sent < order.size()) {
            const DWORD n = Move(pipe, done, end, const_cast<char*>(order.data()) + sent, DWORD(order.size() - sent), true);
            if (n == 0) break;
            sent += n;
        }
        char some[8192];
        while (sent == order.size() && !whole && out.size() < kMaxAnswer) {
            const DWORD n = Move(pipe, done, end, some, sizeof(some), false);
            if (n == 0) break;
            out.append(some, n);
            whole = out.back() == '\n';
        }
        if (whole) out.pop_back();
        CloseHandle(done);
        CloseHandle(pipe);
        return whole;
    }

    /// Bytes that went or came. 0: it ended, it took too long, or the game closes.
    DWORD Move(HANDLE pipe, HANDLE done, ULONGLONG end, char* data, DWORD size, bool write) {
        OVERLAPPED way{};
        way.hEvent = done;
        ResetEvent(done);
        DWORD n = 0;
        if (!(write ? WriteFile(pipe, data, size, nullptr, &way) : ReadFile(pipe, data, size, nullptr, &way)) && GetLastError() != ERROR_IO_PENDING) return 0;
        const ULONGLONG now = GetTickCount64();
        const HANDLE signs[2] = {done, halt_};
        if (WaitForMultipleObjects(2, signs, FALSE, now < end ? DWORD(end - now) : 0) != WAIT_OBJECT_0) CancelIoEx(pipe, &way);
        return GetOverlappedResult(pipe, &way, &n, TRUE) ? n : 0;  // it waits for the end: until then, Windows still writes here
    }

    std::wstring name_;
    HANDLE halt_ = nullptr;
    std::thread thread_;
    std::mutex mu_;
    std::condition_variable wake_;
    std::deque<std::string> asked_;
    std::vector<Answer> answers_;
    bool stop_ = false;
};

}  // namespace scarlett::launcher
