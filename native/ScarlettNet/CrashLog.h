// SPDX-License-Identifier: Apache-2.0
// Where the game fell, for whoever has to mend it. It goes to mods\ScarlettNet_crashes.log, with what the log of the runner cannot
// know: the last functions of the game that this plugin called, how far the game had got and how full the world was.
//
// Whoever is falling may hold any lock of the process. So nothing here asks for memory nor uses the C library: the file is already
// open, the names of the modules are already known, and the text goes into a fixed place. Whoever was before is always called after.
// It is off while the file scarlett_crashlog_off.txt exists, or with /crashlog off in the chat.
#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <psapi.h>

#include <atomic>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "CallGuard.h"

#pragma comment(lib, "psapi.lib")

namespace scarlett::crash {

enum class Phase : int { Title, Loading, Playing };
inline const char* PhaseName(int p) { return p == 2 ? "playing" : p == 1 ? "loading" : "title"; }

/// The title closes itself with this one, also when its main loop has not moved for thirty seconds.
inline constexpr DWORD kBreak = 0x80000003;
inline constexpr DWORD kHeap = 0xC0000374, kStack = 0xC00000FD;
/// The title closes itself after 30 s. While it loads it may stop for long and go on.
inline constexpr uint64_t kStoppedMs = 20000, kStoppedLoadingMs = 27000;
inline constexpr int kFrames = 24, kMostWritten = 8;
inline constexpr DWORD kFileBytes = 256 * 1024;

/// What is going on, told while everything is well.
struct State {
    std::atomic<int> phase{0}, players{0}, cars{-1}, people{-1}, carCopies{0}, peopleCopies{0};
    std::atomic<uint64_t> frameMs{0}, sinceMs{0};
    std::atomic<uint64_t> room[8]{};  // places taken and, above, places that there are, in the order of GameRoom.h
    std::atomic<uint32_t> gameThread{0};
};

namespace detail {

struct Module { uintptr_t from = 0, to = 0; char name[40]{}; };
struct Modules { Module all[400]; int count = 0; };

/// Text in a fixed place. What does not fit is left out.
struct Text {
    static constexpr int kRoom = 12000;
    char at[kRoom];
    int size = 0;

