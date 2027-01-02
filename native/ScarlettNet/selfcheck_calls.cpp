// SPDX-License-Identifier: Apache-2.0
// Development tool: the real GameAbi.h over an invented executable, with functions that take the lock of the game and fail half way.
// Build and run: selfcheck.ps1. It never becomes part of the plugin.
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <windows.h>

#include "FrameWatch.h"
#include "GameAbi.h"
#include "GameRoom.h"
#include "ObjectScreen.h"
#include "TaskOrder.h"
#include "VehicleParts.h"

#include <cstdio>
#include <thread>

using namespace scarlett;

static int g_failed = 0;
static void Check(bool ok, const std::string& what) { std::printf("%s %s\n", ok ? "OK  " : "FAIL", what.c_str()); if (!ok) ++g_failed; }

// ---------------------------------------------------------------- the executable

/// Like the one of the game: whoever has it may take it again, and its count is at +0x10.
struct Gate { std::atomic<uint32_t> owner{0}; uint32_t pad[3]{}; int32_t count = 0; };
static_assert(sizeof(std::atomic<uint32_t>) == 4, "the count goes at +0x10");

static uint8_t* g_image = nullptr;
static uintptr_t Base() { return reinterpret_cast<uintptr_t>(g_image); }
static Gate& TheGate() { return *reinterpret_cast<Gate*>(Base() + abi::kRvaScriptEntityMutex); }
static void __fastcall Enter(void* p) {
    Gate& g = *static_cast<Gate*>(p);
    const uint32_t me = GetCurrentThreadId();
    if (g.owner.load() == me) { ++g.count; return; }
    uint32_t nobody = 0;
    while (!g.owner.compare_exchange_weak(nobody, me)) { nobody = 0; SwitchToThread(); }
    g.count = 1;
}
static void __fastcall Leave(void* p) { Gate& g = *static_cast<Gate*>(p); if (--g.count == 0) g.owner.store(0); }

static int g_ran = 0;
static bool g_breaks = false;
static uint64_t g_lost = 0, g_gone = 0, g_pieces = 0;   // doors of the car, those that went away, and those that left a piece

static void Break() { *reinterpret_cast<volatile int*>(uintptr_t(~0ull)) = 1; }
static void __fastcall Order(abi::RageNativeCallCtx*) { Enter(&TheGate()); ++g_ran; if (g_breaks) { Enter(&TheGate()); Break(); } Leave(&TheGate()); }
static void __fastcall Question(abi::RageNativeCallCtx* c) { Enter(&TheGate()); ++g_ran; if (g_breaks) Break(); c->ret[0] = 7; Leave(&TheGate()); }
static void __fastcall Slow(abi::RageNativeCallCtx*) { Sleep(30); }
static void __fastcall Yes(abi::RageNativeCallCtx* c) { c->ret[0] = 1; }
static void __fastcall Broken(abi::RageNativeCallCtx* c) { c->ret[0] = g_lost >> c->args[2] & 1; }
static void __fastcall Lose(abi::RageNativeCallCtx* c) { const uint64_t bit = 1ull << c->args[2]; g_lost |= bit; (c->args[3] ? g_gone : g_pieces) |= bit; }

static uintptr_t __fastcall Car(const abi::NativeHandle*) { static uint8_t car[0x100]{}; return reinterpret_cast<uintptr_t>(car); }
static uintptr_t __fastcall Controls(uint32_t) { return 1; }

static uint8_t* Page(uintptr_t rva) {
    uint8_t* at = g_image + rva;
    VirtualAlloc(reinterpret_cast<void*>(reinterpret_cast<uintptr_t>(at) & ~uintptr_t(0xFFF)), 0x1000 + (rva & 0xFFF ? 0x1000 : 0), MEM_COMMIT, PAGE_EXECUTE_READWRITE);
    return at;
}
template <class F> static void Put(uintptr_t rva, F* fn) {
    uint8_t* at = Page(rva);
    const uint8_t jump[6] = {0xFF, 0x25, 0, 0, 0, 0};
    std::memcpy(at, jump, sizeof(jump));
    std::memcpy(at + 6, &fn, 8);
}

