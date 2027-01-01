// SPDX-License-Identifier: Apache-2.0
// Development tool: the gamepads of PlayStation and Switch, with reports written here from the public description of each format,
// and what the game stops hearing of them while something of ours is open. It opens no real gamepad. Build and run: selfcheck.ps1
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include "GamepadInput.h"
#include "PadGame.h"
#include "PadOrders.h"

#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <string>
#include <vector>

using namespace scarlett;
using namespace scarlett::pads;

static int g_failed = 0;
static void Check(bool ok, const char* what) {
    std::printf("%s %s\n", ok ? "OK  " : "FAIL", what);
    if (!ok) ++g_failed;
}

/// A report of zeros with some bytes in their place.
struct Byte { size_t at; uint8_t is; };
static std::vector<uint8_t> Report(size_t length, std::initializer_list<Byte> bytes) {
    std::vector<uint8_t> r(length, 0);
    for (const Byte& b : bytes) r[b.at] = b.is;
    return r;
}
static bool Near(float a, float b) { return std::fabs(a - b) < 0.02f; }
static bool AtRest(const State& s) { return !s.Touched() && Near(s.leftX, 0) && Near(s.leftY, 0) && Near(s.rightX, 0) && Near(s.rightY, 0); }

struct Read {
    bool ok = false;
    State s;
    Read(Kind kind, bool cable, const std::vector<uint8_t>& r, Reach reach = {}) { ok = ReadReport(kind, cable, r.data(), r.size(), reach, s); }
};

static void Kinds() {
    Check(KindOf(0x054C, 0x05C4) == Kind::DualShock4 && KindOf(0x054C, 0x09CC) == Kind::DualShock4 && KindOf(0x054C, 0x0BA0) == Kind::DualShock4, "the two DualShock 4 and its adapter are known");
    Check(KindOf(0x054C, 0x0CE6) == Kind::DualSense && KindOf(0x054C, 0x0DF2) == Kind::DualSense && KindOf(0x057E, 0x2009) == Kind::SwitchPro, "so are the DualSense, its Edge and the one of Switch");
    Check(KindOf(0x054C, 0x0268) == Kind::None && KindOf(0x045E, 0x0B12) == Kind::None && KindOf(0x057E, 0x2006) == Kind::None, "what is not one of them is left alone, also the ones of Xbox");
}

static void DualShock() {
    // By USB: the left stick to the right and up, the cross to the right and down with the button of below, L1, Options and half of R2.
    Read usb(Kind::DualShock4, true, Report(64, {{0, 0x01}, {1, 0xFF}, {2, 0x00}, {3, 0x80}, {4, 0x80}, {5, 0x23}, {6, 0x21}, {7, 0x02}, {9, 0x80}}));
    Check(usb.ok && usb.s.buttons == (kRight | kDown | kA | kL1 | kMenu | kTouch), "a DualShock 4 by USB: each button in its place");
    Check(Near(usb.s.leftX, 1) && Near(usb.s.leftY, 1) && Near(usb.s.rightX, 0) && Near(usb.s.rightTrigger, 0.5f) && Near(usb.s.leftTrigger, 0), "a DualShock 4 by USB: up is positive, and the triggers go little by little");
    Read bt(Kind::DualShock4, false, Report(78, {{0, 0x11}, {1, 0xC0}, {3, 0x80}, {4, 0x80}, {5, 0x80}, {6, 0xFF}, {7, 0x88}, {8, 0x92}, {10, 0xFF}}));
    Check(bt.ok && bt.s.buttons == (kY | kR1 | kView | kR3) && Near(bt.s.rightY, -1) && Near(bt.s.leftTrigger, 1), "the same by Bluetooth, two bytes later");
    Read brief(Kind::DualShock4, false, Report(10, {{0, 0x01}, {1, 0x80}, {2, 0x80}, {3, 0x80}, {4, 0x80}, {5, 0x48}}));
    Check(brief.ok && brief.s.buttons == kB && AtRest(Read(Kind::DualShock4, false, Report(10, {{0, 0x01}, {1, 0x80}, {2, 0x80}, {3, 0x80}, {4, 0x80}, {5, 0x08}})).s), "and the short report, that is what it sends until a program asks for more");
    Read empty(Kind::DualShock4, true, Report(64, {{0, 0x01}, {1, 0xFF}, {5, 0x20}, {31, 0x04}}));
    Check(empty.ok && empty.s.buttons == 0 && empty.s.leftX == 0, "the adapter with its gamepad off says that nobody touches anything");
}

