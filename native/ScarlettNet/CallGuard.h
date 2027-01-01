// SPDX-License-Identifier: Apache-2.0
// Every call to a function of the game goes through here. It knows which one is running, how long the slowest took, and what to do
// when one fails inside: every function takes the same lock when it enters and gives it back when it leaves, so one that fails half
// way keeps it. The next script waits for that lock for ever, and thirty seconds later the game closes itself. That is how the sixth
// game between two ended. Here the lock is given back, whatever failed is written down, and the game goes on.
#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <intrin.h>

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace scarlett::calls {

struct Call {
    uintptr_t rva = 0;
    uint64_t args[3]{};
    int32_t count = 0;
};

struct Fault {
    Call call;
    uint32_t code = 0;
    uintptr_t at = 0;       // where in the game, or the whole address if it was not in the game
    int32_t given = -1;     // times that the lock was given back, or -1 if this build has another one
    bool blocked = false;   // not called again
};

/// After so many, something is wrong for good: the next one stops the plugin, like before.
inline constexpr uint32_t kMostFaults = 16;
/// An order that failed so many times is not given again. A question is: its answer is zero, and somebody waits for it.
inline constexpr uint32_t kMostOfOne = 2;
inline constexpr double kSlowMs = 2.0;
/// The last functions that were called, for whoever writes down where the game fell (CrashLog.h).
inline constexpr int kRemembered = 8;

namespace detail {

using LockFn = void(__fastcall*)(void*);

struct Room {
    std::atomic<uintptr_t> base{0};
    std::atomic<LockFn> enter{nullptr}, leave{nullptr};
    std::atomic<void*> gate{nullptr};
    std::atomic<uint32_t> faults{0};
    std::atomic<uintptr_t> blocked[kMostFaults]{};
    std::atomic<uintptr_t> slowest{0};
    std::atomic<uint64_t> slowestTicks{0}, slowTicks{4000000};
    std::atomic<uintptr_t> last[kRemembered]{};
    std::atomic<uint32_t> lastAt{0};
    std::atomic<void*> registry{nullptr};
    std::atomic<const uint32_t*> tasks{nullptr};
    std::atomic<size_t> taskCount{0};
    std::atomic<bool> ordered{true};
    std::atomic<uint32_t> inOrder{0};
    std::atomic<uint64_t> longestWait{0};
    std::mutex mu;
    std::vector<Fault> untold;
    std::vector<std::pair<uintptr_t, uint32_t>> times;
};
inline Room& TheRoom() { static Room r; return r; }

inline thread_local Call t_now{};
inline thread_local int32_t t_depth = 0;

/// How many times this thread has the lock. It has to be asked with the lock in hand: the count of another thread says nothing.
inline int32_t Depth(void* gate) { return *reinterpret_cast<const volatile int32_t*>(static_cast<const uint8_t*>(gate) + 0x10); }

inline int32_t GiveBackOf(void* gate, int32_t before) noexcept {
    Room& r = TheRoom();
    const LockFn enter = r.enter.load(std::memory_order_acquire), leave = r.leave.load(std::memory_order_acquire);
    if (enter == nullptr || leave == nullptr || gate == nullptr) return -1;
    __try {
        enter(gate);
        const int32_t extra = (std::max)(0, (std::min)(64, Depth(gate) - 1 - before));
        for (int32_t i = 0; i <= extra; ++i) leave(gate);
        return extra;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
inline int32_t GiveBack(int32_t before) noexcept { return GiveBackOf(TheRoom().gate.load(std::memory_order_acquire), before); }

/// The game has a list of the tasks that were given. Once per frame it takes the lock of that list and then the one of each character
/// (0x01EC84F0). Some functions take them the other way round: it is seen at 0x044D26E0 and 0x044F8320, and the others that give or
/// take away tasks call code that only exists while the game runs, so they are not ruled out. If both happen at once, each waits for
/// the other for ever. So before one of those functions, this takes the lock of all the functions and then the one of the list.
/// @return how many times this thread had the lock of the list before, or -1 if this function needs none of this
inline int32_t InOrder(uintptr_t rva) noexcept {
    Room& r = TheRoom();
    void* registry = r.registry.load(std::memory_order_acquire);
    if (registry == nullptr || !r.ordered.load(std::memory_order_relaxed)) return -1;
    const uint32_t* tasks = r.tasks.load(std::memory_order_acquire);
    if (!std::binary_search(tasks, tasks + r.taskCount.load(std::memory_order_acquire), static_cast<uint32_t>(rva))) return -1;
    const LockFn enter = r.enter.load(std::memory_order_acquire);
    void* gate = r.gate.load(std::memory_order_acquire);
    if (enter == nullptr || gate == nullptr) return -1;
    enter(gate);
    const uint64_t from = __rdtsc();
    enter(registry);
    const uint64_t waited = __rdtsc() - from;
    if (waited > r.longestWait.load(std::memory_order_relaxed)) r.longestWait.store(waited, std::memory_order_relaxed);
    r.inOrder.fetch_add(1, std::memory_order_relaxed);
    return Depth(registry) - 1;
}
inline void OutOfOrder() noexcept {
    Room& r = TheRoom();
    const LockFn leave = r.leave.load(std::memory_order_acquire);
    leave(r.registry.load(std::memory_order_acquire));
    leave(r.gate.load(std::memory_order_acquire));
}

inline int Filter(const EXCEPTION_POINTERS* e, uint32_t* code, uintptr_t* at) noexcept {
    const EXCEPTION_RECORD* x = e != nullptr ? e->ExceptionRecord : nullptr;
    *code = x != nullptr ? x->ExceptionCode : 0;
    *at = x != nullptr ? reinterpret_cast<uintptr_t>(x->ExceptionAddress) : 0;
    if (*code == EXCEPTION_STACK_OVERFLOW || TheRoom().faults.load(std::memory_order_relaxed) >= kMostFaults) return EXCEPTION_CONTINUE_SEARCH;
    return EXCEPTION_EXECUTE_HANDLER;
}

__declspec(noinline) inline void Failed(const Call& call, uint32_t code, uintptr_t at, bool order) {
    Room& r = TheRoom();
    Fault f;
    f.call = call;
    f.code = code;
    const uintptr_t base = r.base.load(std::memory_order_relaxed);
    f.at = base != 0 && at >= base ? at - base : at;
    f.given = GiveBack(t_depth);
    const uint32_t n = r.faults.fetch_add(1, std::memory_order_relaxed);
    std::lock_guard<std::mutex> lock(r.mu);
    auto it = std::find_if(r.times.begin(), r.times.end(), [&](const auto& t) { return t.first == call.rva; });
    if (it == r.times.end()) it = r.times.insert(r.times.end(), {call.rva, 0});
    if (++it->second >= kMostOfOne && order && n < kMostFaults) {
        r.blocked[n].store(call.rva, std::memory_order_release);
        f.blocked = true;
    }
    if (r.untold.size() < 32) r.untold.push_back(f);
}

inline bool Blocked(uintptr_t rva) {
    Room& r = TheRoom();
    if (r.faults.load(std::memory_order_relaxed) == 0) return false;
    for (const auto& b : r.blocked) if (b.load(std::memory_order_acquire) == rva) return true;
    return false;
}

__declspec(noinline) inline void Slow(uintptr_t rva, uint64_t ticks) {
    Room& r = TheRoom();
    uint64_t most = r.slowestTicks.load(std::memory_order_relaxed);
    while (ticks > most) if (r.slowestTicks.compare_exchange_weak(most, ticks)) { r.slowest.store(rva, std::memory_order_relaxed); return; }
}

}  // namespace detail

/// The lock that the functions of the game share. Only once it is known to be there.
inline void UseLock(uintptr_t base, detail::LockFn enter, detail::LockFn leave, void* gate) {
    detail::Room& r = detail::TheRoom();
    r.base.store(base);
    r.leave.store(leave);
    r.gate.store(gate);
    r.enter.store(enter);
}
/// @param tasks the functions that give and take away tasks, in order; the list has to last
inline void UseTaskOrder(void* registry, const uint32_t* tasks, size_t count) {
    detail::Room& r = detail::TheRoom();
    r.tasks.store(tasks);
    r.taskCount.store(count);
    r.registry.store(registry);
}
inline void OrderTasks(bool on) { detail::TheRoom().ordered.store(on); }
inline uint32_t TasksInOrder() { return detail::TheRoom().inOrder.load(std::memory_order_relaxed); }
inline uintptr_t Base() { return detail::TheRoom().base.load(std::memory_order_relaxed); }

/// Before this plugin starts its turn: what the game itself holds in this thread is not to be given back.
inline void Begin() noexcept {
    detail::Room& r = detail::TheRoom();
    const detail::LockFn enter = r.enter.load(std::memory_order_acquire), leave = r.leave.load(std::memory_order_acquire);
    void* gate = r.gate.load(std::memory_order_acquire);
    detail::t_now = Call{};
    if (enter == nullptr || leave == nullptr || gate == nullptr) return;
    enter(gate);
    detail::t_depth = detail::Depth(gate) - 1;
    leave(gate);
}
/// Something failed outside of a function of the game, or there were too many.
inline int32_t GiveBack() noexcept { return detail::GiveBack(detail::t_depth); }
/// The one that is running in this thread. Without a number, none.
inline Call Running() { return detail::t_now; }

/// @param order nobody waits for an answer.
/// @return false if it failed inside the game, or if it is one that is not called any more.
__declspec(noinline) inline bool Run(uintptr_t rva, void(__fastcall* fn)(void*), void* ctx, const uint64_t* args, int32_t count, bool order) {
    if (detail::Blocked(rva)) return false;
    Call& now = detail::t_now;
    const Call before = now;
    now.rva = rva;
    now.count = count;
    for (int32_t i = 0; i < 3; ++i) now.args[i] = i < count ? args[i] : 0;
    {
        // Almost always the same thread: a place lost between two is not worth an operation that waits.
        detail::Room& r = detail::TheRoom();
        const uint32_t next = r.lastAt.load(std::memory_order_relaxed);
        r.last[next % kRemembered].store(rva, std::memory_order_relaxed);
        r.lastAt.store(next + 1, std::memory_order_relaxed);
    }
    uint32_t code = 0;
    uintptr_t at = 0;
    const int32_t registry = detail::InOrder(rva);
    const uint64_t from = __rdtsc();
    __try {
        fn(ctx);
    } __except (detail::Filter(GetExceptionInformation(), &code, &at)) {
        if (registry >= 0) detail::GiveBackOf(detail::TheRoom().registry.load(), registry);
        detail::Failed(now, code, at, order);
        now = before;
        return false;
    }
    const uint64_t spent = __rdtsc() - from;
    if (registry >= 0) detail::OutOfOrder();
    if (spent > detail::TheRoom().slowTicks.load(std::memory_order_relaxed)) detail::Slow(rva, spent);
    now = before;
    return true;
}

inline std::vector<Fault> TakeFaults() {
    detail::Room& r = detail::TheRoom();
    if (r.faults.load(std::memory_order_relaxed) == 0) return {};
    std::lock_guard<std::mutex> lock(r.mu);
    return std::exchange(r.untold, {});
}
/// The last ones first, and zeros if there were fewer.
inline void Last(uintptr_t (&out)[kRemembered]) noexcept {
    detail::Room& r = detail::TheRoom();
    const uint32_t next = r.lastAt.load(std::memory_order_relaxed);
    for (uint32_t i = 0; i < kRemembered; ++i) out[i] = r.last[(next - 1 - i) % kRemembered].load(std::memory_order_relaxed);
}
inline uint32_t FaultCount() { return detail::TheRoom().faults.load(std::memory_order_relaxed); }

struct SlowCall { uintptr_t rva = 0; double ms = 0; };
/// The slowest since the last time that it was asked, if any took long. Once per frame.
inline SlowCall TakeSlowest() {
    static const uint64_t ticks0 = __rdtsc();
    static const int64_t time0 = [] { LARGE_INTEGER t; QueryPerformanceCounter(&t); return t.QuadPart; }();
    detail::Room& r = detail::TheRoom();
    LARGE_INTEGER t, perSecond;
    QueryPerformanceCounter(&t);
    QueryPerformanceFrequency(&perSecond);
    const double ms = static_cast<double>(t.QuadPart - time0) * 1000.0 / static_cast<double>(perSecond.QuadPart);
    if (ms < 50) return {};
    const double perMs = static_cast<double>(__rdtsc() - ticks0) / ms;
    r.slowTicks.store(static_cast<uint64_t>(perMs * kSlowMs), std::memory_order_relaxed);
    const uint64_t most = r.slowestTicks.exchange(0);
    const uintptr_t rva = r.slowest.exchange(0);
    return most == 0 ? SlowCall{} : SlowCall{rva, static_cast<double>(most) / perMs};
}

/// The longest that a task waited for its turn. Zero until the speed of the clock is known.
inline double LongestWaitMs() {
    const detail::Room& r = detail::TheRoom();
    return static_cast<double>(r.longestWait.load(std::memory_order_relaxed)) * kSlowMs / static_cast<double>(r.slowTicks.load(std::memory_order_relaxed));
}

/// @param name what the function is called, or empty.
inline std::string Told(const Fault& f, const std::string& name) {
    char t[420];
    std::snprintf(t, sizeof(t), "[fault] %s%s0x%08llX failed inside the game: 0x%08X at 0x%llX, with 0x%llX 0x%llX 0x%llX of %d; %s%s",
        name.c_str(), name.empty() ? "" : " ", static_cast<unsigned long long>(f.call.rva), f.code, static_cast<unsigned long long>(f.at),
        static_cast<unsigned long long>(f.call.args[0]), static_cast<unsigned long long>(f.call.args[1]), static_cast<unsigned long long>(f.call.args[2]), f.call.count,
        f.given < 0 ? "the lock of the game is not known" : f.given == 0 ? "it did not have the lock of the game" : "the lock of the game was given back",
        f.blocked ? ", and it is not called again" : "");
    return t;
}

}  // namespace scarlett::calls
