// SPDX-License-Identifier: Apache-2.0
// Development tool: the guards of GameGuards.h over small functions written here, with the same bytes in the places that they touch.
// Build and run: selfcheck.ps1
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include "BuildingDoors.h"
#include "CrashCamera.h"
#include "WeatherBlend.h"
#include "GameGuards.h"
#include "GameShops.h"
#include "LeadSwap.h"
#include "Police.h"
#include "StoryScripts.h"
#include "StreetLights.h"
#include "GameHud.h"
#include "Wardrobe.h"

#include <algorithm>
#include <cstdio>
#include <deque>
#include <set>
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
    uint8_t* base = static_cast<uint8_t*>(VirtualAlloc(nullptr, 0xB000000, MEM_RESERVE, PAGE_READWRITE));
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

/// How to walk back through a piece of code, as every function of the game says it. Without this, what fails inside is caught or not according
/// to what was left in the stack.
static void Framed(const uint8_t* begin, const uint8_t* end, const uint8_t* info) {
    static std::deque<RUNTIME_FUNCTION> all;  // Windows goes on reading them
    const uint8_t* base = (std::min)(begin, info);
    RUNTIME_FUNCTION f{};
    f.BeginAddress = static_cast<DWORD>(begin - base);
    f.EndAddress = static_cast<DWORD>(end - base);
    f.UnwindData = static_cast<DWORD>(info - base);
    all.push_back(f);
    RtlAddFunctionTable(&all.back(), 1, reinterpret_cast<DWORD64>(base));
}
constexpr uint32_t kFrames = 0x1000;  // where the image keeps them, 16 bytes for each
enum Frame : uint32_t { kPushesR14, kPushesRbx, kRecordFrame, kTouchesFrame, kTouchesNoMoreFrame, kContactsFrame };
constexpr size_t kByHand = 3;  // the first places have a small function of their own here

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
    static thread_local unsigned calls = 0;
    if (++calls % 512 == 0) SwitchToThread();  // they also meet in a computer with one core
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
    m.Write(guards::kContacts, {0x56, 0x48, 0x83, 0xEC, 0x20, 0x48, 0xB8, 0, 0, 0, 0, 0, 0, 0, 0, 0xFF, 0xD0, 0x48, 0x83, 0xC4, 0x20, 0x5E, 0xC3});
    m.Address(guards::kContacts + 7, reinterpret_cast<const void*>(&Job));
    for (size_t i = kByHand; i < std::size(guards::kPlaces); ++i) {
        const guards::Place& p = guards::kPlaces[i];
        m.Write(p.at, {});
        m.Write(p.away, {});
        std::memcpy(m.base + p.at, p.code.bytes, p.code.size);
        std::memcpy(m.base + p.away, p.awayCode.bytes, p.awayCode.size);
    }
    // Version, bytes of the beginning, how many codes, no frame register. Then, from the last one to the first: where it ends, and what it does.
    m.Write(kFrames, {1, 2, 1, 0, 2, 0xE0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 0, 1, 0x30, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
                      1, 6, 3, 0, 6, 0x42, 2, 0x70, 1, 0x60, 0, 0, 0, 0, 0, 0, 1, 11, 5, 0, 11, 0x42, 7, 0x60, 6, 0xC0, 4, 0xE0, 2, 0xF0, 0, 0,
                      1, 7, 4, 0, 7, 0x32, 3, 0x30, 2, 0x70, 1, 0x60, 0, 0, 0, 0, 1, 5, 2, 0, 5, 0x32, 1, 0x60, 0, 0, 0, 0, 0, 0, 0, 0});
    const auto framed = [&](uint32_t begin, uint32_t bytes, Frame f) { Framed(m.base + begin, m.base + begin + bytes, m.base + kFrames + f * 16); };
    framed(0x024F4FD5 - 4, 14, kPushesRbx);
    framed(0x024F5431 - 5, 19, kPushesR14);
    framed(0x024F552F, 16, kPushesR14);
    framed(0x024F5752 - 5, 22, kPushesR14);
    framed(0x024F57A7, 15, kPushesR14);
    framed(0x024F58EE, 16, kPushesRbx);
    framed(guards::kRecord_, 23, kRecordFrame);
    framed(guards::kTouches, 35, kTouchesFrame);
    framed(guards::kTouchesNoMore, 27, kTouchesNoMoreFrame);
    framed(guards::kContacts, 23, kContactsFrame);
}

/// What the processor has when it enters a place, and when it leaves it.
struct Regs { uint64_t rax = 0, rcx = 0, rdx = 0, rbx = 0, rbp = 0, rsi = 0, rdi = 0, r12 = 0, r13 = 0, r14 = 0, r15 = 0, stack = 0, xmm0 = 0; };
static Regs g_out;
static uint64_t g_stack = 0;

