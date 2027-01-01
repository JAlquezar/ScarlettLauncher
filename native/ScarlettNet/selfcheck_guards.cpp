// SPDX-License-Identifier: Apache-2.0
// Development tool: the guards of GameGuards.h over small functions written here, with the same bytes in the places that they touch.
// Build and run: selfcheck.ps1
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include "GameGuards.h"
#include "Police.h"
#include "StreetLights.h"

#include <cstdio>
#include <string>
#include <thread>
#include <vector>

using namespace scarlett;

static int g_failed = 0;
static void Check(bool ok, const char* what) {
    std::printf("%s %s\n", ok ? "OK  " : "FAIL", what);
    if (!ok) ++g_failed;
}

/// As long as the image of the game up to the last place, with memory only where it is needed.
struct Image {
    uint8_t* base = static_cast<uint8_t*>(VirtualAlloc(nullptr, 0x6000000, MEM_RESERVE, PAGE_READWRITE));
    void Write(uint32_t at, std::initializer_list<uint8_t> code) {
        VirtualAlloc(base + (at & ~0xFFFu), 0x2000, MEM_COMMIT, PAGE_READWRITE);
        std::memcpy(base + at, code.begin(), code.size());
    }
    void Address(uint32_t at, const void* to) { std::memcpy(base + at, &to, 8); }
    void Seal() {
        for (uint32_t at = 0; at < 0x6000000; at += 0x1000) {
            MEMORY_BASIC_INFORMATION m{};
            DWORD old = 0;
            if (VirtualQuery(base + at, &m, sizeof(m)) != 0 && m.State == MEM_COMMIT) VirtualProtect(base + at, 0x1000, PAGE_EXECUTE_READ, &old);
        }
    }
};

struct Part { uint8_t bytes[0x1200]{}; };
using PartFn = uint64_t(__fastcall*)(const void*, void*, void*, void*, void*, void*, const void*);

/// 1000 when the function fails inside.
static uint64_t Ask(PartFn fn, const void* part) {
    volatile uint8_t room[2048];  // the way out of the last one reads far up the stack
    room[0] = 1;
    __try { return fn(part, nullptr, nullptr, nullptr, nullptr, nullptr, part) + room[0] - 1; } __except (EXCEPTION_EXECUTE_HANDLER) { return 1000; }
}

static std::atomic<int> g_inside{0}, g_met{0};
static volatile long g_sum = 0;
static bool g_breaks = false;
static void Job(void*) {
    if (g_breaks) RaiseException(0xE0000001, 0, 0, nullptr);
    if (g_inside.fetch_add(1) != 0) ++g_met;
    for (int i = 0; i < 50; ++i) g_sum = g_sum + 1;
    g_inside.fetch_sub(1);
}

static void Fill(Image& m) {
    // Each one receives the part in rcx, and in the seventh argument for the way out that reads it from the stack.
    m.Write(0x024F5752 - 5, {0x41, 0x56, 0x48, 0x89, 0xC8, 0x4C, 0x8B, 0xB0, 0x10, 0x01, 0, 0, 0x41, 0x8B, 0x86, 0x9C, 0, 0, 0, 0x41, 0x5E, 0xC3});
    m.Write(0x024F57A7, {0x48, 0x8B, 0x4C, 0x24, 0x40, 0x48, 0x8B, 0x81, 0x60, 0x11, 0, 0, 0x41, 0x5E, 0xC3});
    m.Write(0x024F5431 - 5, {0x41, 0x56, 0x48, 0x89, 0xC8, 0x48, 0x8B, 0x88, 0x10, 0x01, 0, 0, 0x0F, 0xB6, 0x41, 0x30, 0x41, 0x5E, 0xC3});
    m.Write(0x024F552F, {0x4C, 0x8D, 0xB4, 0x24, 0x70, 0x01, 0, 0, 0xB8, 55, 0, 0, 0, 0x41, 0x5E, 0xC3});
    m.Write(0x024F4FD5 - 4, {0x53, 0x48, 0x89, 0xCB, 0x8B, 0x8B, 0x9C, 0, 0, 0, 0x89, 0xC8, 0x5B, 0xC3});
    m.Write(0x024F58EE, {0xC5, 0xF8, 0x28, 0xB4, 0x24, 0xE0, 0x02, 0, 0, 0xB8, 99, 0, 0, 0, 0x5B, 0xC3});
    m.Write(guards::kRecord_, {0x56, 0x57, 0x48, 0x83, 0xEC, 0x28, 0x48, 0x8B, 0x41, 0x10, 0x8B, 0x80, 0x9C, 0, 0, 0, 0x48, 0x83, 0xC4, 0x28, 0x5F, 0x5E, 0xC3});
    m.Write(guards::kTouches, {0x41, 0x57, 0x41, 0x56, 0x41, 0x54, 0x56, 0x48, 0x83, 0xEC, 0x28, 0x48, 0xB8, 0, 0, 0, 0, 0, 0, 0, 0, 0xFF, 0xD0, 0x48, 0x83, 0xC4, 0x28, 0x5E, 0x41, 0x5C, 0x41, 0x5E, 0x41, 0x5F, 0xC3});
    m.Address(guards::kTouches + 13, reinterpret_cast<const void*>(&Job));
    m.Write(guards::kTouchesNoMore, {0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x48, 0xB8, 0, 0, 0, 0, 0, 0, 0, 0, 0xFF, 0xD0, 0x48, 0x83, 0xC4, 0x20, 0x5B, 0x5F, 0x5E, 0xC3});
    m.Address(guards::kTouchesNoMore + 9, reinterpret_cast<const void*>(&Job));
}