constexpr uintptr_t kOrder = 0x1000100, kQuestion = 0x1000200, kSlow = 0x1000300, kOther = 0x1000400;

static uint64_t Ask(uintptr_t rva) { uint64_t args[2] = {1, 2}, ret[4]{}; abi::InvokeNative(Base(), rva, args, 2, ret); return ret[0]; }
static void Tell(uintptr_t rva) { uint64_t args[2] = {0x11, 0x22}; abi::InvokeNative(Base(), rva, args, 2, nullptr); }
/// Whether the next script of the game would go on.
static bool Free() {
    std::atomic<bool> in{false};
    std::thread t([&] { Enter(&TheGate()); in = true; Leave(&TheGate()); });
    for (int i = 0; i < 100 && !in; ++i) Sleep(5);
    const bool free = in;
    while (!in && TheGate().owner.load() == GetCurrentThreadId()) Leave(&TheGate());
    t.join();
    return free;
}

// ---------------------------------------------------------------- the checks

static void Fails() {
    Check(Ask(kQuestion) == 7 && g_ran == 1 && Free(), "a function that goes well answers");
    g_breaks = true;
    Tell(kOrder);
    Check(!Free(), "without knowing the lock, one that fails leaves the next script waiting: the crash of the sixth game");
    std::vector<calls::Fault> f = calls::TakeFaults();
    Check(f.size() == 1 && f[0].given == -1 && f[0].call.rva == kOrder && f[0].call.args[1] == 0x22 && f[0].code == EXCEPTION_ACCESS_VIOLATION, "but it is written down which one, and with what");

    calls::UseLock(Base(), Enter, Leave, &TheGate());
    calls::Begin();
    Check(Ask(kQuestion) == 0 && Free(), "one that fails with the lock in hand gives it back, and answers zero");
    f = calls::TakeFaults();
    Check(f.size() == 1 && f[0].given == 1 && !f[0].blocked, "once");
    const std::string line = calls::Told(f[0], "GetSomething");
    Check(line.find("[fault] GetSomething 0x01000200 failed inside the game: 0xC0000005") == 0 && line.find("the lock of the game was given back") != std::string::npos, "and the log says it");

    const int before = g_ran;
    Tell(kOrder);
    f = calls::TakeFaults();
    Check(Free() && f.size() == 1 && f[0].given == 2 && f[0].blocked, "an order that fails for the second time had it twice, and it is not given again");
    Tell(kOrder);
    Check(g_ran == before + 1 && calls::TakeFaults().empty(), "and it is not");
    Ask(kQuestion); Ask(kQuestion);
    Check(g_ran == before + 3 && Free(), "a question is still asked");
    calls::TakeFaults();

    // What the game had before is not ours to give back.
    Enter(&TheGate());
    calls::Begin();
    Ask(kQuestion);
    Check(TheGate().owner.load() == GetCurrentThreadId() && TheGate().count == 1, "what this thread had before stays");
    Leave(&TheGate());
    calls::Begin();
    g_breaks = false;
    Check(Ask(kQuestion) == 7 && Free() && calls::Running().rva == 0, "and everything goes on");
    calls::TakeFaults();
}