static void Sense() {
    Read usb(Kind::DualSense, true, Report(64, {{0, 0x01}, {1, 0x80}, {2, 0xFF}, {3, 0x80}, {4, 0x80}, {5, 0xFF}, {6, 0x00}, {7, 0x55}, {8, 0x16}, {9, 0x42}, {10, 0x00}}));
    Check(usb.ok && usb.s.buttons == (kLeft | kX | kR1 | kL3) && Near(usb.s.leftY, -1) && Near(usb.s.leftTrigger, 1) && Near(usb.s.rightTrigger, 0), "a DualSense by USB: the triggers go before the buttons");
    Read bt(Kind::DualSense, false, Report(78, {{0, 0x31}, {1, 0x10}, {2, 0x80}, {3, 0x80}, {4, 0x00}, {5, 0x80}, {7, 0x80}, {9, 0x20}, {10, 0x10}, {11, 0x02}}));
    Check(bt.ok && bt.s.buttons == (kUp | kA | kView | kTouch) && Near(bt.s.rightX, -1) && Near(bt.s.rightTrigger, 0.5f), "the same by Bluetooth");
    Read brief(Kind::DualSense, false, Report(78, {{0, 0x01}, {1, 0x80}, {2, 0x80}, {3, 0x80}, {4, 0x80}, {5, 0x28}, {6, 0x20}, {8, 0x40}}));
    Check(brief.ok && brief.s.buttons == (kA | kMenu) && Near(brief.s.leftTrigger, 0.25f), "its short report is the one of the DualShock 4, although Windows gives it as long as the other");
}

static void Nintendo() {
    // Twelve bits for each axis: 2048 is the middle.
    const auto sticks = [](std::vector<uint8_t> r, int lx, int ly, int rx, int ry) {
        const auto put = [&r](size_t at, int x, int y) { r[at] = uint8_t(x & 0xFF); r[at + 1] = uint8_t(x >> 8 | (y & 0x0F) << 4); r[at + 2] = uint8_t(y >> 4); };
        put(6, lx, ly);
        put(9, rx, ry);
        return r;
    };
    Read one(Kind::SwitchPro, false, sticks(Report(49, {{0, 0x30}, {3, 0x84}, {4, 0x02}, {5, 0x42}}), 2048 + 1200, 2048, 2048, 2048 - 1200));
    Check(one.ok && one.s.buttons == (kA | kMenu | kUp | kL1) && Near(one.s.rightTrigger, 1) && Near(one.s.leftTrigger, 0), "a Switch gamepad: the button of below is A for us, and it is the one that has a B on it");
    Check(Near(one.s.leftX, 1) && Near(one.s.leftY, 0) && Near(one.s.rightX, 0) && Near(one.s.rightY, -1), "its sticks, of twelve bits");
    Reach reach;
    State s;
    const auto whole = sticks(Report(64, {{0, 0x30}}), 2048 + 1600, 2048, 2048, 2048), half = sticks(Report(64, {{0, 0x30}}), 2048 + 800, 2048, 2048, 2048);
    Check(ReadReport(Kind::SwitchPro, true, whole.data(), whole.size(), reach, s) && Near(s.leftX, 1) && ReadReport(Kind::SwitchPro, true, half.data(), half.size(), reach, s) && Near(s.leftX, 0.5f), "one that goes further teaches how far it goes");
    Read simple(Kind::SwitchPro, false, Report(12, {{0, 0x3F}, {1, 0x42}, {2, 0x01}, {3, 0x04}, {4, 0xFF}, {5, 0xFF}, {7, 0x80}, {9, 0x80}, {11, 0x80}}));
    Check(simple.ok && simple.s.buttons == (kB | kView | kDown) && Near(simple.s.leftTrigger, 1) && Near(simple.s.leftX, 1) && Near(simple.s.leftY, 0) && Near(simple.s.rightX, 0), "and the simple report, by Bluetooth");
}