static std::wstring Folder() {
    wchar_t path[MAX_PATH]{};
    GetModuleFileNameW(nullptr, path, MAX_PATH);
    const std::wstring whole = path;
    return whole.substr(0, whole.find_last_of(L'\\') + 1);
}

/// The two jobs at once from several threads. @return how many times one met another inside
static int Together(const Image& m) {
    g_met = 0;
    std::vector<std::thread> all;
    for (int t = 0; t < 4; ++t)
        all.emplace_back([&m, t] { for (int i = 0; i < 60000; ++i) reinterpret_cast<void(__fastcall*)(void*)>(m.base + (((i + t) & 1) != 0 ? guards::kTouches : guards::kTouchesNoMore))(nullptr); });
    for (auto& t : all) t.join();
    return g_met;
}
static bool Falls(uint8_t* at) { __try { reinterpret_cast<void(__fastcall*)(void*)>(at)(nullptr); return false; } __except (EXCEPTION_EXECUTE_HANDLER) { return true; } }

/// Where a junction is in its cycle, in a game whose own clock says this.
static Image Junction(uint32_t ownMs) {
    Image m;
    const auto b = [&](int i) { return static_cast<uint8_t>(ownMs >> i * 8); };
    m.Write(lights::kPhase, {0x56, 0x57, 0x48, 0x83, 0xEC, 0x28, 0x89, 0xD6, 0x89, 0xCF, 0xB8, b(0), b(1), b(2), b(3), 0x01, 0xF0, 0x31, 0xD2, 0xF7, 0xF7, 0x89, 0xD0, 0x48, 0x83, 0xC4, 0x28, 0x5F, 0x5E, 0xC3});
    m.Seal();
    return m;
}
static void Lights() {
    using Fn = uint32_t(__fastcall*)(uint32_t, uint32_t);
    constexpr uint32_t kCycle = 46500;
    const Image one = Junction(1000), two = Junction(912345);
    const auto at = [](const Image& m) { return reinterpret_cast<Fn>(m.base + lights::kPhase); };
    Check(at(one)(kCycle, 500) == 1500 && at(two)(kCycle, 0) == 912345 % kCycle, "lights: two games that began at another time are at another point");
    Check(lights::StreetLights::Open(Folder(), "9.9.9", reinterpret_cast<uintptr_t>(one.base), 1000).find("clock of the server") != std::string::npos, "lights: it is put");
    Check(at(one)(kCycle, 500) == 1500, "lights: without a server it goes by its own clock");
    constexpr int64_t kServer = 1800000012345;
    lights::Shared() = kServer;
    Check(at(one)(kCycle, 500) == kServer % kCycle && at(one)(30500, 0) == kServer % 30500, "lights: with one, every junction is where the clock of the server says, whatever its game moved it");
    lights::Shared() = kServer + 3500;
    Check(at(one)(kCycle, 0) == (kServer + 3500) % kCycle, "lights: and it goes on");
    lights::Shared() = 0;
    Check(at(one)(kCycle, 500) == 1500, "lights: switched off, its own again");
    Tried::OnExit();
}