static void Times() {
    calls::TakeSlowest();
    Sleep(60);
    calls::TakeSlowest();
    Ask(kQuestion);
    Check(calls::TakeSlowest().rva == 0, "a quick frame has no slow function");
    Ask(kQuestion); Tell(kSlow); Ask(kQuestion);
    const calls::SlowCall s = calls::TakeSlowest();
    Check(s.rva == kSlow && s.ms > 20 && s.ms < 200, "the one that took long is known, and how long");
    trace::FrameWatch w;
    w.Frame(1000);
    w.Spent("copies", 31);
    w.Frame(1031, "SetSomething", s.ms);
    const std::vector<std::string> said = w.TakeLines();
    Check(said.size() == 1 && said[0].find("copies 31.0; slowest call SetSomething ") != std::string::npos, "and the line of the stutter names it");

    LARGE_INTEGER a, b, per;
    QueryPerformanceFrequency(&per);
    QueryPerformanceCounter(&a);
    for (int i = 0; i < 1000000; ++i) Ask(kOther);
    QueryPerformanceCounter(&b);
    const double ns = double(b.QuadPart - a.QuadPart) * 1e9 / double(per.QuadPart) / 1e6;
    std::printf("     each call costs %.0f ns with all this\n", ns);
    Check(ns < 300, "and it costs next to nothing");
}

static void Doors() {
    const abi::NativeHandle car{5, 6};
    g_lost = 0;
    Check(parts::LostDoors(Base(), car) == 0, "a car with its doors open has not lost any");
    parts::LoseDoors(Base(), car, 0x05, 0);
    Check(g_gone == 5 && g_pieces == 0, "the doors of a copy go away without a piece");
    g_gone = 0;
    parts::LoseDoors(Base(), car, 0x07, 0);
    Check(g_gone == 2, "one that is already off is not taken off again");
    Check(parts::LostDoors(Base(), car) == 7, "and it is known which ones");
}

static uint32_t g_screen = 0;
static std::string g_asked;
static void __fastcall ScreenName(abi::RageNativeCallCtx* c) { c->ret[0] = c->args[2] == 0 ? g_screen : 0; }
/// It reads its lists as the game does (0x3C24720): what each thing measures at +0x10, and the first at +0x28.
static void __fastcall GiveScreen(abi::RageNativeCallCtx* c) {
    const auto at = [&](int arg, uint32_t i) { const uint8_t* p = reinterpret_cast<const uint8_t*>(c->args[arg]); uint32_t v = 0; std::memcpy(&v, p + 0x28 + size_t(*reinterpret_cast<const uint32_t*>(p + 0x10)) * i, 4); return v; };
    for (uint32_t i = 0; i < uint32_t(c->args[6]); ++i) g_asked += std::to_string(c->args[0]) + ": " + std::to_string(at(2, i)) + " " + std::to_string(at(5, i)) + "x" + std::to_string(at(4, i)) + " " + std::to_string(c->args[7] | c->args[8]) + ";";
}

static void Screens() {
    const auto put = [](game::Fn fn, auto* code) { const game::Row& row = game::kRows[size_t(fn)]; Put(row.rva, code); std::memcpy(Page(row.rva + row.mark), &row.hash, 8); };
    put(game::Fn::IsEntityAnObject, Yes);
    put(game::Fn::RenderTargetHashOf, ScreenName);
    put(game::Fn::SetEntityRenderTargets, GiveScreen);
    wchar_t temp[MAX_PATH]{};
    GetTempPathW(MAX_PATH, temp);
    const std::wstring dir = std::wstring(temp) + L"scarlett_screens_" + std::to_wstring(GetCurrentProcessId()), file = dir + L"\\" + game::ObjectScreens::kFile;
    CreateDirectoryW(dir.c_str(), nullptr);
    const auto trying = [&] { return GetFileAttributesW(file.c_str()) != INVALID_FILE_ATTRIBUTES; };
    const abi::NativeHandle tv{5, 6};
    {
        game::ObjectScreens s;
        s.Open(dir, "one");
        Check(s.Give(Base(), tv, 0, 1022, 574, 1000).find("no screen") != std::string::npos && g_asked.empty() && !trying(), "screens: an object without one is not asked for anything");
        g_screen = 777;
        Check(s.Give(Base(), tv, 0, 1022, 574, 1000).empty() && g_asked == "5: 777 1022x574 0;", "screens: its name and its measures, as the game reads them");
        Check(!s.Give(Base(), tv, 1, 1022, 574, 1000).empty() && !s.Give(Base(), tv, 4, 1022, 574, 1000).empty() && !s.Give(Base(), tv, -1, 1022, 574, 1000).empty() && !s.Give(Base(), tv, 0, 2048, 574, 1000).empty() && !s.Give(Base(), tv, 0, 0, 0, 1000).empty()
            && !s.Give(Base(), abi::NativeHandle{}, 0, 1022, 574, 1000).empty() && g_asked == "5: 777 1022x574 0;", "screens: and nothing that the game would not take");
        Check(trying(), "screens: while it is not known whether the game can do it, a file says so");
        s.Step(10000);
        const bool still = trying();
        s.Step(20000);
        Check(still && !trying(), "screens: after a while it is known");
    }
    for (int i = 0; i < 2; ++i) { game::ObjectScreens s; s.Open(dir, "one"); (void)s.Give(Base(), tv, 0, 1022, 574, 1000); }  // the game fell both times
    {
        game::ObjectScreens s;
        s.Open(dir, "one");
        g_asked.clear();
        Check(s.Give(Base(), tv, 0, 1022, 574, 1000).find("closed twice") != std::string::npos && g_asked.empty(), "screens: after two falls there are none");
        game::ObjectScreens other;
        other.Open(dir, "two");
        Check(other.No(Base(), tv, 0).empty(), "screens: until another version");
    }
    DeleteFileW(file.c_str());
    RemoveDirectoryW(dir.c_str());
}