static void Broken() {
    State s;
    s.buttons = kY;
    Reach reach;
    const auto tries = [&](Kind kind, bool cable, std::vector<uint8_t> r) { return ReadReport(kind, cable, r.data(), r.size(), reach, s); };
    bool any = tries(Kind::DualSense, true, Report(64, {{0, 0x05}})) || tries(Kind::DualShock4, false, Report(78, {{0, 0x31}})) || tries(Kind::SwitchPro, false, Report(64, {{0, 0x81}})) || tries(Kind::None, true, Report(64, {{0, 0x01}}));
    for (size_t n = 0; n < 10; ++n) for (Kind kind : {Kind::DualShock4, Kind::DualSense, Kind::SwitchPro}) for (int id : {0x01, 0x11, 0x31, 0x30, 0x3F}) {
        std::vector<uint8_t> r(n, 0xFF);
        if (n > 0) r[0] = static_cast<uint8_t>(id);
        any = any || tries(kind, true, r) || tries(kind, false, r);
    }
    Check(!any && s.buttons == kY && !ReadReport(Kind::DualSense, true, nullptr, 64, reach, s), "a report of another kind, or cut, changes nothing");
}

static void Names() {
    Check(std::string(NameOf(Kind::Xbox, kA)) == "A" && std::string(NameOf(Kind::DualSense, kA)) == "\xE2\x9C\x95" && std::string(NameOf(Kind::SwitchPro, kA)) == "B", "each button has the name that is written on it");
    Check(std::string(NameOf(Kind::DualShock4, kView)) == "Share" && std::string(NameOf(Kind::DualSense, kView)) == "Create" && std::string(NameOf(Kind::SwitchPro, kMenu)) == "+" && std::string(NameOf(Kind::None, kL1)) == "LB", "also the small ones, and without a gamepad they are the ones of Xbox");
    bool every = true;
    for (Kind kind : {Kind::None, Kind::Xbox, Kind::DualShock4, Kind::DualSense, Kind::SwitchPro})
        for (uint32_t b : {kUp, kDown, kLeft, kRight, kMenu, kView, kL3, kR3, kL1, kR1, kA, kB, kX, kY, kTouch}) every = every && *NameOf(kind, b) != 0;
    Check(every, "no button is without a name");

    InUse().store(Kind::DualSense);
    Check(input::FormatPadHint(input::ParsePadBindMask("rb_down", 0)) == "R1+\xE2\x86\x93", "several together, as they are on the DualSense");
    InUse().store(Kind::SwitchPro);
    Check(input::FormatPadHint(input::ParsePadBindMask("lb_up", 0)) == "L+\xE2\x86\x91" && input::FormatPadHint(0).empty(), "and on the one of Switch");
    InUse().store(Kind::None);
    Check(input::GamepadReader::MaskOf(kR1 | kDown) == input::ParsePadBindMask("rb_down", 0) && input::GamepadReader::MaskOf(kTouch) == input::ParsePadBindMask("touchpad", 0), "what opens our menus hears them by the same place");
    Check(UseHid(0, 0, false, true) && !UseHid(0, 0, true, false) && !UseHid(5000, 5000, true, true) && UseHid(1000, 5000, true, true) && !UseHid(0, 0, true, true), "with one of each, the one that is being used; and when both move at once, the one that the game hears");
}

static GameState Pressed(uint32_t buttons, float leftX = 0) { GameState s; s.buttons = ToGame(buttons); s.leftX = leftX; return s; }
static State Hand(uint32_t buttons) { State s; s.buttons = buttons; return s; }