/// The stars that the game gives, the ones that the resources leave, and the arrest.
static void Stars() {
    police::Police p;
    police::Police::Do d = p.Step(0, false, 6, 1000);
    Check(d.most == 6 && !d.clear && !d.release && d.raise == 0, "police: it begins with what the game has");
    Check(p.Step(0, false, 6, 1016).most == -1 && p.Step(0, false, 6, 3100).most == 6, "police: and it is said again now and then, because the game also changes it");
    d = p.Step(4, false, 2, 4000);
    Check(d.most == 2 && d.clear && d.raise == 0, "police: with more than there may be, first they go");
    Check(p.Step(0, false, 2, 4016).raise == 0 && p.Step(0, false, 2, 4300).raise == 2 && p.Step(2, false, 2, 4316).raise == 0, "police: and a moment later, once, the ones that stay");
    d = p.Step(3, false, 0, 5000);
    Check(d.clear && p.Step(0, false, 0, 5400).raise == 0, "police: where there is none nothing comes back");

    p.Ask(5);
    Check(p.Step(0, false, 6, 6000).raise == 5, "police: stars that are asked for are given");
    p.Ask(1);
    d = p.Step(5, false, 6, 7000);
    Check(d.clear && d.raise == 0 && p.Step(0, false, 6, 7300).raise == 1, "police: and also fewer, that the game does not know how to do");
    p.Ask(6);
    Check(p.Step(1, false, 3, 7400).raise == 3, "police: never more than there may be");

    Check(p.TakeArrest() == 0, "police: nobody was arrested yet");
    p.Step(3, false, 6, 8000);
    d = p.Step(0, true, 6, 8016);  // the game takes the stars away in the same frame
    Check(d.release && d.clear && p.TakeArrest() == 3 && p.TakeArrest() == 0, "police: an arrest is undone and told once, with the stars that there were");
    Check(!p.Step(0, true, 6, 8032).release && p.Step(0, true, 6, 10100).release && p.TakeArrest() == 0, "police: if the game insists it is undone again, and it is not another one");
    p.Step(0, false, 6, 10200);
    Check(p.Step(0, true, 6, 60000).release && p.TakeArrest() == 0, "police: without stars there is no arrest to tell");
}