static void TooMany() {
    g_breaks = true;
    for (uint32_t i = calls::FaultCount(); i < calls::kMostFaults; ++i) Ask(kQuestion);
    bool out = false;
    [&] { __try { Ask(kQuestion); } __except (EXCEPTION_EXECUTE_HANDLER) { out = true; } }();
    Check(out && calls::Running().rva == kQuestion, "after too many the plugin stops, and it is known where it was");
    calls::GiveBack();
    Check(Free(), "without keeping the lock either");
}

/// Two threads that take two locks the other way round, as the game and a function that gives a task.
static Gate g_list, g_somebody;
static std::atomic<int> g_step{0};
static bool g_met = false;
/// As Enter, but it gives up: a test that stays for ever tells nothing.
static bool Within(Gate& g, int ms) {
    for (const uint64_t until = GetTickCount64() + ms; GetTickCount64() < until; SwitchToThread()) {
        uint32_t nobody = 0;
        if (g.owner.load() == GetCurrentThreadId()) { ++g.count; return true; }
        if (g.owner.compare_exchange_strong(nobody, GetCurrentThreadId())) { g.count = 1; return true; }
    }
    return false;
}
/// It gives a task: the character, and then the list.
static void __fastcall GivesTask(abi::RageNativeCallCtx*) {
    Enter(&TheGate());
    Enter(&g_somebody);
    g_step = 1;
    for (const uint64_t until = GetTickCount64() + 300; g_step == 1 && GetTickCount64() < until;) SwitchToThread();
    if (Within(g_list, 400)) Leave(&g_list); else g_met = true;
    Leave(&g_somebody);
    if (g_breaks) { Enter(&g_list); Enter(&g_list); Enter(&g_somebody); Leave(&g_somebody); Break(); }
    Leave(&TheGate());
}
static void Tasks() {
    constexpr uint32_t kGives = 0x1000500, kNotTask = 0x1000600;
    static const uint32_t only[] = {kGives};
    Put(kGives, GivesTask); Put(kNotTask, GivesTask);
    calls::TakeFaults();
    const auto both = [&](uint32_t rva) {
        g_step = 0; g_met = false;
        // The thread of the game: the list, and then each character.
        std::thread game([] {
            for (const uint64_t until = GetTickCount64() + 200; g_step == 0 && GetTickCount64() < until;) SwitchToThread();
            if (!Within(g_list, 2000)) return;
            g_step = 2;
            if (Within(g_somebody, 200)) Leave(&g_somebody); else g_met = true;
            Leave(&g_list);
        });
        Tell(rva);
        game.join();
        return g_met;
    };
    const uint32_t count = calls::TasksInOrder();
    Check(both(kGives), "tasks: without an order, the two threads wait for each other");
    calls::UseTaskOrder(&g_list, only, 1);
    Check(!both(kGives) && calls::TasksInOrder() == count + 1 && g_list.owner == 0 && Free(), "tasks: with the list first they do not, and both locks are free after");
    Check(both(kNotTask) && calls::TasksInOrder() == count + 1, "tasks: a function that gives none is called as always");
    calls::OrderTasks(false);
    Check(both(kGives), "tasks: switched off, as before");
    calls::OrderTasks(true);

    g_breaks = true;
    g_step = 2;
    calls::Begin();
    Tell(kGives);
    g_breaks = false;
    Check(g_list.owner == 0 && g_list.count == 0 && Free() && calls::TakeFaults().size() == 1, "tasks: one that fails with both in hand gives both back");
    Enter(&g_list);
    g_step = 2;
    Tell(kGives);
    Check(g_list.owner == GetCurrentThreadId() && g_list.count == 1, "tasks: what this thread had before stays");
    Leave(&g_list);
    calls::UseTaskOrder(nullptr, nullptr, 0);

    const std::vector<uint32_t>& list = tasks::List();
    const auto has = [&](uint32_t rva) { return std::binary_search(list.begin(), list.end(), rva); };
    Check(list.size() > 120 && std::is_sorted(list.begin(), list.end()) && has(0x044BD5C0) && has(0x04BFA020) && has(0x044C5BE0) && has(0x044BC990) && has(0x044BCA00) && !has(0x04504480) && !has(0x044BC040), "tasks: which ones they are (" + std::to_string(list.size()) + ")");
    Check(!tasks::Install(Base()), "tasks: nothing in another build");
}

