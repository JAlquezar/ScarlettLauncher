// SPDX-License-Identifier: Apache-2.0
// What time it is on the server. Every log carries it, so what two games and the server wrote can be put side by side.
#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <cstdint>
#include <mutex>

namespace scarlett::trace {

class ServerClock {
public:
    static constexpr double kKeepMs = 30000.0;

    static ServerClock& Global() { static ServerClock clock; return clock; }

    /// Milliseconds of this PC that only go forward.
    static double LocalMs() {
        static const double perMs = [] { LARGE_INTEGER f{}; QueryPerformanceFrequency(&f); return double(f.QuadPart) / 1000.0; }();
        LARGE_INTEGER c{};
        QueryPerformanceCounter(&c);
        return double(c.QuadPart) / perMs;
    }

    static int64_t UtcMs() {
        FILETIME t{};
        GetSystemTimePreciseAsFileTime(&t);
        return static_cast<int64_t>(((static_cast<uint64_t>(t.dwHighDateTime) << 32) | t.dwLowDateTime) / 10000ULL) - 11644473600000LL;
    }

    /// The answer to a ping has just arrived. The faster it came back, the better it tells the time.
    void Heard(uint64_t serverMs, double rttMs, double nowMs = LocalMs()) {
        // Before 2020 or after 2100 it is not a time.
        if (serverMs < 1577836800000ULL || serverMs > 4102444800000ULL) return;
        std::lock_guard<std::mutex> lock(mu_);
        if (known_ && rttMs > rtt_ + 0.5 && nowMs - heardMs_ < kKeepMs) return;
        ahead_ = double(serverMs) + rttMs * 0.5 - nowMs;
        rtt_ = rttMs;
        heardMs_ = nowMs;
        known_ = true;
    }

    /// Another server, another clock.
    void Forget() { std::lock_guard<std::mutex> lock(mu_); known_ = false; }

    bool Known() const { std::lock_guard<std::mutex> lock(mu_); return known_; }

    /// Milliseconds since 1970 for the server. The clock of this PC while no server has told it.
    int64_t NowMs(double nowMs = LocalMs()) const {
        std::lock_guard<std::mutex> lock(mu_);
        return known_ ? static_cast<int64_t>(ahead_ + nowMs) : UtcMs();
    }

private:
    mutable std::mutex mu_;
    double ahead_ = 0.0, rtt_ = 0.0, heardMs_ = 0.0;
    bool known_ = false;
};

}  // namespace scarlett::trace