    void Clear() { size = 0; }
    Text& S(const char* s) { while (s != nullptr && *s != 0 && size < kRoom) at[size++] = *s++; return *this; }
    Text& U(uint64_t v) {
        char d[20];
        int n = 0;
        do { d[n++] = static_cast<char>('0' + v % 10); v /= 10; } while (v != 0);
        while (n > 0 && size < kRoom) at[size++] = d[--n];
        return *this;
    }
    Text& I(int64_t v) { if (v < 0) { S("-"); return U(static_cast<uint64_t>(-v)); } return U(static_cast<uint64_t>(v)); }
    Text& X(uint64_t v, int least = 1) {
        char d[16];
        int n = 0;
        do { d[n++] = "0123456789ABCDEF"[v & 15]; v >>= 4; } while (v != 0 || n < least);
        S("0x");
        while (n > 0 && size < kRoom) at[size++] = d[--n];
        return *this;
    }
    Text& Two(uint64_t v) { if (v < 10) S("0"); return U(v); }
};

struct Room {
    HANDLE file = INVALID_HANDLE_VALUE;
    char version[24]{};
    std::atomic<Modules*> modules{nullptr};
    std::atomic<const char* (*)(uintptr_t)> name{nullptr};
    std::atomic<LPTOP_LEVEL_EXCEPTION_FILTER> before{nullptr};
    std::atomic<void*> first{nullptr};
    std::atomic<bool> on{false};
    std::atomic<DWORD> busy{0};
    std::atomic<int> written{0};
    Text text;
    CONTEXT walk{};
};
inline Room& TheRoom() { static Room r; return r; }

inline void Place(Text& t, uint64_t at) {
    const Modules* all = TheRoom().modules.load(std::memory_order_acquire);
    for (int i = 0; all != nullptr && i < all->count; ++i) {
        const Module& m = all->all[i];
        if (at >= m.from && at < m.to) { t.S(m.name).S("+").X(at - m.from); return; }
    }
    t.S(at < 0x10000 ? "null+" : "nowhere+").X(at);
}

inline void Flush(Text& t) {
    DWORD done = 0;
    if (TheRoom().file != INVALID_HANDLE_VALUE && t.size > 0) WriteFile(TheRoom().file, t.at, static_cast<DWORD>(t.size), &done, nullptr);
    t.Clear();
}

/// One step up the stack. The memory of a stack that is broken may not be there.
inline bool Up(CONTEXT& c) noexcept {
    __try {
        ULONG64 base = 0;
        const PRUNTIME_FUNCTION f = RtlLookupFunctionEntry(c.Rip, &base, nullptr);
        if (f == nullptr) {  // it calls nobody, or there is no code there: who called it is the first thing of the stack
            c.Rip = *reinterpret_cast<const DWORD64*>(c.Rsp);
            c.Rsp += 8;
        } else {
            void* data = nullptr;
            ULONG64 frame = 0;
            RtlVirtualUnwind(UNW_FLAG_NHANDLER, base, c.Rip, f, &c, &data, &frame, nullptr);
        }
        return c.Rip != 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

/// A cell of a lock of the game: the thread that has it above, and how many wait below. Nobody has it when all of the upper ones are set.
inline uint32_t OwnerOf(const void* gate) noexcept {
    if (gate == nullptr) return 0;
    __try { return static_cast<uint32_t>(*static_cast<const volatile uint64_t*>(gate) >> 32); } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}

inline void Head(Text& t, const char* kind, DWORD thread) {
    Room& r = TheRoom();
    SYSTEMTIME at{};
    GetSystemTime(&at);
    t.S("[crash] ").U(at.wYear).S("-").Two(at.wMonth).S("-").Two(at.wDay).S("T").Two(at.wHour).S(":").Two(at.wMinute).S(":").Two(at.wSecond).S("Z v=").S(r.version)
        .S(" kind=").S(kind).S(" pid=").U(GetCurrentProcessId()).S(" thread=").U(thread);
}

inline void Stack(Text& t, CONTEXT& c) {
    for (int i = 0; i < kFrames; ++i) {
        t.S("[crash] #").I(i).S(" ");
        Place(t, c.Rip);
        t.S("\r\n");
        if (!Up(c)) break;
    }
}

}  // namespace detail

inline State& Now() { static State s; return s; }

namespace detail {

inline void Calls(Text& t, bool running) {
    Room& r = TheRoom();
    const auto name = r.name.load(std::memory_order_acquire);
    const auto one = [&](uintptr_t rva) {
        t.X(rva, 8);
        if (const char* n = name != nullptr ? name(rva) : nullptr) t.S(":").S(n);
    };
    if (running) {
        const calls::Call c = calls::Running();
        if (c.rva != 0) { t.S("[crash] inside="); one(c.rva); t.S(" args="); for (int i = 0; i < 3 && i < c.count; ++i) t.S(i == 0 ? "" : ",").X(c.args[i]); t.S("\r\n"); }
    }
    uintptr_t last[calls::kRemembered]{};
    calls::Last(last);
    t.S("[crash] calls=");
    for (int i = 0; i < calls::kRemembered; ++i) if (last[i] != 0) { t.S(i == 0 ? "" : ","); one(last[i]); }
    t.S("\r\n");
}

/// Another thread and where it is.
struct Where { DWORD thread = 0; CONTEXT at{}; };

/// @param kind "fault", "hang" or "stopped". The last one is not a fall: the game does not move, and may still go on.
/// @param holds who has the lock that the game waits for, or null
inline void Write(const char* kind, const EXCEPTION_RECORD* x, const CONTEXT* c, DWORD thread, Where* holds = nullptr) {
    Room& r = TheRoom();
    State& s = Now();
    Text& t = r.text;
    t.Clear();
    Head(t, kind, thread);
    if (thread != 0 && thread == s.gameThread.load(std::memory_order_relaxed)) t.S(" of=game");
    if (x != nullptr) {
        t.S(" code=").X(x->ExceptionCode, 8).S(" at=");
        Place(t, reinterpret_cast<uint64_t>(x->ExceptionAddress));
        if ((x->ExceptionCode == EXCEPTION_ACCESS_VIOLATION || x->ExceptionCode == EXCEPTION_IN_PAGE_ERROR) && x->NumberParameters >= 2)
            t.S(x->ExceptionInformation[0] == 0 ? " read=" : x->ExceptionInformation[0] == 1 ? " write=" : " run=").X(x->ExceptionInformation[1]);
    }
    const uint64_t now = GetTickCount64(), frame = s.frameMs.load(std::memory_order_relaxed), since = s.sinceMs.load(std::memory_order_relaxed);
    t.S(" phase=").S(PhaseName(s.phase.load(std::memory_order_relaxed))).S(" up=").U(since == 0 ? 0 : (now - since) / 1000);
    if (frame != 0) t.S(" frame=").U(now > frame ? now - frame : 0);
    t.S(" players=").I(s.players.load()).S(" cars=").I(s.cars.load()).S(" people=").I(s.people.load()).S(" copies=").I(s.carCopies.load()).S("/").I(s.peopleCopies.load()).S("\r\n");
    t.S("[crash] room=");
    for (const auto& r6 : s.room) { const uint64_t v = r6.load(); t.S(&r6 == s.room ? "" : ",").U(v & 0xFFFFFFFF).S("/").U(v >> 32); }
    t.S("\r\n");
    Calls(t, x != nullptr);
    if (const uint32_t owner = OwnerOf(calls::detail::TheRoom().gate.load()); owner != 0 && owner != 0xFFFFFFFF) t.S("[crash] gate=").U(owner).S("\r\n");
    Flush(t);  // the rest may not get anywhere
    if (c != nullptr) {
        const struct { const char* name; DWORD64 v; } all[] = {{"rax", c->Rax}, {"rbx", c->Rbx}, {"rcx", c->Rcx}, {"rdx", c->Rdx}, {"rsi", c->Rsi}, {"rdi", c->Rdi}, {"rbp", c->Rbp}, {"rsp", c->Rsp},
            {"r8", c->R8}, {"r9", c->R9}, {"r10", c->R10}, {"r11", c->R11}, {"r12", c->R12}, {"r13", c->R13}, {"r14", c->R14}, {"r15", c->R15}};
        t.S("[crash] registers");
        for (const auto& v : all) t.S(" ").S(v.name).S("=").X(v.v);
        t.S("\r\n");
        r.walk = *c;
        Stack(t, r.walk);
    }
    if (holds != nullptr) {
        t.S("[crash] thread=").U(holds->thread).S(" has the lock\r\n");
        Stack(t, holds->at);
    }
    t.S("[crash] end\r\n");
    Flush(t);
}

/// Only one at a time, and nobody waits: the second one that falls goes to whoever was before.
inline bool Enter() {
    Room& r = TheRoom();
    DWORD nobody = 0;
    if (!r.on.load(std::memory_order_acquire) || !r.busy.compare_exchange_strong(nobody, GetCurrentThreadId())) return false;
    if (r.written.fetch_add(1) < kMostWritten) return true;
    r.busy.store(0);
    return false;
}
inline void Leave() { TheRoom().busy.store(0); }

inline std::atomic<uint64_t>& Seen() { static std::atomic<uint64_t> s{0}; return s; }  // the one that First wrote
inline uint64_t KeyOf(const EXCEPTION_RECORD* x) { return reinterpret_cast<uint64_t>(x->ExceptionAddress) ^ static_cast<uint64_t>(x->ExceptionCode) << 32 ^ static_cast<uint64_t>(GetCurrentThreadId()) << 8; }

inline LONG WINAPI Last(EXCEPTION_POINTERS* e) {
    Room& r = TheRoom();
    // Somebody put theirs after ours, and ours is in front again: theirs calls ours.
    if (r.busy.load() == GetCurrentThreadId()) return EXCEPTION_CONTINUE_SEARCH;
    const EXCEPTION_RECORD* x = e != nullptr ? e->ExceptionRecord : nullptr;
    const bool mine = x != nullptr && KeyOf(x) != Seen().load() && Enter();
    if (mine) {
        const uint64_t frame = Now().frameMs.load(), now = GetTickCount64();
        const bool still = frame != 0 && now > frame + kStoppedMs && (x->ExceptionCode == kBreak || GetCurrentThreadId() != Now().gameThread.load());
        Write(still ? "hang" : "fault", x, e->ContextRecord, GetCurrentThreadId());
    }
    const LPTOP_LEVEL_EXCEPTION_FILTER before = r.before.load();
    const LONG said = before != nullptr && before != &Last ? before(e) : EXCEPTION_CONTINUE_SEARCH;
    if (mine) {
        if (said == EXCEPTION_CONTINUE_EXECUTION) Flush(r.text.S("[crash] went on\r\n"));
        Leave();
    }
    return said;
}

/// Before anybody: only for what closes the process without asking the one above.
inline LONG WINAPI First(EXCEPTION_POINTERS* e) {
    const EXCEPTION_RECORD* x = e != nullptr ? e->ExceptionRecord : nullptr;
    if (x == nullptr || (x->ExceptionCode != kHeap && x->ExceptionCode != kStack) || !Enter()) return EXCEPTION_CONTINUE_SEARCH;
    Write("fault", x, e->ContextRecord, GetCurrentThreadId());
    Seen().store(KeyOf(x));
    Leave();
    return EXCEPTION_CONTINUE_SEARCH;
}

}  // namespace detail

namespace detail {
inline uint32_t ImageBytes(uintptr_t at) noexcept {
    __try { return *reinterpret_cast<const uint32_t*>(at + *reinterpret_cast<const uint32_t*>(at + 0x3C) + 0x50); } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
}  // namespace detail

/// Which modules there are. Asking for it while falling may wait for a lock for ever.
/// @param game where the game is, if it is known: it is not always loaded with the same name
inline void KnowModules(uintptr_t game) {
    HMODULE all[400]{};
    DWORD bytes = 0;
    if (!EnumProcessModules(GetCurrentProcess(), all, sizeof(all), &bytes)) return;
    auto* m = new detail::Modules;  // the one before is left there: somebody may be reading it
    if (game != 0) {
        detail::Module& g = m->all[m->count++];
        g.from = game;
        g.to = game + detail::ImageBytes(game);
        strcpy_s(g.name, "game");
    }
    const int n = static_cast<int>((std::min<size_t>)(bytes / sizeof(HMODULE), 400));
    for (int i = 0; i < n && m->count < 400; ++i) {
        MODULEINFO info{};
        detail::Module& to = m->all[m->count];
        if (reinterpret_cast<uintptr_t>(all[i]) == game || !GetModuleInformation(GetCurrentProcess(), all[i], &info, sizeof(info))) continue;
        to.from = reinterpret_cast<uintptr_t>(info.lpBaseOfDll);
        to.to = to.from + info.SizeOfImage;
        if (GetModuleBaseNameA(GetCurrentProcess(), all[i], to.name, sizeof(to.name) - 1) == 0) strcpy_s(to.name, "other");
        for (char* c = to.name; *c != 0; ++c) if (static_cast<unsigned char>(*c) <= ' ' || static_cast<unsigned char>(*c) > '~') *c = '_';
        ++m->count;
    }
    const detail::Modules* now = detail::TheRoom().modules.load();
    if (now != nullptr && now->count == m->count && std::memcmp(now->all, m->all, sizeof(detail::Module) * static_cast<size_t>(m->count)) == 0) { delete m; return; }
    detail::TheRoom().modules.store(m, std::memory_order_release);
}

inline bool On() { return detail::TheRoom().on.load(); }

/// Goes in front of whoever is there. The title puts its own when it starts, so this has to be asked again every now and then.
inline void Keep() {
    detail::Room& r = detail::TheRoom();
    if (!r.on.load()) return;
    const LPTOP_LEVEL_EXCEPTION_FILTER was = SetUnhandledExceptionFilter(&detail::Last);
    if (was != &detail::Last) r.before.store(was);
    if (r.first.load() == nullptr) r.first.store(AddVectoredExceptionHandler(0, &detail::First));
}

/// This thread is the one of the game. What it has left when its stack runs out is 12 KB for everybody, and to write takes 5: with these it is always written.
inline void ThisIsTheGame() {
    const DWORD me = GetCurrentThreadId();
    if (Now().gameThread.exchange(me, std::memory_order_relaxed) == me) return;
    ULONG room = 64 * 1024;
    SetThreadStackGuarantee(&room);
}

inline std::wstring FileIn(const std::wstring& dir) { return dir + L"\\ScarlettNet_crashes.log"; }

/// @param name what a function of the game is called, or null. It may not ask for memory.
inline void Open(const std::wstring& dir, const char* version, const char* (*name)(uintptr_t)) {
    detail::Room& r = detail::TheRoom();
    strncpy_s(r.version, version, _TRUNCATE);
    r.name.store(name);
    if (r.file == INVALID_HANDLE_VALUE) {
        const std::wstring path = FileIn(dir);
        WIN32_FILE_ATTRIBUTE_DATA info{};
        if (GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &info) && info.nFileSizeLow > kFileBytes) MoveFileExW(path.c_str(), (path + L".old").c_str(), MOVEFILE_REPLACE_EXISTING);
        r.file = CreateFileW(path.c_str(), FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    }
    if (Now().sinceMs.load() == 0) Now().sinceMs.store(GetTickCount64());
    KnowModules(0);
    r.on.store(true);
    Keep();
}

/// Puts back whoever was before, unless somebody else has come since.
inline void Close() {
    detail::Room& r = detail::TheRoom();
    if (!r.on.exchange(false)) return;
    if (void* first = r.first.exchange(nullptr)) RemoveVectoredExceptionHandler(first);
    const LPTOP_LEVEL_EXCEPTION_FILTER now = SetUnhandledExceptionFilter(r.before.load());
    if (now != &detail::Last) SetUnhandledExceptionFilter(now);
}

/// The title closes itself when its main loop says nothing for thirty seconds. This is where its watchdog keeps the last time that
/// it did, also while it loads or is paused; the scripts stop then, so they are of no use for this.
inline constexpr uintptr_t kRvaBeat = 0x071B6338, kRvaBeatKept = 0x02215CE6;
inline constexpr uint8_t kBeatKept[] = {0x48, 0x89, 0x05, 0x4B, 0x06, 0xFA, 0x04};  // mov [beat], rax

/// Null if this is another build.
inline const volatile uint64_t* BeatOf(uintptr_t base) noexcept {
    __try {
        if (base == 0 || std::memcmp(reinterpret_cast<const void*>(base + kRvaBeatKept), kBeatKept, sizeof(kBeatKept)) != 0) return nullptr;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return nullptr; }
    return reinterpret_cast<const volatile uint64_t*>(base + kRvaBeat);
}

/// From a thread that goes on when the game does not. When the game stops for long, it writes where it is; the title is about to
/// close itself, and by then only its watchdog says something.
class Watch {
public:
    void Use(const volatile uint64_t* beat) { beat_ = beat; }
    bool Sees() const { return beat_ != nullptr; }

    /// @return a line for the log, or empty
    std::string Step(uint64_t now) {
        State& s = Now();
        if (beat_ != nullptr && *beat_ != seen_) { seen_ = *beat_; s.frameMs.store(now); }
        const uint64_t frame = s.frameMs.load();
        const DWORD thread = s.gameThread.load();
        if (!On() || frame == 0 || thread == 0) return {};
        if (told_ != 0 && frame != told_) {
            const uint64_t ms = frame - told_;
            told_ = 0;
            if (detail::Enter()) { detail::Flush(detail::TheRoom().text.S("[crash] went on\r\n")); detail::Leave(); }
            return "[crash] the game went on after " + std::to_string(ms / 1000) + " s";
        }
        if (told_ != 0 || now < frame + (s.phase.load() == static_cast<int>(Phase::Playing) ? kStoppedMs : kStoppedLoadingMs)) return {};
        told_ = frame;
        static detail::Where game, holds;
        game.thread = thread;
        holds.thread = detail::OwnerOf(calls::detail::TheRoom().gate.load());
        // With that one in its own hand, it may be waiting for the one of the tasks.
        if (holds.thread == 0 || holds.thread == 0xFFFFFFFF || holds.thread == thread) holds.thread = detail::OwnerOf(calls::detail::TheRoom().registry.load());
        const bool another = holds.thread != 0 && holds.thread != 0xFFFFFFFF && holds.thread != thread && holds.thread != GetCurrentThreadId() && Look(holds);
        if (!Look(game) || !detail::Enter()) return {};
        detail::Write("stopped", nullptr, &game.at, thread, another ? &holds : nullptr);
        detail::Leave();
        return "[crash] the game has not moved for " + std::to_string((now - frame) / 1000) + " s: where it is went to ScarlettNet_crashes.log";
    }

private:
    /// It only stays still for as long as it takes to read its registers: it may have a lock that this thread needs.
    static bool Look(detail::Where& w) {
        const HANDLE h = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_LIMITED_INFORMATION, FALSE, w.thread);
        if (h == nullptr) return false;
        w.at = CONTEXT{};
        w.at.ContextFlags = CONTEXT_CONTROL | CONTEXT_INTEGER;
        bool ok = false;
        if (GetProcessIdOfThread(h) == GetCurrentProcessId() && SuspendThread(h) != static_cast<DWORD>(-1)) { ok = GetThreadContext(h, &w.at) != 0; ResumeThread(h); }
        CloseHandle(h);
        return ok;
    }

    uint64_t told_ = 0, seen_ = 0;
    const volatile uint64_t* beat_ = nullptr;
};

/// The last fall that nobody has been told about: a line with what matters and another with who called whom. Each fits in a message.
struct Fell { std::string what, stack; bool Any() const { return !what.empty(); } };

namespace detail {
inline std::string Word(const std::string& line, const char* name) {
    const size_t at = line.find(name);
    return at == std::string::npos ? std::string() : line.substr(at + std::strlen(name), line.find(' ', at + std::strlen(name)) - at - std::strlen(name));
}

/// @param at where its first line begins
inline Fell Parse(const std::string& log, size_t at) {
    Fell f;
    std::string inside, calls;
    while (at < log.size()) {
        const size_t end = (std::min)(log.find_first_of("\r\n", at), log.size());
        const std::string line = log.substr(at, end - at);
        at = log.find_first_not_of("\r\n", end);
        if (line.size() < 9 || line.rfind("[crash] ", 0) != 0) break;
        const std::string said = line.substr(8);
        if (f.what.empty()) f.what = said;
        else if (said.rfind("inside=", 0) == 0) inside = said.substr(0, said.find(" args="));
        else if (said.rfind("calls=", 0) == 0) calls = said;
        else if (said[0] == '#') f.stack += (f.stack.empty() ? "" : " < ") + said.substr(said.find(' ') + 1);
        else if (said == "end" || said.rfind("thread=", 0) == 0 || said.find(" kind=") != std::string::npos) break;
    }
    if (!inside.empty()) f.what += " " + inside;
    if (f.what.size() + calls.size() < 230) f.what += " " + calls;
    f.what.resize((std::min<size_t>)(f.what.size(), 240));
    f.stack.resize((std::min<size_t>)(f.stack.size(), 240));
    return f;
}
}  // namespace detail

inline Fell LastFall(const std::string& log) {
    const size_t told = log.rfind("[crash] told"), from = told == std::string::npos ? 0 : told;
    const size_t k = log.rfind(" kind=");
    if (k == std::string::npos || k < from) return {};
    const size_t at = log.rfind("[crash] ", k), on = log.find("[crash] went on", k);
    if (at == std::string::npos || on != std::string::npos) return {};
    Fell f = detail::Parse(log, at);
    if (detail::Word(f.what, " kind=") != "hang") return f;
    // Its watchdog fell, which says nothing. Where the game had stopped was written some seconds before.
    const size_t before = at < 2 ? std::string::npos : log.rfind(" kind=stopped pid=" + detail::Word(f.what, " pid=") + " ", at);
    if (before != std::string::npos && before > from) {
        const Fell stopped = detail::Parse(log, log.rfind("[crash] ", before));
        f.what = "hang: " + stopped.what.substr(0, 234);
        f.stack = stopped.stack;
    }
    return f;
}

inline Fell LastFallIn(const std::wstring& dir) {
    const HANDLE h = CreateFileW(FileIn(dir).c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return {};
    std::string log(64 * 1024, '\0');
    LARGE_INTEGER size{}, from{};
    GetFileSizeEx(h, &size);
    from.QuadPart = (std::max<LONGLONG>)(0, size.QuadPart - static_cast<LONGLONG>(log.size()));
    SetFilePointerEx(h, from, nullptr, FILE_BEGIN);
    DWORD n = 0;
    ReadFile(h, log.data(), static_cast<DWORD>(log.size()), &n, nullptr);
    CloseHandle(h);
    log.resize(n);
    return LastFall(log);
}

/// The server has it: not again.
inline void Told() {
    DWORD done = 0;
    static constexpr char kLine[] = "[crash] told\r\n";
    if (detail::TheRoom().file != INVALID_HANDLE_VALUE) WriteFile(detail::TheRoom().file, kLine, sizeof(kLine) - 1, &done, nullptr);
}

}  // namespace scarlett::crash