/// The tables of the game that close it when they are full.
static void HowFull() {
    struct Header { uint64_t data = 1; uint32_t place = 0, most = 0, used = 0; uint8_t rest[0x40]{}; };
    static Header heads[room::kTableCount];
    static uint8_t maker[0x80]{};
    const int most[] = {200, 150, 250, 300, 600, 1000, 1850};
    for (size_t i = 0; i < room::kTableCount; ++i) {
        const room::Table& t = room::kTables[i];
        heads[i].place = t.place; heads[i].most = most[i];
        Page(t.putsIt); Page(t.at);
        std::memcpy(g_image + t.putsIt, t.code, sizeof(t.code));
        *reinterpret_cast<void**>(g_image + t.at) = &heads[i];
    }
    Page(room::kRvaScriptCarsAsked); Page(room::kRvaMakerAsked); Page(room::kRvaMaker);
    int32_t& cars = *reinterpret_cast<int32_t*>(Page(room::kRvaScriptCars));
    int32_t& coming = *reinterpret_cast<int32_t*>(maker + room::kMakerWaiting);
    *reinterpret_cast<void**>(g_image + room::kRvaMaker) = maker;
    std::memcpy(g_image + room::kRvaMakerAsked, room::kMakerAsked, sizeof(room::kMakerAsked));

    room::Room r;
    uint64_t now = 1000;
    const auto look = [&] { r.Look(Base(), now += 200); };
    const auto who = [&](bool car) { return car ? int(r.ForCar(room::For::Traffic)) * 100 + int(r.ForCar(room::For::Script)) * 10 + int(r.ForCar(room::For::Player))
                                                : int(r.ForPerson(room::For::Traffic)) * 100 + int(r.ForPerson(room::For::Script)) * 10 + int(r.ForPerson(room::For::Player)); };
    Check(who(true) == 111 && who(false) == 111, "room: before the first look nobody waits");
    cars = 99;
    look();
    std::vector<std::string> said = r.TakeLines();
    Check(said.size() == 1 && said[0].find("not in this build") != std::string::npos && said[0].find("script cars") != std::string::npos && !r.Now(room::kScriptCars).Known() && who(true) == 111,
          "room: a number whose code is another one is not read");

    std::memcpy(g_image + room::kRvaScriptCarsAsked, room::kScriptCarsAsked, sizeof(room::kScriptCarsAsked));
    room::Room again;
    const auto both = [&] { again.Look(Base(), now += 200); };
    cars = 80; coming = 3;
    both();
    Check(again.Now(room::kScriptCars).used == 83 && again.ForCar(room::For::Traffic), "room: the cars that there are and the ones on their way");
    cars = 84;
    both();
    Check(!again.ForCar(room::For::Traffic) && again.ForCar(room::For::Script) && again.ForPerson(room::For::Traffic), "room: near the hundred the traffic waits, and the people do not");
    cars = 79;
    both();
    Check(!again.ForCar(room::For::Traffic), "room: one car less does not open it again");
    cars = 60;
    both();
    Check(again.ForCar(room::For::Traffic), "room: and some less do");

    for (const auto& step : {std::pair<int, int>{160, 111}, {171, 11}, {185, 1}, {195, 0}}) {
        heads[0].used = step.first;
        look();
        Check(who(true) == step.second && who(false) == 111, "room: " + std::to_string(step.first) + " of 200 models of cars");
    }
    Check(r.ShareOfCars() < 1.0f && r.ShareOfPeople() == 1.0f, "room: and then the game itself makes fewer cars");
    r.Turn(false);
    Check(who(true) == 111 && r.ShareOfCars() == 1.0f, "room: switched off, nobody waits");
    r.Turn(true);
    heads[0].used = 201;
    look();
    Check(r.Now(0).used == 195, "room: a number that cannot be is not believed");
    heads[0].used = 20; heads[4].used = 400;
    look();
    Check(who(true) == 111 && who(false) == 11, "room: the movements are for the people");
    heads[4].used = 100; heads[5].used = 950;
    look();
    Check(who(true) == 1 && who(false) == 1 && !r.ForThing(room::For::Script) && r.ForThing(room::For::Player), "room: the things of the scripts are of cars, people and objects");
    heads[5].used = 880; heads[4].used = 400;
    look();
    Check(r.ForThing(room::For::Script) && r.ForThing(room::For::Traffic) == false, "room: and with room again only the traffic waits");
    heads[5].used = 100; heads[6].used = 1800;
    look();
    Check(!r.ForThing(room::For::Script) && r.ForCar(room::For::Player), "room: the same with the list of the owners");
    heads[6].used = 100;
    *reinterpret_cast<void**>(g_image + room::kTables[4].at) = reinterpret_cast<void*>(uintptr_t(0x10));
    look();
    Check(r.Now(4).used == 400, "room: a table that is not there is not read");
}