int main() {
    Lights();
    Stars();
    Image other;
    Fill(other);
    other.base[0x024F57A7 + 4] = 0x48;  // another build: its way out is not that one
    other.Seal();
    std::atomic<uint8_t> on{1};
    std::atomic<uint64_t> times{0};
    guards::PlaceGuard refused;
    Check(!refused.Install(other.base, guards::kPlaces[0], &on, &times) && other.base[0x024F5752] == 0x4C, "with another way out nothing is touched");

    Image m;
    Fill(m);
    m.Seal();
    Part linked, joined, alone;
    const void* to = &joined;
    std::memcpy(linked.bytes + 0x110, &to, 8);
    joined.bytes[0x9C] = linked.bytes[0x9C] = 7;
    joined.bytes[0x30] = 3;
    linked.bytes[0x1160] = alone.bytes[0x1160] = 77;
    const auto fn = [&](uint32_t at) { return reinterpret_cast<PartFn>(m.base + at); };
    const PartFn link = fn(0x024F5752 - 5), kind = fn(0x024F5431 - 5), near_ = fn(0x024F4FD5 - 4);
    Check(Ask(link, &linked) == 7 && Ask(kind, &linked) == 3 && Ask(near_, &linked) == 7, "before, with everything there");
    Check(Ask(link, &alone) == 1000 && Ask(kind, &alone) == 1000 && Ask(near_, nullptr) == 1000, "before, without what it was joined to, the game falls");
    int met = 0;
    for (int i = 0; i < 100 && met == 0; ++i) met = Together(m);  // with the computer busy they may run one after another
    Check(met > 0, "before, two threads are in the list at once");

    // It is put while others are running it.
    std::atomic<bool> stop{false};
    std::atomic<int> wrong{0}, asked{0};
    std::vector<std::thread> busy;
    for (int t = 0; t < 3; ++t) busy.emplace_back([&] { while (!stop) { if (Ask(link, &linked) != 7 || Ask(kind, &linked) != 3 || Ask(near_, &linked) != 7) ++wrong; ++asked; } });
    while (asked < 1000) Sleep(1);
    const std::wstring here = Folder();
    DeleteFileW((here + guards::Guards::kFile).c_str());
    const std::string said = guards::Guards::Open(here, "9.9.9", reinterpret_cast<uintptr_t>(m.base), 1000);
    const int then = asked;
    while (asked < then + 100000) Sleep(1);
    stop = true;
    for (auto& t : busy) t.join();
    guards::State& s = guards::Now();
    Check(s.there[guards::kPart] && s.there[guards::kRecord] && s.there[guards::kTurns], "all of them are put");
    Trial file;
    file.Open(here + guards::Guards::kFile, "9.9.9");
    Tried::Step(1000 + Tried::kProvedMs);
    const int early = file.Falls();
    Tried::Step(1001 + Tried::kProvedMs);
    Check(said.find("no,") == std::string::npos && early == 1 && file.Falls() == 0, "a minute without falling, and it counts as good");
    Check(wrong == 0 && s.times[guards::kPart] == 0, "whoever was inside meanwhile notices nothing, and nothing is counted");

    Check(Ask(link, &alone) == 77 && Ask(kind, &alone) == 55 && Ask(near_, nullptr) == 99, "without what it was joined to, each one takes the way out of the game");
    Check(s.times[guards::kPart] == 3, "and it is counted");
    struct { uint64_t a[2]{}; const void* owner = nullptr; } record;
    const auto slot = reinterpret_cast<guards::RecordFn>(m.base + guards::kRecord_);
    Check(slot(reinterpret_cast<uintptr_t>(&record), 4) == 0 && s.times[guards::kRecord] == 1, "a record without owner gives nothing");
    record.owner = &joined;
    Check(slot(reinterpret_cast<uintptr_t>(&record), 4) == 7 && s.times[guards::kRecord] == 1, "and with one, what it gave");

    const int after = Together(m);
    std::printf("     %d meetings before, %d after; %llu waited, the longest %llu ms\n", met, after, s.times[guards::kTurns].load(), s.longest.load());
    Check(after == 0 && s.times[guards::kTurns] > 0 && s.skipped == 0, "the two jobs take turns");
    g_breaks = true;
    const bool fell = Falls(m.base + guards::kTouches);
    g_breaks = false;
    std::thread([&] { Together(m); }).join();
    Check(fell && s.skipped == 0, "one that fails inside gives its turn back");
    Check(!s.Told().empty() && s.Told().empty(), "the log says it once");

    s.on = 0;
    Check(Ask(link, &alone) == 1000 && Ask(near_, nullptr) == 1000 && Ask(link, &linked) == 7 && Ask(near_, &linked) == 7, "switched off, the game is as it was");
    s.on = 1;
    Check(Ask(link, &alone) == 77, "and on again");

    guards::Turns turns;
    bool got = true;
    Check(turns.Enter() && turns.Enter(), "the same thread enters twice");
    std::thread([&] { got = turns.Enter(); }).join();
    Check(!got && s.skipped == 1, "and another one does not wait for ever");
    turns.Leave();
    std::thread([&] { got = turns.Enter(); if (got) turns.Leave(); }).join();
    Check(!got, "until it has left as many times");
    turns.Leave();
    std::thread([&] { got = turns.Enter(); if (got) turns.Leave(); }).join();
    Check(got, "and then it enters");
    for (int i = 0; i < 6; ++i) { turns.Enter(); std::thread([&] { got = turns.Enter(); }).join(); turns.Leave(); }
    Check(!got && s.skipped == guards::Turns::kEnough, "after several that never came, nobody waits any more");
    std::printf(g_failed == 0 ? "selfcheck_guards: OK\n" : "selfcheck_guards: %d FAILED\n", g_failed);
    return g_failed == 0 ? 0 : 1;
}