/// Writes code over what is there, also when it can already be run.
static void Poke(uint8_t* at, const std::vector<uint8_t>& code) {
    DWORD old = 0;
    VirtualProtect(at, code.size(), PAGE_EXECUTE_READWRITE, &old);
    std::memcpy(at, code.data(), code.size());
    VirtualProtect(at, code.size(), PAGE_EXECUTE_READ, &old);
    FlushInstructionCache(GetCurrentProcess(), at, code.size());
}
struct Bytes : std::vector<uint8_t> {
    Bytes& Put(std::initializer_list<uint8_t> b) { insert(end(), b); return *this; }
    Bytes& Whole(const void* p) { uint8_t b[8]; std::memcpy(b, &p, 8); insert(end(), b, b + 8); return *this; }
};
/// Code that keeps what there is in the processor, and returns that number to whoever entered with Enter().
static const uint8_t* Landing(uint8_t number) {
    static uint8_t* made[3]{};
    if (made[number] != nullptr) return made[number];
    Bytes b;
    b.Put({0x48, 0xA3}).Whole(&g_out.rax).Put({0x48, 0xB8}).Whole(&g_out);
    struct Register { uint8_t prefix, number; };
    for (const Register r : {Register{0x48, 0x48}, {0x48, 0x50}, {0x48, 0x58}, {0x48, 0x68}, {0x48, 0x70}, {0x48, 0x78}, {0x4C, 0x60}, {0x4C, 0x68}, {0x4C, 0x70}, {0x4C, 0x78}})
        b.Put({r.prefix, 0x89, r.number, static_cast<uint8_t>((b.size() - 20) / 4 * 8 + 8)});                       // mov [rax + 8 * n], register
    b.Put({0x48, 0x89, 0x60, 88, 0x66, 0x0F, 0xD6, 0x40, 96});                                                     // mov [rax + 88], rsp; movq [rax + 96], xmm0
    b.Put({0x48, 0xA1}).Whole(&g_stack).Put({0x48, 0x89, 0xC4, 0xB8, number, 0, 0, 0, 0x48, 0x81, 0xC4, 0xA8, 0, 0, 0});  // mov rsp, [stack]; mov eax, number; add rsp, 0A8h
    b.Put({0x41, 0x5F, 0x41, 0x5E, 0x41, 0x5D, 0x41, 0x5C, 0x5F, 0x5E, 0x5D, 0x5B, 0xC3});
    made[number] = static_cast<uint8_t*>(VirtualAlloc(nullptr, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
    std::memcpy(made[number], b.data(), b.size());
    return made[number];
}
/// The two ways on are at times two bytes apart: there is only room for a short jump, to where the long one fits.
static void Lands(uint8_t* at, uint8_t number) {
    const uint8_t far_ = number == 1 ? 0x60 : 0x70;
    Poke(at, {0xEB, static_cast<uint8_t>(far_ - 2)});
    Poke(at + far_, Bytes().Put({0xFF, 0x25, 0, 0, 0, 0}).Whole(Landing(number)));
}
/// Enters a place with those registers. @return the number of the landing where it ends
static int Enter(const void* place, const Regs& in) {
    static uint8_t* code = nullptr;
    if (code == nullptr) {
        code = static_cast<uint8_t*>(VirtualAlloc(nullptr, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
        Bytes b;
        b.Put({0x53, 0x55, 0x56, 0x57, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x41, 0x57, 0x48, 0x81, 0xEC, 0xA8, 0, 0, 0});
        b.Put({0x48, 0x89, 0xE0, 0x48, 0xA3}).Whole(&g_stack);                                                     // mov rax, rsp; mov [stack], rax
        b.Put({0x49, 0x89, 0xCA, 0x49, 0x89, 0xD3, 0x49, 0x8B, 0x42, 88, 0x48, 0x89, 0x44, 0x24, 0x30});             // r10 = registers, r11 = place, [rsp + 30h] = stack
        b.Put({0xC7, 0x44, 0x24, 0x2C, 99, 0, 0, 0});
        b.Put({0x49, 0x8B, 0x4A, 8, 0x49, 0x8B, 0x52, 16, 0x49, 0x8B, 0x5A, 24, 0x49, 0x8B, 0x6A, 32, 0x49, 0x8B, 0x72, 40, 0x49, 0x8B, 0x7A, 48});
        b.Put({0x4D, 0x8B, 0x62, 56, 0x4D, 0x8B, 0x6A, 64, 0x4D, 0x8B, 0x72, 72, 0x4D, 0x8B, 0x7A, 80, 0x49, 0x8B, 0x02, 0x41, 0xFF, 0xE3});
        std::memcpy(code, b.data(), b.size());
    }
    return reinterpret_cast<int(__fastcall*)(const Regs*, const void*)>(code)(&in, place);
}

/// The places that only lack something: with it there they go on, and without it they leave by the way of the game, and it is counted.
static void EachPlace(Image& m) {
    alignas(16) static uint8_t full[0x2000], none[0x2000];
    const auto word = [](void* at, uint64_t v) { std::memcpy(at, &v, 8); };
    const auto ptr = [](const void* p) { return reinterpret_cast<uint64_t>(p); };
    for (const size_t at : {0x18, 0x20, 0x68, 0x148, 0x780, 0x1180}) word(full + at, ptr(full));
    word(full, ptr(full));
    full[0x128] = none[0x128] = 4;
    const float number = 2.5f;
    std::memcpy(full + 0x40, &number, 4);
    guards::State& s = guards::Now();
    const auto place = [&](uint32_t at) {
        for (size_t i = 0; i < std::size(guards::kPlaces); ++i) if (guards::kPlaces[i].at == at) return i;
        return size_t{0};
    };
    size_t asked = 0;
    /// Three ways in: with it there, without it, and (if it says so) one that is neither counted nor there.
    const auto ask = [&](uint32_t at, const Regs& there, const Regs& gone, const char* what, auto&& more) {
        const size_t i = place(at);
        const guards::Place& p = guards::kPlaces[i];
        const uint32_t on = p.on != 0 ? p.on : p.at + p.code.size;
        Lands(m.base + p.away, 2);
        if (on != p.away) Lands(m.base + on, 1);
        const uint64_t before = s.at[i];
        bool ok = Enter(m.base + at, there) == (on != p.away ? 1 : 2) && s.at[i] == before;
        ok = ok && more(g_out, false);
        ok = Enter(m.base + at, gone) == 2 && s.at[i] == before + 1 && ok;
        ok = more(g_out, true) && ok;
        Check(ok, what);
        ++asked;
    };
    const auto any = [](const Regs&, bool) { return true; };
    const auto with = [](uint64_t Regs::*r, uint64_t v) { Regs x; x.*r = v; return x; };

    ask(0x0506E0A0, with(&Regs::rcx, ptr(full)), with(&Regs::rcx, ptr(none)), "a part without a body does not place it", [](const Regs& r, bool gone) { return r.stack == g_stack - (gone ? 0 : 0x88); });
    alignas(16) uint8_t moved[16];
    std::memset(moved, 0xFF, sizeof(moved));
    Regs a = with(&Regs::rcx, ptr(full)), b = with(&Regs::rcx, ptr(none));
    a.rdx = b.rdx = ptr(moved);
    ask(0x05CAE950, a, b, "and has not moved, which is written", [&](const Regs&, bool gone) { return moved[0] == (gone ? 0 : 0xFF) && moved[15] == (gone ? 0 : 0xFF); });
    ask(0x04FE1A18, with(&Regs::r14, ptr(full)), {}, "a vehicle without its record", any);
    a = with(&Regs::rcx, ptr(full)), b = with(&Regs::rcx, ptr(none));
    a.r15 = b.r15 = 2;
    ask(0x05219680, a, b, "a part of a model without a list", [](const Regs& r, bool gone) { return r.xmm0 == 0 && (gone || r.rax == 0x360); });
    uint32_t two = 0;
    std::memcpy(&two, &number, 4);
    ask(0x04E3FA80, with(&Regs::rcx, ptr(full)), with(&Regs::rcx, ptr(none)), "a number of a person that is not whole", [&](const Regs& r, bool gone) { return r.xmm0 == (gone ? 0 : two); });
    ask(0x04E3FA80, with(&Regs::rcx, ptr(full)), {}, "and of nobody", [&](const Regs& r, bool gone) { return r.xmm0 == (gone ? 0 : two); });
    --asked;
    for (const uint32_t at : {0x009F24FBu, 0x00A7B72Au})
        for (const uint64_t other : {ptr(none), ptr(m.base + 0x5F40FF8), uint64_t{0}, ~uint64_t{0}})
            ask(at, with(&Regs::rax, ptr(m.base + 0x5F41100)), with(&Regs::rax, other), "what guides the steps has been given back", [](const Regs& r, bool gone) { return gone || r.rdx == 0x342FB499; });
    asked -= 6;
    ask(0x019E3406, with(&Regs::rcx, ptr(full)), with(&Regs::rcx, ptr(none)), "a task of walking without a movement has no copy", [](const Regs& r, bool gone) { return gone ? r.rdi == 0 : r.rax == 4; });
    none[0x128] = 5;
    Check(Enter(m.base + 0x019E3406, with(&Regs::rcx, ptr(none))) == 1, "and the other kinds go on as they did");
    ask(0x0020EAF0, with(&Regs::rdx, ptr(full)), with(&Regs::rdx, ptr(none)), "a task that ends without an owner", any);
    uint8_t owner[0x100];
    std::memset(owner, 0xFF, sizeof(owner));
    ask(0x050E0BD0, with(&Regs::rcx, ptr(owner)), {}, "nor is anything cleared in it", [&](const Regs&, bool) { return owner[0x88] == 0 && owner[0x8F] == 0 && owner[0x87] == 0xFF && owner[0x90] == 0xFF; });
    for (const uint32_t called : {0x0519FAE0u, 0x05022FB0u}) { m.Write(called, {}); Poke(m.base + called, Bytes().Put({0xB0, 0x57, 0xC3})); }
    ask(0x05302125, with(&Regs::rdx, 1), {}, "one that waits is asked about nobody", [](const Regs& r, bool gone) { return gone || (r.rax & 0xFF) == 0x57; });
    ask(0x00F97642, with(&Regs::rax, 5), with(&Regs::rax, 0x1FFFE), "no room for one more", any);
    a = with(&Regs::rsi, ptr(full)), b = with(&Regs::rsi, ptr(none));
    a.rbx = b.rbx = 2;
    ask(0x033AE92A, a, b, "what was under the feet has gone", [](const Regs& r, bool gone) { return r.rbx == (gone ? 0u : 2u); });
    const size_t feet = place(0x033AE92A);
    uint64_t counted = s.at[feet];
    b.rbx = 0;
    Check(Enter(m.base + 0x033AE92A, b) == 2 && s.at[feet] == counted, "and if there was nothing, nothing is counted");
    ask(0x01EC8C33, with(&Regs::rax, ptr(full)), {}, "one of the list has lost its object", [](const Regs& r, bool) { return r.r12 == 0xFFFFFFFF00000000; });
    // It enters with the comparison that the game makes just before.
    uint8_t* walk = m.base + 0x0531DB44;
    Poke(walk, Bytes().Put({0x48, 0x39, 0xC3}));
    const auto step = [&](uint64_t from, uint64_t to, uint64_t now) { word(none + 0x20, from); Regs r = with(&Regs::rsi, ptr(none)); r.rax = to; r.rbx = now; return r; };
    Lands(m.base + 0x0531DB4D, 2);
    Lands(m.base + 0x0531DA72, 1);
    const size_t list = place(0x0531DB47);
    Check(Enter(walk, step(0x1000, 0x1020, 0x1008)) == 1 && Enter(walk, step(0x1000, 0x1020, 0x1018)) == 1 && Enter(walk, step(0x1000, 0x1020, 0x1020)) == 2 && s.at[list] == 0, "a list that stays as long as it was is gone over whole");
    Check(Enter(walk, step(0x1000, 0x1018, 0x1020)) == 2 && Enter(walk, step(0x9000, 0x9020, 0x1008)) == 2 && Enter(walk, step(0x1000, 0x1000, 0x1008)) == 2 && s.at[list] == 3, "one that got shorter, or was moved, ends there");
    ++asked;
    word(none + 0x20, 0);
    a = with(&Regs::rdx, ptr(full)), b = {};
    a.rax = b.rax = 0xFFC20001;
    ask(0x0082143B, a, b, "an object that is no longer in the table", [](const Regs& r, bool gone) { return gone || r.rax == 1; });
    ask(0x0082146A, with(&Regs::rdx, ptr(full)), {}, "nor is a mark left on it", [](const Regs&, bool) { return full[0xEC] == 2; });
    alignas(16) uint8_t ranks[128];
    a = {};
    a.rdi = ptr(ranks); a.rbp = ptr(ranks) + 64 + 0x40; a.r14 = ptr(full); a.r13 = 3;
    full[0x30] = 9;
    b = a; b.r13 = 4;
    ask(0x0388B703, a, b, "more parts than were counted", [](const Regs& r, bool gone) { return gone || r.rdx == 9; });
    ask(0x0519FF33, with(&Regs::stack, ptr(full)), {}, "a list that is not there", [](const Regs& r, bool) { return r.rsi == 99; });
    const uint64_t stops = ptr(m.base + 0x021B9C40);
    ask(0x009B2B00, with(&Regs::rax, ptr(full)), with(&Regs::rax, ptr(&stops)), "what had already been deleted", [](const Regs& r, bool gone) { return gone || r.rdx == 1; });
    full[0x9C] = 7;
    ask(0x00574D9A, with(&Regs::rax, ptr(full)), {}, "a target that went", [](const Regs& r, bool gone) { return gone ? (r.rax & 0xFF) == 1 : r.rcx == 7; });
    ask(0x0435D624, with(&Regs::rcx, ptr(full)), {}, "a point in the body of nobody", [](const Regs& r, bool gone) { return gone || (r.rax & 0xFF) == 0x57; });
    ask(0x00812884, with(&Regs::rsi, ptr(full)), with(&Regs::rsi, ptr(none)), "what an object was joined to", [&](const Regs& r, bool gone) { return r.rcx == (gone ? 0 : ptr(full)); });
    Check(asked + kByHand == std::size(guards::kPlaces), "no place is left without being asked");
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

/// The panels of the game: what it decides for each one, and what reaches the screen.
static void Panels() {
    struct Seen { uint32_t is = 0, decided = 1, usual = 1, number = 0; };
    struct Manager { uint8_t head[0x18]{}; uint32_t applied = 0, none = 0; Seen* all[hud::kNodes]{}; } manager;
    static_assert(offsetof(Manager, all) == 0x20);
    Seen map, cash, bank, weapon, clock;
    manager.all[34] = &map; manager.all[3] = &cash; manager.all[4] = &bank; manager.all[1] = &weapon; manager.all[116] = &clock;
    bank.decided = 8;
    const auto game = [](bool same) {
        Image m;
        m.Write(hud::kDecide, {0x41, 0x56, 0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x28, 0x44, 0x89, 0xC3, 0x48, 0x89, 0xD6, 0x48, 0x89, 0xCF, 0x80, 0xF3, 0x01, static_cast<uint8_t>(same ? 0xE8 : 0xE9)});
        m.Write(hud::kApply, {0x48, 0x89, 0xCA, 0x48, 0x8B, 0x49, 0x20, 0x48, 0x85, 0xC9, 0x83, 0x42, 0x18, 0x01, 0xC3});
        m.Seal();
        return m;
    };
    const Image other = game(false), m = game(true);
    Check(hud::GameHud::Open(Folder(), "9.9.9", reinterpret_cast<uintptr_t>(other.base), 1000).find("another one") != std::string::npos && !hud::GameHud::On(), "panels: in another build they are left alone");
    Check(hud::GameHud::Open(Folder(), "9.9.9", reinterpret_cast<uintptr_t>(m.base), 1000).find("one by one") != std::string::npos && hud::GameHud::On(), "panels: it is put");
    const auto frame = [&](uint32_t decides) { if (decides != 0) map.decided = decides; reinterpret_cast<void(__fastcall*)(Manager*)>(m.base + hud::kApply)(&manager); return map.decided; };
    Check(frame(4) == 4 && manager.applied == 1, "panels: with nothing out, each one is as the game decided");
    hud::Out() = hud::PanelBit(hud::PanelNamed("minimap")) | hud::PanelBit(hud::PanelNamed("money"));
    Check(frame(4) == 2 && cash.decided == 2 && bank.decided == 8 && clock.decided == 2 && weapon.decided == 1 && manager.applied == 2, "panels: the ones that are out are hidden, and no other");
    Check(frame(0) == 2 && frame(1) == 2 && frame(8) == 8, "panels: whatever the game decides later, and what it hides itself stays its own");
    hud::Out() = hud::PanelBit(hud::PanelNamed("money"));
    Check(frame(4) == 4 && clock.decided == 1 && cash.decided == 2, "panels: one comes back without the other");
    hud::Out() = 0;
    Check(frame(0) == 4 && cash.decided == 1 && bank.decided == 8 && manager.applied == 7, "panels: and with nobody wanting them out, all of them");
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
    Check(d.calm && !p.Step(2, false, 6, 8020).calm, "police: and for a while nobody is after them");
    p.Step(0, true, 6, 8024);
    Check(!p.Step(0, true, 6, 8032).release && p.Step(0, true, 6, 10100).release && p.TakeArrest() == 0, "police: if the game insists it is undone again, and it is not another one");
    p.Step(0, false, 6, 10200);
    Check(p.Step(0, true, 6, 60000).release && p.TakeArrest() == 0, "police: without stars there is no arrest to tell");
}

/// Jason or Lucia for a resource: the one of the story, and one answer.
static void Leads() {
    using morph::LeadSwap;
    LeadSwap s;
    Check(!s.Busy() && s.Step(morph::kJasonModel, 1000) == LeadSwap::Now::Nothing, "leads: nobody asked");
    s.Begin(morph::kLuciaModel, 1000);
    Check(s.Busy() && s.Step(morph::kJasonModel, 1016) == LeadSwap::Now::Waiting, "leads: it takes the game a moment");
    Check(s.Step(morph::kLuciaModel, 1500) == LeadSwap::Now::Done && !s.Busy() && s.Step(morph::kLuciaModel, 1516) == LeadSwap::Now::Nothing, "leads: and it is said once");
    s.Begin(morph::kJasonModel, 2000);
    Check(s.Step(morph::kLuciaModel, 9999) == LeadSwap::Now::Waiting && s.Step(morph::kLuciaModel, 10000) == LeadSwap::Now::Late && !s.Busy(), "leads: if the game does not do it, nobody waits for ever");
    Check(morph::IsLeadModel(morph::kJasonModel) && morph::IsLeadModel(morph::kLuciaModel) && !morph::IsLeadModel(0xE35F4C932B2E9C3Full), "leads: who they are");
}

/// The game begins a script: as its function does, with the name in the first value and the number of the script in the answer.
static void Starts() {
    Image m;
    m.Write(story::kStart, {0x56, 0x48, 0x83, 0xEC, 0x30, 0x83, 0x79, 0x10, 0x00, 0x48, 0x8B, 0x41, 0x08, 0x48, 0xC7, 0x00, 41, 0, 0, 0, 0x48, 0x83, 0xC4, 0x30, 0x5E, 0xC3});
    m.Seal();
    const auto begin = [&](uint32_t script, int32_t count = 3) {
        uint64_t values[3]{script, 0, 0}, answer = 7;
        uintptr_t call[3]{reinterpret_cast<uintptr_t>(values), reinterpret_cast<uintptr_t>(&answer), static_cast<uint32_t>(count)};
        reinterpret_cast<void(__fastcall*)(uintptr_t*)>(m.base + story::kStart)(call);
        return answer;
    };
    Check(story::StoryScripts::Open(Folder(), "9.9.9", reinterpret_cast<uintptr_t>(m.base), 1000).find("ask before") != std::string::npos, "story: it is put");
    Check(begin(story::kShopScript) == 41 && begin(0x1234) == 41, "story: with nothing said every script begins");
    story::TheGate().CloseShops(true);
    Check(begin(story::kShopScript) == 0 && begin(story::kCounters[2]) == 0 && begin(0x1234) == 41, "story: with the shops closed they do not begin, and the rest do");
    Check(story::TheGate().Refused() == 2 && story::TheGate().LastRefused() == story::kCounters[2] && story::TheGate().Goes(story::kShopScript) && !story::TheGate().Goes(0x1234), "story: it is known which one was refused, and the one that runs goes");
    Check(begin(story::kShopScript, -1) == 41, "story: when the game only asks which function it is, it is not touched");
    story::TheGate().CloseShops(false);
    Check(begin(story::kShopScript) == 41 && !story::TheGate().Goes(story::kShopScript), "story: open again");
    Tried::OnExit();
}

/// Two doors and a lamp post in the memory of the game, in the square of 32 m that is -46, -20.
/// The camera of a crash, with a game that says in +0x35 what it wants each time.
static void CrashCameras() {
    Image m, other;
    for (Image* i : {&m, &other}) {
        i->Write(crashcam::kAsk, {0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xEC, 0x28, 0x8A, 0x41, 0x35, 0x88, 0x41, 0x34, 0x48, 0x83, 0xC4, 0x28, 0x5B, 0x5D, 0x5F, 0x5E, 0xC3});
        i->Write(crashcam::kChooser, {0x48, 0x8B, 0x05, 0xA1, 0xB2, 0xA4, 0x04, 0xC3});
        i->Write(0x098C1478, {0, 0, 0, 0, 0, 0, 0, 0});
    }
    other.base[crashcam::kChooser + 3] = 0xA2;
    other.Seal();
    m.Seal();
    Check(!crashcam::CrashCamera::Install(other.base) && other.base[crashcam::kAsk] == 0x56, "crash camera: with another build nothing is touched");
    Check(crashcam::CrashCamera::Install(m.base), "crash camera: it is put");

    std::vector<uint8_t> chooser(0x400);
    m.Address(0x098C1478, chooser.data());
    uint32_t crash[16]{crashcam::kCrash}, another[16]{0x12345678};
    struct Camera { const uint32_t* settings; uint8_t rest[0x40]; } camera{crash, {}};
    auto* bytes = reinterpret_cast<uint8_t*>(&camera);
    const auto ask = reinterpret_cast<void(__fastcall*)(void*, uint32_t, uint32_t)>(m.base + crashcam::kAsk);
    const auto wants = [&](uint8_t what) { bytes[0x35] = what; ask(bytes, 0, 1); return bytes[crashcam::kWishes]; };
    crashcam::State& s = crashcam::Now();
    Check(wants(0x19) == 0x19 && s.kept == 0 && s.Told().empty(), "crash camera: without a server it comes in as in the story");
    s.on = true;
    Check(wants(0x19) == 0x10 && s.kept == 1, "crash camera: in a server it does not come in by itself");
    Check(wants(0x11) == 0x11 && s.kept == 1, "crash camera: one that only comes in if somebody asks is left alone");
    chooser[crashcam::kAsked] = crashcam::kButton;
    Check(wants(0x19) == 0x19 && s.kept == 1, "crash camera: nor is it taken from whoever pressed the button");
    chooser[crashcam::kAsked] = 0;
    camera.settings = another;
    Check(wants(0x19) == 0x19 && s.other == 0x12345678, "crash camera: the others come in, and it is known which one");
    const std::string told = s.Told();
    Check(told.find("in 1 frames") != std::string::npos && told.find("12345678") != std::string::npos && s.Told().empty(), "crash camera: the log says it once");
    m.Address(0x098C1478, nullptr);
    camera.settings = crash;
    Check(wants(0x19) == 0x19, "crash camera: while the game has none to choose, nothing is done");
    s.on = false;
}

static void DoorsInMemory() {
    using namespace doors;
    Image m;
    const auto put = [&](uintptr_t at, auto value) { VirtualAlloc(m.base + (at & ~uintptr_t(0xFFF)), 0x2000, MEM_COMMIT, PAGE_READWRITE); std::memcpy(m.base + at, &value, sizeof(value)); };
    m.Write(abi::kRvaScriptMutexLock, {0xC3});
    m.Write(abi::kRvaScriptMutexUnlock, {0xC3});
    m.Seal();
    const auto base = reinterpret_cast<uintptr_t>(m.base);
    static uint8_t things[4][0x110], groups[2][0x110], records[2][0x110], posts[1][0x110];
    static uint32_t used[4], postUsed[1];
    static uint8_t parts[0x38], objects[0x38];
    const auto set = [](uint8_t* at, auto value) { std::memcpy(at, &value, sizeof(value)); };
    const auto place = [&](uint8_t* thing, float x, float y, float z) { set(thing + 0x70, x); set(thing + 0x74, y); set(thing + 0x78, z); set(thing + 0x7C, int16_t(-46)); set(thing + 0x7E, int16_t(-20)); };
    const auto pool = [&](uint8_t* p, void* items, uint32_t slots, uint32_t* marks) { set(p, items); set(p + 8, 0x110u); set(p + 0x0C, slots); set(p + 0x28, marks); set(p + 0x30, kNone); };
    std::memset(groups, 0x80, sizeof(groups));
    const auto door = [&](int n, int group, int slot, uint64_t id, uint32_t part, uint32_t flags, uint16_t ratio) {
        uint8_t* r = records[n];
        set(r, base + kKind); set(r + 0x10, id); set(r + 0x2C, part); set(r + 0x34, flags); set(r + 0xEA, ratio);
        groups[group][slot] = uint8_t(id & 0x7F);
        set(groups[group] + 16 + slot * 16, id);
        set(groups[group] + 24 + slot * 16, r);
    };
    pool(parts, things, 4, used);
    door(0, 0, 3, 0xC1D696D9C00AFCACull, 0x40000u | 1, 0x01000001, 0);
    door(1, 1, 15, 0x2E8CBCD62682752Bull, 0x20000u | 2, 0, 0xB800);
    used[1] = 0x40000u | kNone;
    used[2] = 0x20000u | kNone;
    place(things[1], -15, 1, 4);
    place(things[2], -11, 1, 4);
    put(kList, 2u); put(kList + 8, &groups[0][0]); put(kParts, &parts[0]);
    Door found[8];
    uint32_t all = 0;
    Check(ReadDoors(base, 0, 512, -1480, -639, 4, 30, found, 8, &all) == 2 && all == 2 && found[0].id == 0xC1D696D9C00AFCACull && found[0].x == -1487 && found[0].y == -639 && found[0].Locked() && !found[0].Open() &&
          found[1].ratio == -0.5f && found[1].x == -1483 && !found[1].Locked() && found[1].Open(), "doors: two of them, with where they are, the lock and how open");
    Check(ReadDoors(base, 0, 512, -1490, -639, 4, 5, found, 8, &all) == 1 && ReadDoors(base, 1, 512, -1480, -639, 4, 30, found, 8, &all) == 1, "doors: only the near ones, and the list by parts");
    used[1] = 0x60000u | kNone;
    used[2] = 0x20000u;
    Check(ReadDoors(base, 0, 512, -1480, -639, 4, 30, found, 8, &all) == 0, "doors: one whose place was given to another, or that is not loaded, is none");
    put(kList + 8, uintptr_t(0x10001));
    Check(ReadDoors(base, 0, 512, -1480, -639, 4, 30, found, 8, &all) == -1, "doors: a list that cannot be read does not stop the game");

    pool(objects, posts, 1, postUsed);
    postUsed[0] = kNone;
    posts[0][0x30] = 4;
    set(posts[0] + 0xB0, 2u);
    place(posts[0], 3, 5, 7);
    put(game::detail::kObjectPool, &objects[0]);
    game::ObjectSeen seen[4];
    Check(game::detail::ReadObjects(base, -1470, -636, 7, 5, true, seen, 4, false) == 1 && seen[0].x == -1469 && seen[0].y == -635 && seen[0].z == 7 && seen[0].broken, "objects: a broken one is found where it is, and not inside its square");
    Check(FromHalf(0) == 0 && FromHalf(0x3C00) == 1 && FromHalf(0xBC00) == -1 && FromHalf(0x3800) == 0.5f && std::fabs(FromHalf(0x2E66) - 0.1f) < 1e-3f && FromHalf(0x7E00) == 0, "doors: how open, as the game keeps it");
}

/// What the resources and the other players want of the doors. The invented game does what it is asked at once.
/// The sky goes from one weather to the next at the pace of the server.
static void Weathers() {
    using weather::Blend;
    Blend b;
    uint64_t now = 100000;
    std::optional<Blend::Put> last;
    int puts = 0;
    float most = 0;  // the biggest step
    const auto run = [&](int ms) {
        for (int i = 0; i < ms; i += 20, now += 20)
            if (const auto p = b.Step(now)) {
                if (last && !std::strcmp(last->to, p->to) && !std::strcmp(last->from, p->from)) most = (std::max)(most, std::fabs(p->at - last->at));
                last = p;
                ++puts;
            }
    };
    const auto is = [&](const char* from, const char* to, float at) { return last && !std::strcmp(last->from, from) && !std::strcmp(last->to, to) && std::fabs(last->at - at) < 0.03f; };
    run(1000);
    Check(puts == 0, "weather: without a server there is nothing to put");
    b.Take("clear", "rain", now - 20000, 40000);
    run(20);
    Check(is("clear", "rain", 0.5f), "weather: whoever comes in halfway begins halfway");
    run(10000);
    Check(is("clear", "rain", 0.75f) && most < 0.02f, "weather: and goes on at the pace of the server");
    run(11000);
    const int whole = puts;
    run(5000);
    Check(last->at == 1.0f && puts == whole && !b.Changing(), "weather: at the end it is the whole of it, and it is put once");
    b.Take(nullptr, "rain", 0, 0);
    run(1000);
    Check(puts == whole + 1 && last->at == 1.0f, "weather: each time that the server says it, it is put again, in case somebody changed it");
    b.Take("rain", "clouds", now, 10000);
    run(3000);
    most = 0;
    b.Take("clouds", "fog", now, 10000);
    run(400);
    Check(is("rain", "clouds", 0.4f), "weather: another one is asked for before the end: first this one ends");
    run(3000);
    Check(last && !std::strcmp(last->from, "clouds") && !std::strcmp(last->to, "fog") && last->at < 0.3f, "weather: and then the new one begins");
    run(4000);
    Check(is("clouds", "fog", 0.74f) && most < 0.06f, "weather: which catches up without a jump");
    b.Take("fog", "clouds", now, 10000);
    run(200);
    Check(is("fog", "clouds", 0.26f), "weather: back to the one of before, from where it was");
    b.Take(nullptr, "sunny", 0, 0);
    run(20);
    Check(last && !std::strcmp(last->to, "sunny") && last->at == 1.0f, "weather: one that takes no time is there at once");
}

static void DoorsWanted() {
    using namespace doors;
    struct Play final : Game {
        std::vector<Door> all;
        std::map<uint64_t, uint32_t> own;
        int flags = 0, turns = 0;
        bool stuck = false;  // somebody stands in the way
        Door& Of(uint64_t id) { return *std::find_if(all.begin(), all.end(), [&](const Door& d) { return d.id == id; }); }
        void Flags(uint64_t id, uint32_t select, uint32_t value, uint32_t release) override {
            ++flags;
            Door& d = Of(id);
            d.flags = (d.flags & ~(select | release)) | (value & select) | (own[id] & release);
        }
        void Turn(uint64_t id, float ratio) override { ++turns; if (Door& d = Of(id); !stuck && (d.flags & kStuck) == 0) d.ratio = ratio; }
    } g;
    const auto door = [&](uint64_t id, float x, uint32_t flags, float ratio) { Door d; d.id = id; d.x = x; d.flags = g.own[id] = flags; d.ratio = ratio; g.all.push_back(d); };
    door(1, 1, 0x01000000, 0.8f);
    door(2, 2, 0x01001FC3, 0);
    door(3, 40, 0x01000000, 0);
    Keeper k;
    uint64_t now = 1000;
    std::vector<Move> news;
    const auto run = [&](int steps) { for (int i = 0; i < steps; ++i, now += 250) k.Step(g, g.all, 0, 0, 0, now, news); };
    run(4);
    Check(g.flags == 0 && g.turns == 0 && news.empty() && k.Idle(), "doors: with nothing said they are as the game has them");

    k.Want({{0, 0, 0, 10, true}});
    run(12);
    const int asked = g.flags + g.turns;
    Check(g.Of(1).Locked() && g.Of(1).ratio == 0 && (g.Of(1).flags & kStuck) != 0 && (g.Of(2).flags & kBreaks) == 0 && !g.Of(3).Locked() && k.Held() == 2, "doors: the ones of a building are shut first and then locked, without a way to break in");
    run(20);
    Check(g.flags + g.turns == asked && news.empty(), "doors: once it is so nothing more is asked, and it is nobody's doing");
    g.Of(1).flags = g.own[1];
    run(5);
    Check(g.Of(1).Locked(), "doors: if the game takes the lock off it is put again");
    k.Want({{0, 0, 0, 10, true}, {1, 0, 0, 0.5f, false}});
    run(5);
    Check(!g.Of(1).Locked() && (g.Of(1).flags & kStuck) == 0 && g.Of(2).Locked() && news.empty(), "doors: the last one that speaks of a door is the one that counts");
    k.Want({});
    run(1);
    Check(g.Of(1).flags == g.own[1] && g.Of(2).flags == g.own[2] && k.Idle(), "doors: with nothing said they go back to what they were");

    // Somebody else opens the third one, which is locked in this game.
    g.Of(3).flags = g.own[3] = 0x01000001;
    k.Share({{3, 7, 0.9f, true}}, 5);
    run(10);
    Check(g.Of(3).ratio == 0.9f && !g.Of(3).Locked() && g.turns > 0 && news.empty(), "doors: one that somebody else forced is open here");
    k.Share({}, 5);
    run(12);
    Check(g.Of(3).ratio == 0 && g.Of(3).flags == g.own[3] && k.Idle(), "doors: and when nobody has it open it is shut and locked as it was");

    // And this player the first one.
    news.clear();
    g.Of(1).ratio = 0.7f;
    run(1);
    Check(news.size() == 1 && news[0].door.id == 1 && news[0].door.ratio == 0.7f && !news[0].forced, "doors: one that this player opens is told");
    k.Share({{1, 5, 0.7f, false}}, 5);
    run(13);
    Check(news.size() == 2 && g.Of(1).ratio == 0.7f, "doors: again every three seconds, and its own one is not moved");
    g.Of(1).ratio = 0;
    run(2);
    Check(news.size() == 3 && !news[2].door.Open(), "doors: and when it shuts");
    news.clear();
    k.Share({{1, 7, 0.7f, false}}, 5);
    run(3);
    g.Of(1).ratio = 0;
    run(30);
    Check(news.empty() && g.turns < 40, "doors: one that another has open is not shut by this player, and it is not asked for for ever");
    k.Share({}, 5);
    run(12);
    news.clear();
    g.Of(2).flags = g.own[2] & ~kLock;
    g.Of(2).ratio = -0.6f;
    run(1);
    Check(news.size() == 1 && news[0].forced && news[0].door.id == 2, "doors: one that was locked and is not was forced");
    k.Want({{0, 0, 0, 10, true}, {2, 0, 0, 0.5f, false}});
    g.Of(2).ratio = 0;
    run(12);
    news.clear();
    g.Of(2).ratio = 0.5f;
    run(1);
    Check(news.size() == 1 && !news[0].forced && g.Of(1).Locked(), "doors: the one that this player has the key of is told when it opens");
    k.Share({{1, 7, 1.0f, false}}, 5);
    run(12);
    Check(g.Of(1).ratio == 1 && !g.Of(1).Locked(), "doors: a locked one that somebody with the key has open is open here");
    k.Share({}, 5);
    run(16);
    Check(g.Of(1).ratio == 0 && g.Of(1).Locked() && (g.Of(1).flags & kStuck) != 0, "doors: and then it is shut and locked again");
    g.Of(2).ratio = -0.6f;
    k.Want({{0, 0, 0, 10, true}});
    g.stuck = true;
    run(40);
    Check(g.Of(2).ratio == -0.6f && !g.Of(2).Locked(), "doors: with somebody in the way it waits");
    k.Forget();
    run(1);
    Check(k.Held() == 0, "doors: what was said in a server does not go to the next one");
}

/// A server without missions: when they stop beginning, and what has to go on.
static void Missions() {
    using namespace story;
    constexpr uint32_t kMission = 0x777;
    Gate g;
    g.Look(true, true, 1000);
    Check(g.May(kOpening) && g.May(kMission) && !g.Goes(kOpening), "missions: what the story begins when the player comes in is let");
    g.Look(true, true, 1000 + Gate::kOpeningMs);
    Check(!g.May(kOpening) && g.Goes(kOpening) && g.May(kMission), "missions: the first one of a new game ends as soon as the world is up");
    g.Look(true, true, 1000 + Gate::kSettleMs);
    Check(!g.May(kMission) && !g.Goes(kMission) && g.May(kStory) && g.May(kShopScript) && g.May(kCounters[0]) && g.May(kPhotoMode) && g.Refused() == 2, "missions: then no other begins, and the shops and the photos do");
    g.CloseShops(true);
    Check(!g.May(kShopScript) && g.Goes(kShopScript), "missions: the shops have their own rule");
    g.CloseShops(false);
    g.Look(true, false, 7000);
    Check(g.May(kMission) && g.May(kOpening) && !g.Goes(kOpening), "missions: without another script to work in, they are let again");
    g.Look(true, true, 7100);
    Check(!g.May(kMission), "missions: and not when there is one");
    g.Look(false, true, 7200);
    Check(g.May(kMission) && g.May(kOpening) && !g.Busy(), "missions: outside of a server the story is as always");
    g.Look(true, true, 9000);
    Check(g.May(kMission), "missions: and the next world begins from zero");
}

/// Which scripts have a turn. Each step is a frame of 20 ms.
static void ScriptTurns() {
    using namespace story;
    Turns t;
    uint64_t now = 1000;
    const auto run = [&](int frames, std::initializer_list<std::pair<uint32_t, int>> scripts) {  // number of the script, and every how many frames it has a turn
        for (int f = 0; f < frames; ++f, now += 20) for (const auto& [id, every] : scripts) if (f % every == 0) t.Seen(id, now);
    };
    Check(!t.Steady(now) && !t.Knows(1, 5), "turns: nothing is known yet");
    t.Meet(1, kStory, 5, true);
    t.Meet(2, kOpening, 9, true);
    Check(t.Knows(1, 5) && t.Knows(1, 6), "turns: one that can create people is not looked at again");
    run(120, {{2, 1}, {1, 25}});
    Check(!t.Steady(now), "turns: with the story now and then, the first mission is the one that lends them");
    Check(t.Told() == "5B5EEFFE now and then with tasks, 72E73A29 with tasks" && t.Told().empty(), "turns: and it is told once");
    t.Meet(3, 0x10, 2, false);
    Check(t.Knows(3, 2) && !t.Knows(3, 3), "turns: one that cannot is looked at again when it has more");
    run(120, {{2, 1}, {1, 25}, {3, 1}});
    Check(t.Steady(now), "turns: another one lends the turns and the story what it can create with");
    run(200, {{1, 25}});
    Check(!t.Steady(now), "turns: alone, the story has too few");
    run(120, {{1, 1}});
    Check(t.Steady(now), "turns: and with one in each frame it is enough");
    t.Meet(4, kShopScript, 1, true);
    run(60, {{4, 1}});
    now += Turns::kTasksMs;
    run(120, {{4, 1}});
    Check(!t.Steady(now), "turns: a shop does not count, because it ends when the player goes");
}

/// Which script asked for which system. A system is on while somebody asks for it.
struct FakeSystems final : story::Systems::Game {
    std::set<std::pair<uint32_t, uint32_t>> asked;
    uint32_t turn = 0;
    int switched = 0;
    bool Asked(uint32_t script, uint32_t system) override { return asked.count({script, system}) != 0; }
    bool On(uint32_t system) override { for (const auto& a : asked) if (a.second == system) return true; return false; }
    void Switch(uint32_t system, bool on) override { ++switched; if (on) asked.insert({turn, system}); else asked.erase({turn, system}); }
};
static void WorldSystems() {
    FakeSystems g;
    g.asked = {{1, 50}, {2, 50}, {1, 60}};
    story::Systems s;
    const auto turns = [&](uint64_t now, std::initializer_list<uint32_t> scripts) { for (const uint32_t t : scripts) { g.turn = t; s.Turn(g, t, now); } };
    turns(1000, {1, 2, 3});
    Check(s.Idle() && g.switched == 0, "systems: with no rule nothing is touched");
    s.Want({{50, false}});
    turns(1000, {1});
    Check(g.On(50), "systems: another script still asks for it");
    turns(1016, {1, 2, 3});
    Check(!g.On(50) && g.On(60) && g.switched == 2, "systems: taken from each one in its turn, and the others stay");
    g.asked.insert({2, 50});  // the story turns it on again
    turns(1100, {1, 2, 3});
    Check(g.On(50), "systems: it is not looked at in every frame");
    turns(1600, {1, 2, 3});
    Check(!g.On(50), "systems: but it goes off again");
    s.Want({{50, false}, {70, true}});
    turns(1700, {3, 1, 2});
    Check(g.On(70) && g.asked.count({3, 70}) == 1 && g.asked.count({1, 70}) == 0, "systems: one that nobody asked for is turned on, once");
    s.Want({});
    turns(1800, {1, 2});
    Check(g.asked.count({1, 50}) == 1 && g.asked.count({2, 50}) == 1 && g.On(70) && !s.Idle(), "systems: without the rule each script has what it had");
    turns(1800, {3});
    Check(!g.On(70) && s.Idle(), "systems: and what was turned on goes off");
    s.Want({{60, false}});
    turns(3000, {1});
    s.Want({});
    turns(4000, {2});
    turns(4000 + story::Systems::kGiveBackMs, {2});
    Check(s.Idle(), "systems: a script that ended is not waited for for ever");
}

/// Two things in the first list and one in the second, as the game lays them out.
static void ShopPrices() {
    using namespace shops;
    Coin hat[2]{{kDollars, 45}, {0x99, 3}}, hatMember[1]{{kDollars, 30}}, gun[1]{{kDollars, 900}}, medal[1]{{0x99, 5}};
    Way hatWays[2]{}, gunWays[1]{}, medalWays[1]{};
    hatWays[0].coins = hat; hatWays[0].count = 2;
    hatWays[1].coins = hatMember; hatWays[1].count = 1;
    gunWays[0].coins = gun; gunWays[0].count = 1;
    medalWays[0].coins = medal; medalWays[0].count = 1;
    Thing first[2]{}, second[1]{};
    first[0].item = 10; first[0].ways = hatWays; first[0].count = 2;
    first[1].item = 20; first[1].ways = medalWays; first[1].count = 1;
    second[0].item = 15; second[0].ways = gunWays; second[0].count = 1;
    alignas(8) uint8_t table[0x60]{};
    const auto list = [&](size_t at, Thing* t, uint16_t n) { std::memcpy(table + at, &t, 8); std::memcpy(table + at + 8, &n, 2); };
    list(0x30, first, 2);
    list(0x48, second, 1);
    Check(Prices::Of(table, 10) == 30 && Prices::Of(table, 15) == 900 && Prices::Of(table, 20) == -1 && Prices::Of(table, 99) == -1 && Prices::Of(nullptr, 10) == -1, "prices: the lowest one in money of each thing");
    Check(Prices::Costing(table, 30, 10) == std::vector<uint32_t>{10} && Prices::Costing(table, 31, 10).empty(), "prices: what costs that");
    Prices p;
    p.Step(table, 1000);
    p.Want({{10, 5}, {15, 0}, {20, 7}, {99, 1}});
    p.Step(table, 1000);
    Check(hat[0].much == 5 && hatMember[0].much == 5 && gun[0].much == 0 && hat[1].much == 3 && medal[0].much == 5 && p.Changed() == 3, "prices: every way of paying it with money, and no other coin");
    hat[0].much = 45;  // the game made its table again
    p.Step(table, 1500);
    Check(hat[0].much == 45, "prices: looked at once in a while");
    p.Step(table, 2000);
    Check(hat[0].much == 5, "prices: and written again");
    p.Want({{10, 8}});
    p.Step(table, 2100);
    Check(hat[0].much == 8 && hatMember[0].much == 8 && gun[0].much == 900, "prices: another one, and the one that nobody wants any more as it was");
    hatMember[0].much = 77;  // somebody else
    p.Want({});
    p.Step(table, 2200);
    Check(hat[0].much == 45 && hatMember[0].much == 77 && p.Idle(), "prices: at the end the ones of the game, and what another wrote is left alone");
}

static int g_counted = 0;
static void Count(void*) { ++g_counted; }
static void EatenThings() {
    Image m;
    m.Write(shops::kEaten, {0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x89, 0xCB, 0x48, 0xB8, 0, 0, 0, 0, 0, 0, 0, 0, 0xFF, 0xD0, 0x48, 0x83, 0xC4, 0x20, 0x5B, 0x5F, 0x5E, 0xC3});
    m.Address(shops::kEaten + 12, reinterpret_cast<const void*>(&Count));
    m.Seal();
    const auto eat = [&](uint32_t item, uint32_t kind) { reinterpret_cast<void(__fastcall*)(void*, uint32_t, uint32_t)>(m.base + shops::kEaten)(nullptr, item, kind); };
    Check(shops::Meals::Open(Folder(), "9.9.9", reinterpret_cast<uintptr_t>(m.base), 1000).find("know what the player eats") != std::string::npos, "meals: it is put");
    shops::Eaten e;
    Check(!shops::TheTable().Take(e), "meals: nothing yet");
    eat(77, shops::kFood);
    eat(78, shops::kDrink);
    eat(79, 0);
    Check(g_counted == 3, "meals: the game goes on counting them");
    Check(shops::TheTable().Take(e) && e.item == 77 && std::string(shops::KindName(e.kind)) == "food" && shops::TheTable().Take(e) && e.item == 78 && e.kind == shops::kDrink && !shops::TheTable().Take(e), "meals: each one once, and what is not food or drink, never");
    Tried::OnExit();
}

/// A catalogue and a shop as the game lays them out, in the image of the game.
struct ClothesOfGame {
    struct Given { const char* kind; uint32_t item, parent; uint8_t bodies; std::vector<std::pair<uint32_t, bool>> looks; };  // and whether each look is locked
    std::vector<clothes::Row> rows;
    std::vector<clothes::Thing> things;
    std::deque<std::vector<clothes::Look>> looks;
    std::deque<std::vector<std::array<uint32_t, 2>>> marks;
    std::array<std::array<uint32_t, 4>, 2> lock{{{{5, 0, 0, 0}}, {{clothes::kLockedPart, 0, 0, 0}}}};
    clothes::List list{};
    alignas(8) uint8_t shop[0x70]{};

    void Add(const Given& g, uint32_t category = 0) {
        clothes::Row r{};
        r.item = g.item; r.parent = g.parent; r.category = category != 0 ? category : clothes::HashOf(g.kind);
        std::vector<clothes::Look> all;
        for (const auto& l : g.looks) { clothes::Look k{}; k.name = l.first; if (l.second) { k.parts = reinterpret_cast<uintptr_t>(lock.data()); k.partCount = 2; } all.push_back(k); }
        looks.push_back(std::move(all));
        r.looks = reinterpret_cast<uintptr_t>(looks.back().data());
        r.lookCount = r.room = uint32_t(looks.back().size());
        rows.push_back(r);
        if (g.bodies == 0) return;  // not in the shops
        marks.push_back({{0x1234, 0}});
        if ((g.bodies & 1) != 0) marks.back().push_back({clothes::kForMale, 0});
        if ((g.bodies & 2) != 0) marks.back().push_back({clothes::kForFemale, 0});
        clothes::Thing t{};
        t.item = g.item; t.marks = reinterpret_cast<uintptr_t>(marks.back().data()); t.markCount = uint16_t(marks.back().size());
        things.push_back(t);
    }
    clothes::Tables Ready(uint8_t ready = 1) {
        std::sort(things.begin(), things.end(), [](const auto& a, const auto& b) { return a.item < b.item; });
        list.rows = reinterpret_cast<uintptr_t>(rows.data()); list.count = list.room = uint32_t(rows.size()); list.ready = ready;
        const uintptr_t first = reinterpret_cast<uintptr_t>(things.data());
        const uint16_t n = uint16_t(things.size());
        std::memcpy(shop + clothes::kThingsAt, &first, 8);
        std::memcpy(shop + clothes::kThingsAt + 8, &n, 2);
        return {reinterpret_cast<uintptr_t>(&list), first, n};
    }
};

static void Clothes() {
    using namespace clothes;
    constexpr uint32_t kDown = HashOf("down");
    ClothesOfGame g;
    g.Add({"pants", 300, 0, 1, {{kDown, false}, {kBase, false}}});
    g.Add({"shorts", 100, 900, 3, {}});                   // it is worn as the one that it comes from
    g.Add({"pants", 900, 0, 0, {{kBase, false}, {77, true}}});
    g.Add({"jackets", 200, 0, 2, {{kBase, true}}});       // the story has not given it
    g.Add({"jackets", 210, 0, 2, {{kBase, false}}});
    g.Add({"altpants", 310, 0, 1, {{kBase, false}}});
    g.Add({"rings", 400, 0, 3, {{kBase, false}}});
    g.Add({"", 410, 0, 1, {{kBase, false}}}, 0x0BADCA7E);
    g.Add({"hats", 500, 0, 0, {{kBase, false}}});         // nobody sells it
    g.Add({"hats", 510, 0, 1, {{kBase, false}}});
    const Tables t = g.Ready();
    Walk w;
    w.leastRows = 5; w.leastPieces = 3;
    int steps = 0;
    while (!w.Step(t, 1e-9) && ++steps < 100) {}
    Found& f = w.Result();
    Check(w.Now() == Walk::State::Done && steps >= 3 && f.frames == steps + 1, "clothes: read a little each time");
    Check(f.pieces.size() == 4 && f.pieces[0].item == 100 && f.pieces[1].item == 210 && f.pieces[2].item == 300 && f.pieces[3].item == 510, "clothes: the ones of the shops, by their hash");
    Check(f.pieces[0].looks == std::vector<uint32_t>{kBase} && f.pieces[2].looks == std::vector<uint32_t>({kBase, kDown}) && f.pieces[0].bodies == 3 && f.pieces[2].bodies == 1, "clothes: how each one is worn, the usual way first, without what is locked");
    Check(f.locked == 1 && f.rows == 10 && f.families == 1 && f.homeless.size() == 3 && f.homeless[HashOf("rings")] == 1 && f.homeless[0x0BADCA7E] == 1, "clothes: what is left out is counted");
    g.Add({"boots", 950, 0, 0, {}});                      // a model came with its own
    g.Ready();
    Check(w.KindsOf(t, {KeyOf(310, 5), 950, 951}) == std::vector<uint32_t>({HashOf("altpants"), HashOf("boots"), 0}), "clothes: the category of any piece, also of one that came later");

    Wardrobe d;
    d.Fill(f);
    int n = 0, x = 0;
    Check(d.Count(4, kMale) == 3 && d.Count(4, kFemale) == 2 && d.Count(11, kMale) == 0 && d.Count(11, kFemale) == 2 && d.Count(Prop(0), kMale) == 1 && d.Count(3, kMale) == 0, "clothes: how many numbers each place has");
    Check(d.At(4, kMale, 0, 0) == 0ull && d.At(4, kMale, 2, 1) == KeyOf(300, kDown) && d.At(4, kMale, 2, 9) == KeyOf(300, kBase) && !d.At(4, kMale, 3, 0) && d.At(Prop(0), kMale, 0, 0) == KeyOf(510, kBase) && d.At(Prop(0), kMale, -1, 0) == 0ull, "clothes: the piece of a number");
    Check(d.Textures(4, kMale, 2) == 2 && d.Textures(4, kMale, 0) == 1 && d.Textures(4, kMale, 7) == 0 && d.Find(KeyOf(300, kDown), 4, kMale, n, x) && n == 2 && x == 1 && !d.Find(310, 4, kMale, n, x), "clothes: and the number of a piece");
    Chosen own;
    own.Put(4, kMale, 2, 0, KeyOf(777, kBase));
    own.Put(4, kMale | kFemale, 15, 3, 0);
    own.Put(3, kMale, 1, 0, KeyOf(400, kBase));
    d.Choose(own);
    Check(own.Size() == 3 && d.Count(4, kMale) == 16 && d.At(4, kMale, 2, 0) == KeyOf(777, kBase) && d.At(4, kMale, 1, 0) == KeyOf(100, kBase) && d.At(4, kFemale, 15, 3) == 0ull && d.Textures(4, kFemale, 15) == 4 && !d.At(4, kMale, 9, 0), "clothes: what the owner says counts more");
    Check(d.Find(777, 4, kMale, n, x) && n == 2 && d.PlaceOf(400, HashOf("rings"), kMale) == 3 && d.PlaceOf(400, HashOf("rings"), kFemale) == kNowhere, "clothes: and gives a place to what had none");

    // One change for everything that was asked for.
    const uint32_t shirt = HashOf("shirts"), coat = HashOf("coats"), tee = HashOf("tshirts"), pants = HashOf("pants"), hat = HashOf("hats"), dress = HashOf("dress");
    Wardrobe plain;
    const std::vector<uint64_t> worn{1, 2, 3, 4};
    const std::vector<uint32_t> kinds{shirt, pants, hat, 0};
    Change c = Plan(plain, kMale, worn, kinds, {{11, 20}, {4, 21}}, {{20, shirt}, {21, pants}});
    Check(!c.whole && !c.nothing && c.keys.size() == 2, "change: the same kinds, one over another");
    c = Plan(plain, kMale, worn, kinds, {{11, 20}, {Prop(0), 0}}, {{20, coat}});
    Check(c.whole && c.keys == std::vector<uint64_t>({2, 4, 20}) && c.kept.empty(), "change: another kind in that place, and the hat off");
    c = Plan(plain, kMale, worn, kinds, {{11, 0}, {4, 0}}, {});
    Check(c.nothing && c.kept == std::set<size_t>({4, 11}), "change: nobody is left without clothes");
    c = Plan(plain, kMale, {1, 2, 5}, {shirt, pants, tee}, {{11, 0}}, {});
    Check(c.whole && c.keys == std::vector<uint64_t>({2, 5}), "change: a shirt goes off when there is another thing under it");
    c = Plan(plain, kFemale, {6}, {dress}, {{11, 20}}, {{20, shirt}});
    Check(!c.whole && c.keys == std::vector<uint64_t>{20} && c.kept.count(11) == 1, "change: without the dress there would be nothing on the legs");
    c = Plan(plain, kMale, worn, kinds, {{11, KeyOf(1, kBase)}, {4, 2}}, {{KeyOf(1, kBase), shirt}, {2, pants}});
    Check(c.nothing && c.kept.empty(), "change: what is already worn");
    c = Plan(plain, kMale, worn, kinds, {{11, KeyOf(1, kDown)}}, {{KeyOf(1, kDown), shirt}});
    Check(!c.nothing && !c.whole && c.keys == std::vector<uint64_t>{KeyOf(1, kDown)} && c.kept.empty(), "change: the same piece worn in another way");

    // In the game: first its code, then its tables, and a list of our own when one of them is not as it was studied.
    const auto brief = Brief("a reason");
    Wardrobe b;
    b.Fill(brief);
    bool covered = brief.brief && !brief.pieces.empty();
    for (const size_t place : {size_t(1), size_t(4), size_t(6), size_t(8), size_t(9), size_t(11), Prop(0), Prop(1)}) for (const uint8_t body : {uint8_t(kMale), uint8_t(kFemale)}) covered = covered && b.Count(place, body) > 3;
    Check(covered && Told(brief, b)[0].find("because a reason") != std::string::npos, "clothes: the short list has something for every usual place");
    Image m;
    m.Write(0x00065FB0, {0x0F, 0xB6, 0xC1, 0x48, 0x8D, 0x0C, 0x40, 0xC1, 0xE1, 0x04, 0x48, 0x03, 0x0D, 0xFF, 0x06, 0xAF, 0x0A});
    m.Write(0x03E24460, {0x56, 0x57, 0x53, 0x80, 0x79, 0x28, 0x01, 0x0F, 0x85});
    m.Write(0x03E2452C, {0x48, 0x6B, 0xC0, 0x58, 0x48, 0x03, 0x41, 0x10});
    m.Write(0x03E47955, {0x48, 0x63, 0x50, 0x0C, 0x48, 0x85, 0xD2, 0x7E, 0x20, 0x48, 0x8B, 0x48, 0x10, 0x48, 0x69, 0xD2, 0xB8, 0x00, 0x00, 0x00});
    m.Write(0x01AAA8B4, {0x81, 0x78, 0x18, 0x67, 0xC0, 0x25, 0x99});
    m.Write(0x03E49A1C, {0x42, 0x81, 0x3C, 0x09, 0x57, 0xB5, 0xF4, 0x92});
    m.Write(0x03E9F2A9, {0x48, 0x8B, 0x0D, 0xF0, 0x82, 0xD1, 0x06});
    m.Write(0x00B1EDA7, {0x48, 0x85, 0xFF, 0x74, 0x4C, 0x0F, 0xB7, 0x4F, 0x60, 0x48, 0x85, 0xC9, 0x74, 0x43, 0x48, 0x8B, 0x57, 0x58});
    m.Write(0x02F7FD07, {0x81, 0x3C, 0xD1, 0x2E, 0x52, 0x83, 0xBA});
    m.Write(0x02F7FD25, {0x81, 0x3C, 0xD1, 0xAF, 0xC4, 0x7E, 0x20});
    m.Write(kLists, {0, 0, 0, 0, 0, 0, 0, 0});
    m.Write(kThings, {0, 0, 0, 0, 0, 0, 0, 0});
    const uintptr_t base = reinterpret_cast<uintptr_t>(m.base);
    Reader early;
    Check(SameCode(base) && early.Step(base, 1000, true) == nullptr && early.Step(base, 20000, false) == nullptr, "clothes: nothing while the game loads");
    const Found* late = early.Step(base, 22000, false);
    Check(late != nullptr && late->brief && early.Step(base, 23000, true) == late, "clothes: it is not waited for for ever");
    ClothesOfGame big;
    for (uint32_t i = 1; i <= 1500; ++i) big.Add({i % 3 == 0 ? "pants" : i % 3 == 1 ? "shirts" : "hats", i * 1000003u, 0, uint8_t(1 + i % 3), {{kBase, false}}});
    big.Ready();
    m.Address(kLists, &big.list);
    m.Address(kThings, big.shop);
    Reader all, parts;
    const Found* a = all.Step(base, 1000, true);
    const Found* p = nullptr;
    for (uint64_t at = 1000; p == nullptr && at < 200000; at += 16) p = parts.Step(base, at, false);
    Check(a != nullptr && p != nullptr && !a->brief && a->pieces.size() == 1500 && p->pieces.size() == 1500 && a->pieces[7].item == p->pieces[7].item, "clothes: all at once is the same as a little in each frame");
    Check(all.KindsOf({big.rows[3].item}) == std::vector<uint32_t>{HashOf("shirts")}, "clothes: and the category of one");
    big.list.rows = 0x12345;
    Reader broken;
    const Found* bad = broken.Step(base, 1000, true);
    Check(bad != nullptr && bad->brief && bad->why.find("could not be read") != std::string::npos, "clothes: a table that is not there does not take the game with it");
    m.Write(0x00065FB0, {0x0F, 0xB6, 0xC2});
    Reader other;
    const Found* o = other.Step(base, 1000, false);
    Check(o != nullptr && o->brief, "clothes: another version of the game");
}

int main() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);  // what was said stays said if it closes
    SetPriorityClass(GetCurrentProcess(), ABOVE_NORMAL_PRIORITY_CLASS);  // a turn is waited for 100 ms: other programs do not take them away
    Lights();
    CrashCameras();
    Panels();
    Stars();
    Leads();
    Starts();
    Missions();
    ScriptTurns();
    DoorsInMemory();
    DoorsWanted();
    Weathers();
    WorldSystems();
    ShopPrices();
    Clothes();
    EatenThings();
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
    // Switched off, the third one does in its own page what the game did, so what fails there is caught too.
    int32_t away = 0;
    std::memcpy(&away, m.base + 0x024F4FD5 + 1, 4);
    const uint8_t* page = m.base + 0x024F4FD5 + 5 + away;
    Framed(page, page + 128, m.base + kFrames + kPushesRbx * 16);
    guards::State& s = guards::Now();
    bool all = true;
    for (int w = 0; w < guards::kCount; ++w) all = all && s.of[w] > 0 && s.put[w] == s.of[w];
    std::printf("     %s\n", said.c_str());
    Check(all, "all of them are put");
    Trial file;
    file.Open(here + guards::Guards::kFile, "9.9.9");
    Tried::Step(1000 + Tried::kProvedMs);
    const int early = file.Falls();
    Tried::Step(1001 + Tried::kProvedMs);
    Check(said.find(" 0 of") == std::string::npos && early == 1 && file.Falls() == 0, "a minute without falling, and it counts as good");
    {
        Tried later;
        later.Begin(here, L"scarlett_later.trial", "9.9.9", 500000);
        Trial of;
        of.Open(here + L"scarlett_later.trial", "9.9.9");
        Tried::Step(499990);
        Check(of.Falls() == 1, "a clock that goes a little behind proves nothing");
        Trial two;
        two.Open(here + L"scarlett_two.trial", "9.9.9");
        two.Begin();
        two.Begin();
        const bool none = !ForgetIfClosed(here) && two.Falls() == 2;
        FILE* f = nullptr;
        if (_wfopen_s(&f, (here + kClosedFile).c_str(), L"wb") == 0 && f) std::fclose(f);
        Check(none && ForgetIfClosed(here) && two.Falls() == 0 && of.Falls() == 0 && !ForgetIfClosed(here), "closed by the launcher, nothing that was being tried made it fall. It counts once");
    }
    Check(wrong == 0 && s.Times(guards::kPart) == 0, "whoever was inside meanwhile notices nothing, and nothing is counted");

    Check(Ask(link, &alone) == 77 && Ask(kind, &alone) == 55 && Ask(near_, nullptr) == 99, "without what it was joined to, each one takes the way out of the game");
    Check(s.Times(guards::kPart) == 3, "and it is counted");
    struct { uint64_t a[2]{}; const void* owner = nullptr; } record;
    const auto slot = reinterpret_cast<guards::RecordFn>(m.base + guards::kRecord_);
    Check(slot(reinterpret_cast<uintptr_t>(&record), 4) == 0 && s.Times(guards::kRecord) == 1, "a record without owner gives nothing");
    record.owner = &joined;
    Check(slot(reinterpret_cast<uintptr_t>(&record), 4) == 7 && s.Times(guards::kRecord) == 1, "and with one, what it gave");

    const int after = Together(m);
    std::printf("     %d meetings before, %d after; %llu waited, the longest %llu ms\n", met, after, s.Times(guards::kTurns), s.longest.load());
    Check(after == 0 && s.Times(guards::kTurns) > 0 && s.skipped == 0, "the two jobs take turns");
    g_breaks = true;
    const bool fell = Falls(m.base + guards::kTouches);
    g_breaks = false;
    std::thread([&] { Together(m); }).join();
    Check(fell && s.skipped == 0, "one that fails inside gives its turn back");
    const std::string log = s.Told();
    std::printf("     %s\n", log.c_str());
    Check(log.find(" 024F5752 x1") != std::string::npos && log.find(" records x1") != std::string::npos && log.find(" turns x") != std::string::npos && s.Told().empty(), "the log says it once, and where");
    EachPlace(m);
    const auto empty = reinterpret_cast<void(__fastcall*)(const void*)>(m.base + guards::kContacts);
    const void* lists[2]{&m, nullptr};
    const auto lists2 = [&](const void* list) {
        g_met = 0;
        std::vector<std::thread> two;
        for (int t = 0; t < 3; ++t) two.emplace_back([&] { for (int i = 0; i < 60000; ++i) empty(list); });
        for (auto& t : two) t.join();
        return g_met.load();
    };
    Check(lists2(&lists[0]) == 0 && s.skipped == 0, "one list is emptied by one at a time");
    int free = 0;
    for (int i = 0; i < 100 && free == 0; ++i) free = lists2(&lists[1]);
    Check(free > 0, "and nobody waits for one that is already empty");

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