static void Filter() {
    Check(ToGame(kA) == 4 && ToGame(kMenu | kView) == 3 && ToGame(kUp | kR3) == 0x2040 && ToGame(kTouch) == 0, "the buttons with the numbers of the game");
    Holds menu, phone, paused, none;
    menu.menu = phone.phone = paused.noPause = true;
    {
        PadFilter f;
        GameState s = Pressed(kA, 1);
        Check(!f.Apply(menu, false, 0, State{}, s) && s.buttons == ToGame(kA) && s.leftX == 1, "without one of these gamepads nothing is touched: the keyboard also goes this way");
    }
    {
        PadFilter f;
        GameState s = Pressed(0, 1);
        f.Apply(none, true, 0, Hand(0), s);
        Check(s.leftX == 1, "without a menu the character walks");
        s = Pressed(kDown, 1);
        f.Apply(menu, true, 0, Hand(kDown), s);
        Check(s.buttons == 0 && s.leftX == 0, "with a menu open nothing arrives");
        s = Pressed(kB);
        f.Apply(menu, true, 0, Hand(kB), s);
        s = Pressed(kB);
        f.Apply(none, true, 0, Hand(kB), s);
        const bool kept = s.buttons == 0;
        s = Pressed(0);
        f.Apply(none, true, 0, Hand(0), s);
        s = Pressed(kB);
        f.Apply(none, true, 0, Hand(kB), s);
        Check(kept && s.buttons == ToGame(kB), "the button that closed the menu is not an order until it is pressed again");
    }
    {
        PadFilter f;
        GameState s = Pressed(kX, 1);
        f.Apply(none, true, 60000, Hand(0), s);
        s = Pressed(kX | kA, 1);
        f.Apply(menu, true, 60000, Hand(0), s);
        Check(s.leftX == 1 && s.buttons == ToGame(kX), "a gamepad left on the table does not take the keyboard away, and what has just been pressed waits to know whose it is");
    }
    {
        PadFilter f;
        GameState s = Pressed(kA | kX, 1);
        f.Apply(phone, true, 0, Hand(kA | kX), s);
        Check(s.buttons == ToGame(kX) && s.leftX == 1, "a page in the phone only takes the cross, A and B: the player walks");
        s = Pressed(kUp | kX, 1);
        f.Apply(phone, true, 0, Hand(kX), s);
        Check(s.buttons == ToGame(kX), "the cross does not arrive either when the game hears it before we do");
        s = Pressed(kUp | kX, 1);
        f.Apply(phone, true, 0, Hand(kX), s);
        Check(s.buttons == ToGame(kUp | kX), "and if nobody presses it in the gamepad, it is of the keyboard");
    }
    {
        PadFilter f;
        GameState s = Pressed(kMenu | kY);
        Check(f.Apply(paused, true, 0, Hand(kMenu | kY), s) && s.buttons == ToGame(kY), "where the game cannot be paused, its button does not arrive, and the player is told");
        s = Pressed(0);
        Check(!f.Apply(paused, true, 0, Hand(0), s), "and only when it is pressed");
    }
}

static int g_asked = 0;
static bool __fastcall Answer(void*, GameState* s) { ++g_asked; *s = GameState{}; s->buttons = 0x24; s->leftX = 0.5f; return true; }