/// A port may have its own in the place of a function of the game. Suspect 3.2.1 does it with the lock: a jump, the rest of the instructions
/// that it took filled with CC, and from there on everything as it was. With that the phone, the models and the plates went away.
static void Ports() {
    struct Real { uintptr_t at; std::string code; size_t whole; };
    const auto b = [](const char* t, size_t n) { return std::string(t, n); };
    const Real real[] = {
        {abi::kRvaScriptMutexLock, b("\x41\x57\x41\x56\x56\x57\x55\x53\x48\x83\xEC\x28\x8B\x69\x1C\x48\x8B\x19\x65\x48\x8B\x04\x25\x58", 24), 12},
        {abi::kRvaScriptMutexUnlock, b("\x48\x8B\x01\xFF\x49\x10\x75\x2A\x49\xB8\x00\x00\x00\x00\xFF\xFF\xFF\xFF\x44\x8D", 20), 6},
        {abi::kRvaSpatialFindInSphere, b("\x48\x83\xEC\x58\xC4\xE2\x79\x18\xC2\x4C\x8D\x44\x24\x40\x8B\x84\x24\x80\x00\x00", 20), 9},
        {abi::kRvaCreateVehHandle, b("\x56\x57\x53\x48\x83\xEC\x20\xC5\xF8\x57\xC0\x44\x89\xC3\x48\x89\xD6\x48\x89\xCF", 20), 7},
        {abi::kRvaCreatePedHandle, b("\x41\x56\x56\x57\x53\x48\x83\xEC\x38\xC5\xF8\x57\xC0\x48\x89\xD6\x48\x89\xCF\xC5", 20), 5},
        {abi::kWeatherPlaceFn, b("\x8B\x05\xBE\x0C\xE7\x08\x48\x85\xC0\x74\x1D\x48\x8B\x15\xB6\x0C\xE7\x08\x45\x31", 20), 6},
    };
    const auto asItWas = [&] { for (const Real& r : real) std::memcpy(Page(r.at), r.code.data(), r.code.size()); };
    constexpr uintptr_t kStep = 0x2000;
    Put(kStep, Enter);
    const auto jump = [&](const Real& r, uintptr_t to, bool fill) {
        uint8_t* const at = g_image + r.at;
        const int32_t away = static_cast<int32_t>(static_cast<int64_t>(to) - static_cast<int64_t>(r.at + 5));
        at[0] = 0xE9;
        std::memcpy(at + 1, &away, 4);
        if (fill) std::memset(at + 5, 0xCC, r.whole - 5);
    };
    // One weather, with its name.
    const uint32_t one = 1, name = 0x1234;
    static uint8_t types[0x100]{};
    std::memcpy(types, &name, 4);
    const uint8_t* const list = types;
    Page(abi::kWeatherShorts);
    Page(abi::kWeatherTypes);
    std::memcpy(g_image + abi::kWeatherTypes, &one, 4);
    std::memcpy(g_image + abi::kWeatherTypes + 0x38, &list, 8);
    const auto works = [&] { return abi::UseGameLock(Base()) && abi::VerifySpatialEnumPrologues(Base()) && abi::WeatherPlace(Base(), name) == 0; };

    asItWas();
    Check(works(), "ports: the functions of the game are known");
    bool each = true, kept = true, longOne = true;
    for (const Real& r : real) {
        asItWas();
        jump(r, kStep, true);
        if (!works()) { each = false; std::printf("     | 0x%08llX\n", static_cast<unsigned long long>(r.at)); }
        asItWas();
        jump(r, kStep, false);
        kept = kept && works();
        asItWas();
        void (__fastcall* const to)(void*) = Enter;
        if (r.code.size() >= 18 + 2) { std::memcpy(g_image + r.at, "\xFF\x25\x00\x00\x00\x00", 6); std::memcpy(g_image + r.at + 6, &to, 8); longOne = longOne && works(); }
    }
    Check(each, "ports: also with the one of a port in the place of any of them, which is what Suspect does");
    Check(kept, "ports: and without the filling");
    Check(longOne, "ports: and with a long jump");

    asItWas();
    for (const Real& r : real) jump(r, kStep, true);
    Check(works(), "ports: and all of them at once");

    bool refused = true;
    for (const Real& r : real) {
        asItWas();
        jump(r, kStep, true);
        g_image[r.at + 17] ^= 1;
        refused = refused && !works();
        asItWas();
        jump(r, 0x7000000, true);  // there is nothing there
        refused = refused && !works();
        asItWas();
        g_image[r.at + 2] ^= 1;
        refused = refused && !works();
    }
    Check(refused, "ports: but not another function, nor a jump to nowhere");
    asItWas();
    Check(works(), "ports: and it can be asked again");
}

