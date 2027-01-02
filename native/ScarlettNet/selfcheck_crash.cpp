// SPDX-License-Identifier: Apache-2.0
// Development tool: processes that fall in several ways, and what CrashLog.h wrote about each. Build and run: selfcheck.ps1.
// It never becomes part of the plugin.
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include "BugReport.h"
#include "CrashLog.h"

#include <cstdio>
#include <cstdlib>
#include <thread>

using namespace scarlett;

static int g_failed = 0;
static void Check(bool ok, const std::string& what) { std::printf("%s %s\n", ok ? "OK  " : "FAIL", what.c_str()); if (!ok) ++g_failed; }

static std::wstring g_dir;
static const char* Name(uintptr_t rva) { return rva == 0x1234 ? "SetSomething" : nullptr; }

static std::string Read(const std::wstring& path) {
    FILE* f = nullptr;
    std::string s;
    if (_wfopen_s(&f, path.c_str(), L"rb") != 0 || f == nullptr) return s;
    char b[4096];
    for (size_t n; (n = std::fread(b, 1, sizeof(b), f)) > 0;) s.append(b, n);
    std::fclose(f);
    return s;
}
static bool Has(const std::string& s, const char* what) { return s.find(what) != std::string::npos; }

// ---------------------------------------------------------------- those that fall

__declspec(noinline) static int Deep(int n) { volatile char room[64]{}; if (n == 0) return *reinterpret_cast<volatile int*>(uintptr_t(0x8)); const int r = Deep(n - 1); return r + room[n % 64]; }
#pragma warning(push)
#pragma warning(disable : 4717)
__declspec(noinline) static int Endless(volatile int* p) { volatile char room[2000]{}; room[0] = static_cast<char>(*p); return Endless(p) + room[0]; }
#pragma warning(pop)
/// Another processor, or somebody who looks first, needs more of the little stack that is left: eight KB were enough for nothing to be written.
__declspec(noinline) static LONG Spend(EXCEPTION_POINTERS* e) { volatile char room[20000]; for (int i = 0; i < 20000; i += 500) room[i] = 1; const LONG r = crash::detail::First(e); return r + (room[500] - 1); }
static LONG WINAPI Spends(EXCEPTION_POINTERS* e) { return e->ExceptionRecord->ExceptionCode == crash::kStack ? Spend(e) : EXCEPTION_CONTINUE_SEARCH; }
static void __fastcall Harmless(void*) {}
static void __fastcall Falls(void*) { __try { Deep(3); } __finally { Harmless(nullptr); } }