static void Hook() {
    // As long as the image of the game up to that place, with a small function around the same call.
    uint8_t* base = static_cast<uint8_t*>(VirtualAlloc(nullptr, 0x800000, MEM_RESERVE, PAGE_READWRITE));
    const uint32_t from = kAsksPad - 13;
    uint8_t* page = base + (from & ~0xFFFu);
    VirtualAlloc(page, 0x2000, MEM_COMMIT, PAGE_READWRITE);
    const uint8_t code[] = {0x48, 0x83, 0xEC, 0x28, 0x48, 0x8B, 0x01, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0xFF, 0x90, 0xB0, 0, 0, 0, 0x48, 0x83, 0xC4, 0x28, 0xC3};
    std::memcpy(base + from, code, sizeof(code));
    DWORD old = 0;
    VirtualProtect(page, 0x2000, PAGE_EXECUTE_READ, &old);
    void* table[23]{};
    table[22] = reinterpret_cast<void*>(&Answer);
    void** reading = table;
    const auto ask = reinterpret_cast<bool(__fastcall*)(void*, GameState*)>(base + from);
    GameState s;
    Check(ask(&reading, &s) && g_asked == 1, "the invented game asks its gamepad");

    hook::CallHook other;
    const uint8_t wrong[] = {0xFF, 0x90, 0xA8, 0, 0, 0};
    Check(!other.Install(base + kAsksPad, wrong, sizeof(wrong), reinterpret_cast<void*>(&Answer)) && std::memcmp(base + from, code, sizeof(code)) == 0, "with other bytes nothing is written");

    wchar_t folder[MAX_PATH]{};
    GetTempPathW(MAX_PATH, folder);
    const std::wstring directory = std::wstring(folder) + L"scarlett_pads_" + std::to_wstring(GetCurrentProcessId());
    CreateDirectoryW(directory.c_str(), nullptr);
    const std::string said = PadGame::Open(directory, "check", reinterpret_cast<uintptr_t>(base), GetTickCount64());
    MEMORY_BASIC_INFORMATION m{};
    VirtualQuery(base + from, &m, sizeof(m));
    Check(said.rfind("a menu keeps", 0) == 0 && base[kAsksPad] == 0xE8 && base[kAsksPad + 5] == 0x90 && base[kAsksPad - 1] == 0x90 && base[kAsksPad + 6] == 0x48 && m.Protect == PAGE_EXECUTE_READ, "the call goes to ours in one write, and what is around it stays");
    s = GameState{};
    Check(ask(&reading, &s) && g_asked == 2 && s.buttons == 0x24 && s.leftX == 0.5f, "and without one of these gamepads the game receives the same");
    input::detail::g_pageKeys.store(true);
    Check(ask(&reading, &s) && s.buttons == 0x24 && PadGame::Kept() == 0, "also with a page open: that one is of the others");
    input::detail::g_pageKeys.store(false);
    Tried::OnExit();
    Check(RemoveDirectoryW(directory.c_str()) != 0, "the file of the trial goes away when the game closes in order");
}

static void Order() {
    i18n::SetLanguageFromCode("en");
    bool on = true, changed = false;
    std::string said;
    Check(PadOrder("/pad", on, changed, said) && on && !changed && said.find("None of them") != std::string::npos, "/pad says which one is there");
    Check(PadOrder("/pad off", on, changed, said) && !on && changed && said.find("only for the game") != std::string::npos, "/pad off leaves them to the game");
    changed = false;
    Check(PadOrder("/pad off", on, changed, said) && !on && !changed && PadOrder("/pad on", on, changed, said) && on && changed, "and /pad on brings them back");
    Check(!PadOrder("/padlock", on, changed, said) && !PadOrder("hello /pad", on, changed, said), "another line is not for it");
}

/// With what there is in this computer: it has to begin and end in order, with a gamepad or without one. Only when it is asked for
/// with SCARLETT_REAL_PADS=1, because somebody may be playing with them.
static void Alive() {
    if (GetEnvironmentVariableW(L"SCARLETT_REAL_PADS", nullptr, 0) == 0) { std::printf("     the gamepads of this computer were not opened: SCARLETT_REAL_PADS=1 does it\n"); return; }
    PadHid& hid = PadHid::The();
    Check(!hid.On(), "nobody is reading until it is asked for");
    hid.Start();
    hid.Start();
    Sleep(200);
    const ULONGLONG at = GetTickCount64();
    const bool was = hid.On();
    hid.Stop();
    State s;
    uint64_t used = 0;
    Check(was && !hid.On() && GetTickCount64() - at < 1500 && !hid.Newest(GetTickCount64(), s, used), "it begins once, ends at once, and then there is no gamepad");
    hid.Start();
    Check(hid.On(), "and it can begin again");
    hid.Stop();
}

int main() {
    Kinds();
    DualShock();
    Sense();
    Nintendo();
    Broken();
    Names();
    Filter();
    Hook();
    Order();
    Alive();
    std::printf(g_failed == 0 ? "All the checks of the gamepads passed.\n" : "%d failed.\n", g_failed);
    return g_failed == 0 ? 0 : 1;
}