/// The memory of the game is in pieces of hundreds of megabytes, and asking Windows about one of its pages went through the whole piece:
/// ten milliseconds for each gigabyte. With the time of the server, every five seconds, the game stood still for a quarter of a second.
static void BigMemory() {
    constexpr size_t kBytes = size_t(256) << 20, kPage = 4096;
    auto* const big = static_cast<uint8_t*>(VirtualAlloc(nullptr, kBytes, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
    if (big == nullptr) { Check(false, "memory: there is room for the check"); return; }
    for (size_t i = 0; i < kBytes; i += kPage) big[i] = 1;
    constexpr uint32_t kTypes = 24;
    for (uint32_t i = 0; i < kTypes; ++i) { const uint32_t name = 0x1000 + i; std::memcpy(big + kPage + i * weather::kTypeBytes, &name, 4); }
    const uint8_t* const list = big + kPage;
    std::memcpy(g_image + abi::kWeatherTypes, &kTypes, 4);
    std::memcpy(g_image + abi::kWeatherTypes + 0x38, &list, 8);
    LARGE_INTEGER per{}, from{}, to{};
    QueryPerformanceFrequency(&per);
    QueryPerformanceCounter(&from);
    bool found = true;
    for (int i = 0; i < 3; ++i) found = abi::WeatherPlace(Base(), 0x1000 + kTypes - 1) == int(kTypes) - 1 && found;  // as often as with each message
    QueryPerformanceCounter(&to);
    const double ms = double(to.QuadPart - from.QuadPart) * 1000.0 / double(per.QuadPart);
    std::printf("     | %.2f ms\n", ms);
    Check(found && ms < 5.0, "memory: looking for the weather takes nothing, however big the memory of the game is");

    uint8_t read[16]{};
    const auto can = [&](const uint8_t* at, size_t n) { return abi::SafeReadCodeBytes(reinterpret_cast<uintptr_t>(at), read, n); };
    uint8_t* const page = big + 10 * kPage;
    DWORD was = 0;
    page[-1] = 7;
    Check(can(page - 1, 1) && read[0] == 7 && can(page - 8, 16), "memory: what is there is read, also from one page to the next");
    VirtualProtect(page, kPage, PAGE_NOACCESS, &was);
    Check(!can(page, 4) && !can(page - 8, 16) && can(page - 8, 8), "memory: what cannot be read is not, nor what ends in it");
    VirtualProtect(page, kPage, PAGE_READWRITE | PAGE_GUARD, &was);
    Check(!can(page, 4) && !can(page, 4), "memory: and a page with a guard keeps it");
    VirtualProtect(page, kPage, PAGE_READONLY, &was);
    Check(can(page, 4) && !can(nullptr, 4) && !can(page, 0), "memory: one that is only for reading is read");
    VirtualFree(big, 0, MEM_RELEASE);
    Check(!can(page, 4), "memory: and one that was given back is not");
    auto* const fresh = static_cast<uint8_t*>(VirtualAlloc(nullptr, kPage, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
    Check(fresh != nullptr && can(fresh, 4) && read[0] == 0, "memory: one that nobody has touched yet is read too");
    if (fresh != nullptr) VirtualFree(fresh, 0, MEM_RELEASE);
}

int main() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    g_image = static_cast<uint8_t*>(VirtualAlloc(nullptr, 0xB000000, MEM_RESERVE, PAGE_NOACCESS));
    Page(abi::kRvaScriptEntityMutex);
    new (&TheGate()) Gate();
    Put(kOrder, Order); Put(kQuestion, Question); Put(kSlow, Slow); Put(kOther, Yes);
    Put(abi::kNatIsVehicleDoorBroken, Broken); Put(abi::kNatSetVehicleDoorBroken, Lose);
    Put(abi::kRvaVehicleResolve, Car); Put(abi::kRvaVehicleControls, Controls);
    Fails();
    Times();
    Doors();
    Tasks();
    Screens();
    TooMany();
    HowFull();
    Ports();
    BigMemory();
    std::printf(g_failed == 0 ? "ALL OK\n" : "%d FAILED\n", g_failed);
    return g_failed;
}