static LONG WINAPI Before(EXCEPTION_POINTERS* e) {
    const HANDLE h = CreateFileW((g_dir + L"\\before.txt").c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    DWORD n = 0;
    WriteFile(h, "asked", 5, &n, nullptr);
    CloseHandle(h);
    TerminateProcess(GetCurrentProcess(), e->ExceptionRecord->ExceptionCode);
    return EXCEPTION_CONTINUE_SEARCH;
}
static LPTOP_LEVEL_EXCEPTION_FILTER g_ours = nullptr;
static LONG WINAPI Later(EXCEPTION_POINTERS* e) { return g_ours != nullptr ? g_ours(e) : EXCEPTION_CONTINUE_SEARCH; }

static int Child(const std::string& how) {
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    SetUnhandledExceptionFilter(&Before);
    crash::Open(g_dir, "v9.9.9", &Name);
    crash::State& s = crash::Now();
    s.phase = static_cast<int>(crash::Phase::Playing);
    s.cars = 12; s.people = 34; s.carCopies = 5; s.peopleCopies = 6;
    s.room[1] = uint64_t(150) << 32 | 140;
    crash::ThisIsTheGame();
    s.frameMs = GetTickCount64();
    const uint64_t args[2] = {0xAB, 0xCD};
    calls::Run(0x1234, &Harmless, nullptr, args, 2, true);
    if (how == "fault") Deep(3);
    if (how == "inside") {
        for (uint32_t i = 0; i < calls::kMostFaults; ++i) calls::detail::TheRoom().faults.fetch_add(1);  // the one after too many is let through
        calls::Run(0x1234, &Falls, nullptr, args, 2, true);
    }
    if (how == "later") { g_ours = SetUnhandledExceptionFilter(&Later); crash::Keep(); Deep(3); }
    if (how == "heap") RaiseException(crash::kHeap, EXCEPTION_NONCONTINUABLE, 0, nullptr);
    if (how == "narrow") { RemoveVectoredExceptionHandler(crash::detail::TheRoom().first.load()); AddVectoredExceptionHandler(1, &Spends); }
    if (how == "stack" || how == "narrow") { volatile int v = 0; Endless(&v); }
    if (how == "hang") { s.frameMs = GetTickCount64() - 31000; std::thread([] { DebugBreak(); }).join(); }
    if (how == "off") { crash::Close(); Deep(3); }
    if (how == "stopped") {
        // As the lock of the game: who has it goes in the upper half. Here it is a third thread, which does not move either.
        static uint64_t gate[4]{};
        static uint64_t beat = 1;
        std::thread has([] { gate[0] = uint64_t(GetCurrentThreadId()) << 32 | 1; Sleep(20000); });
        static uint64_t mine[4]{uint64_t(GetCurrentThreadId()) << 32 | 1};
        calls::UseLock(0, nullptr, nullptr, mine);  // the one of the functions is in its own hand, and it waits for the one of the tasks
        calls::UseTaskOrder(gate, nullptr, 0);
        std::thread other([&] {
            crash::Watch w;
            w.Use(&beat);
            Sleep(100);  // so that the other two already sleep
            const uint64_t t = GetTickCount64();
            const std::string begin = w.Step(t), first = w.Step(t + 5000), now = w.Step(t + 21000), again = w.Step(t + 22000);
            ++beat;
            const std::string after = w.Step(t + 23000);
            ExitProcess(begin.empty() && first.empty() && !now.empty() && again.empty() && Has(after, "went on after 2") ? 7 : 8);
        });
        Sleep(20000);
        other.join();
        has.join();
    }
    return 0;
}

struct End { DWORD code = 0; std::string log; bool asked = false; };
static End Run(const wchar_t* how) {
    DeleteFileW(crash::FileIn(g_dir).c_str());
    DeleteFileW((g_dir + L"\\before.txt").c_str());
    wchar_t self[MAX_PATH]{};
    GetModuleFileNameW(nullptr, self, MAX_PATH);
    std::wstring line = L"\"" + std::wstring(self) + L"\" child " + how + L" \"" + g_dir + L"\"";
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    End e;
    if (!CreateProcessW(self, line.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) return e;
    if (WaitForSingleObject(pi.hProcess, 30000) != WAIT_OBJECT_0) TerminateProcess(pi.hProcess, 99);
    GetExitCodeProcess(pi.hProcess, &e.code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    e.log = Read(crash::FileIn(g_dir));
    e.asked = Read(g_dir + L"\\before.txt") == "asked";
    return e;
}
static int Times(const std::string& s, const char* what) { int n = 0; for (size_t i = s.find(what); i != std::string::npos; i = s.find(what, i + 1)) ++n; return n; }

int main(int argc, char** argv) {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    if (argc > 3 && std::string(argv[1]) == "child") { g_dir = std::wstring(argv[3], argv[3] + std::strlen(argv[3])); return Child(argv[2]); }
    wchar_t temp[MAX_PATH]{};
    GetTempPathW(MAX_PATH, temp);
    g_dir = std::wstring(temp) + L"scarlett_crash_" + std::to_wstring(GetCurrentProcessId());
    CreateDirectoryW(g_dir.c_str(), nullptr);

    End e = Run(L"fault");
    std::printf("%s", e.log.c_str());
    Check(e.code == 0xC0000005 && e.asked, "a fall: whoever was before is still asked, and decides");
    Check(Has(e.log, "kind=fault") && Has(e.log, "code=0xC0000005 at=selfcheck_crash.exe+0x") && Has(e.log, "read=0x8 phase=playing") && Has(e.log, "of=game") && Has(e.log, "cars=12 people=34 copies=5/6") && Has(e.log, "room=0/0,140/150,"), "a fall: what, where and what was going on");
    Check(Has(e.log, "calls=0x00001234:SetSomething") && !Has(e.log, "inside="), "a fall: the last function of the game that was called");
    Check(Times(e.log, "[crash] #") >= 6 && Has(e.log, "#1 selfcheck_crash.exe+0x") && Has(e.log, "KERNEL32.DLL+0x") && Has(e.log, "[crash] end"), "a fall: who called whom, to the beginning");
    Check(Has(e.log, "registers rax=0x") && Has(e.log, " r15=0x"), "a fall: the registers");
    const crash::Fell f = crash::LastFallIn(g_dir);
    std::printf("     %s\n     %s\n", f.what.c_str(), f.stack.c_str());
    Check(f.Any() && Has(f.what, "v=v9.9.9 kind=fault") && Has(f.what, "calls=") && f.what.size() <= 240 && Has(f.stack, " < ") && f.stack.size() <= 240, "a fall: two lines for the server");
    Check(!crash::LastFall(e.log + "[crash] told\r\n").Any() && crash::LastFall(e.log + "[crash] told\r\n" + e.log).Any(), "a fall: told once");

    e = Run(L"inside");
    Check(e.code == 0xC0000005 && Has(e.log, "inside=0x00001234:SetSomething args=0xAB,0xCD"), "inside of a function of the game: which one, and with what");
    e = Run(L"later");
    Check(e.code == 0xC0000005 && e.asked == false && Times(e.log, "kind=") == 1, "somebody who came later and calls ours: written once, and it ends");
    e = Run(L"heap");
    Check(Times(e.log, "code=0xC0000374") == 1, "a broken heap: written, and once");
    e = Run(L"stack");
    const auto once = [&](const char* name) {
        const bool well = e.code == 0xC00000FD && Times(e.log, "code=0xC00000FD") == 1;
        if (!well) std::printf("     ended with %08lX and wrote: %s\n", e.code, e.log.c_str());
        Check(well, name);
    };
    once("no stack left: written, and once");
    e = Run(L"narrow");
    once("no stack left, and somebody spends what there was for it: written too");
    e = Run(L"hang");
    Check(e.code == crash::kBreak && Has(e.log, "kind=hang") && Has(e.log, "code=0x80000003") && !Has(e.log, "of=game"), "closed by its watchdog: known for what it is");
    e = Run(L"stopped");
    Check(e.code == 7 && Has(e.log, "kind=stopped") && Has(e.log, "of=game") && Times(e.log, "[crash] #") >= 4, "a game that does not move: where it is, before it closes itself");
    Check(Has(e.log, " has the lock") && Has(e.log, "gate=") && Times(e.log, "[crash] #0 ") == 2, "and who has the lock that it waits for, and where that one is");
    Check(Has(e.log, "went on") && !crash::LastFall(e.log).Any(), "and if it goes on, it did not fall");
    {
        const std::string one = "[crash] T v=1 kind=stopped pid=7 thread=3 of=game phase=playing\r\n[crash] calls=0x1\r\n[crash] #0 game+0xA\r\n[crash] #1 game+0xB\r\n[crash] end\r\n";
        const std::string dog = "[crash] T v=1 kind=hang pid=7 thread=9 code=0x80000003 at=game+0xC\r\n[crash] #0 game+0xC\r\n[crash] end\r\n";
        const crash::Fell both = crash::LastFall(one + dog), other = crash::LastFall(dog + one + "[crash] went on\r\n");
        Check(both.stack == "game+0xA < game+0xB" && Has(both.what, "hang: ") && Has(both.what, "of=game") && !other.Any(), "a hang is told with the place where the game had stopped");
    }
    e = Run(L"off");
    Check(e.code == 0xC0000005 && e.asked && !Has(e.log, "kind="), "switched off: nothing is written, and the one before is there");

    DeleteFileW(crash::FileIn(g_dir).c_str());
    DeleteFileW((g_dir + L"\\before.txt").c_str());
    {
        const std::wstring bugs = g_dir + L"\\scarlett_bugs", log = g_dir + L"\\scarlett_net.log";
        bug::Put(log, "[2027-01-01 00:00:00.000Z +1000ms] old\n[2027-01-01 00:03:00.000Z +181000ms] new\n  and more\n");
        CreateDirectoryW(bugs.c_str(), nullptr);
        for (int i = 10; i < 32; ++i) CreateDirectoryW((bugs + L"\\20200101-0000" + std::to_wstring(i)).c_str(), nullptr);
        const std::wstring name = bug::Save(g_dir, "the car does not turn", "at=1,2,3\r\n", 200000);
        const std::string said = Read(bugs + L"\\" + name + L"\\report.txt"), part = Read(bugs + L"\\" + name + L"\\scarlett_net.log");
        Check(said == "the car does not turn\r\n\r\nat=1,2,3\r\n" && !Has(part, "old") && Has(part, "new\n  and more"), "/bug: the words, the facts and the last seconds of the log");
        int left = 0;
        WIN32_FIND_DATAW found{};
        const HANDLE h = FindFirstFileW((bugs + L"\\????????-??????").c_str(), &found);
        std::vector<std::wstring> names;
        if (h != INVALID_HANDLE_VALUE) { do { ++left; names.push_back(found.cFileName); } while (FindNextFileW(h, &found)); FindClose(h); }
        Check(left == 20 && GetFileAttributesW((bugs + L"\\20200101-000010").c_str()) == INVALID_FILE_ATTRIBUTES, "/bug: only the last twenty are kept");
        for (const std::wstring& n : names) {
            for (const wchar_t* file : {L"\\report.txt", L"\\scarlett_net.log", L"\\scarlett_world.jsonl"}) DeleteFileW((bugs + L"\\" + n + file).c_str());
            RemoveDirectoryW((bugs + L"\\" + n).c_str());
        }
        RemoveDirectoryW(bugs.c_str());
        DeleteFileW(log.c_str());
    }
    RemoveDirectoryW(g_dir.c_str());
    std::printf(g_failed == 0 ? "selfcheck_crash: OK\n" : "selfcheck_crash: %d FAILED\n", g_failed);
    return g_failed == 0 ? 0 : 1;
}
