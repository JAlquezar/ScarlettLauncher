// SPDX-License-Identifier: Apache-2.0
// Checks of the rows of the pause menu without the game: the layout here is invented, with the names and the order of the real one.
// Build and run: selfcheck.ps1
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include "PauseMenu.h"
#include "StudioMenu.h"

#include <cstdio>

using namespace scarlett::menu;

static int g_failed = 0;
static void Check(bool ok, const char* what) {
    std::printf("%s %s\n", ok ? "OK  " : "FAIL", what);
    if (!ok) ++g_failed;
}

static Piece Value(const char* name, uint8_t type, std::vector<uint8_t> bytes) {
    Mark m;
    m.kind = Mark::Kind::Value;
    m.name = name;
    m.type = type;
    m.bytes = std::move(bytes);
    return Piece{m};
}

static Piece RowOf(const char* name, const char* key, const char* extra) {
    return Element("Item", {Value("type", 0x60, {'U', 'I'}), Element("Name", name),
        Element("BehaviorSet", {Element("Behaviors", {Element("Item", {Element("Name", "focusable")}),
            Element("Item", {Element("Name", "selectable"), Element("FlowOp", "OPEN"), Element(extra, "OLD"), Value("Alpha", 0x10, {1, 0, 0, 0, 0, 0, 0, 0})})})}),
        Element("Children", {Element("Item", {Element("Name", "IMG_Icon"), Element("Texture", "index_settings")}),
            Element("Item", {Element("Name", "IMG_Icon_Focused"), Element("Texture", "index_settings_focus")}),
            Element("Item", {Element("Name", "TXT_Label"), Element("Text", key)})})});
}

static Piece RuleOf(const char* path) {
    return Element("Item", {Element("MemberPath", {Element("Path", "Visible")}), Element("BindingSetup", {Element("PathType", "PATH_ROOT"), Element("Path", path)})});
}

static const char* const kRows[] = {"PREFAB_List_Item_Save", "PREFAB_List_Item_Load", "PREFAB_List_Item_New", "PREFAB_List_Item_Exit"};

/// @param without leaves out the element with this name
static Piece Layout(const std::string& without = {}) {
    Piece doc = Element("Screen", {Element("Name", "SCRN_PauseMenu"), Value("Shown", 0x20, {}), Value("Where", 0x50, std::vector<uint8_t>(12, 7)),
        Element("LinkRequests", {RuleOf("@.SCRN_PauseMenu.Children.SS_Map.Visible"), RuleOf("@.SCRN_PauseMenu.Children.SS_SaveGame_Index_Open.Visible"), RuleOf("@.other")}),
        Element("Children", {RowOf("PREFAB_List_Item_Map", "PM_MAP", "Nothing"), RowOf("PREFAB_List_Item_Settings", "PM_SETTINGS", "SubscreenLink"),
            RowOf("PREFAB_List_Item_Credits", "PM_CREDITS", "Nothing"),
            Element("Item", {Element("Name", "SS_SaveGame_Index_Open"), Element("Children", {Element("Item", {Element("Name", "PREFAB_Options_SaveGame_Index"),
                Element("Children", {Element("Item", {Element("Name", "TXT_Header"), Element("Text", "PM_GAME")}),
                    Element("Item", {Element("Name", "STACK_Navigation_SaveGame_Index"), Element("Children", {Element("Item", {Element("Name", "SPACE")}),
                        RowOf(kRows[0], "PM_SAVE", "ScriptEventOp"), RowOf(kRows[1], "PM_LOAD", "ScriptEventOp"), RowOf(kRows[2], "PM_NEW", "ScriptEventOp"), RowOf(kRows[3], "PM_EXIT", "ScriptEventOp"),
                        Element("Item", {Element("Name", "AFTER")})})})})})})}),
            Element("Item", {Element("Name", "SS_Last")})})});
    if (!without.empty()) Erase(doc, Named(doc, without.c_str()));
    return doc;
}

static std::vector<uint8_t> Bytes(const Piece& p) { std::vector<uint8_t> b; Write(p, b); return b; }

/// The names of the elements inside one, in order.
static std::vector<std::string> NamesIn(const Piece& p, int at) {
    std::vector<std::string> out;
    const int box = Child(p, at, "Children");
    for (int i = box + 1; box >= 0 && p[i].kind != Mark::Kind::Close; i = After(p, i)) out.push_back(TextOf(p, Child(p, i, "Name")));
    return out;
}

static void Format() {
    // By hand: <A><B>hi</B> n=2 <B/></A>, with B used twice.
    const std::vector<uint8_t> raw{'R', 'B', 'F', '0', 0xFB, 0xFF, 1, 0, 0, 0, 1, 0, 'A', 0, 0, 0, 0, 1, 0, 1, 0, 1, 0, 'B', 0, 0, 0, 0, 0, 0,
        0xFD, 0xFF, 3, 0, 0, 0, 'h', 'i', 0, 0xFF, 0xFF, 2, 0x10, 1, 0, 'n', 2, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0xFF, 0xFF, 0xFF, 0xFF};
    Piece p;
    Check(Read(raw.data(), raw.size(), p) && p.size() == 8, "a document written by hand is read");
    Check(p[0].name == "A" && p[0].bytes[4] == 1 && TextOf(p, Child(p, 0, "B")) == "hi" && p[4].name == "n" && p[4].bytes[0] == 2, "names, counts, texts and values are the right ones");
    Check(Bytes(p) == raw, "without changes it is written as it was, byte by byte");
    bool refused = true;
    for (size_t n = 0; n < raw.size(); ++n) refused = refused && !Read(raw.data(), n, p);
    std::vector<uint8_t> more = raw;
    more.push_back(0);
    Check(refused && !Read(more.data(), more.size(), p) && !Read(nullptr, 100, p), "one that is cut anywhere, or longer, is refused");
    std::vector<uint8_t> noise = raw;
    uint32_t seed = 1;
    for (int i = 0; i < 200000; ++i) {
        noise = raw;
        for (int k = 0; k < 3; ++k) { seed = seed * 1664525u + 1013904223u; noise[8 + (seed >> 8) % (noise.size() - 8)] = static_cast<uint8_t>(seed >> 24); }
        if (Read(noise.data(), noise.size(), p)) Bytes(p);
    }
    Check(true, "with damaged bytes it does not read outside");
    Piece many = Element("A", std::vector<Piece>{});
    for (int i = 0; i < 252; ++i) Append(many, 0, Element(("n" + std::to_string(i)).c_str(), "x"));
    std::vector<uint8_t> out;
    const bool fits = Write(many, out) && Read(out.data(), out.size(), p);
    Append(many, 0, Element("one more", "x"));
    Check(fits && !Write(many, out), "it says so when there are more names than numbers");
}

static void Rows() {
    const std::vector<uint8_t> game = Bytes(Layout());
    Check(IsPauseMenu(game.data(), game.size()), "the pause menu is known by its names");
    const std::vector<uint8_t> other = Bytes(Layout("PREFAB_List_Item_Settings"));
    Check(!IsPauseMenu(other.data(), other.size()) && !IsPauseMenu(nullptr, 0) && !IsPauseMenu(game.data(), 7), "and another menu is not taken for it");

    std::vector<uint8_t> out;
    std::string why;
    Piece p;
    Check(AddRows(game.data(), game.size(), RowsFor(true, scarlett::i18n::Lang::Es), out, why) && Read(out.data(), out.size(), p), "the rows are added");
    const std::vector<std::string> main = NamesIn(p, 0);
    const std::vector<std::string> want{"PREFAB_List_Item_Map", "PREFAB_List_Item_Settings", "PREFAB_List_Item_SCARLETT_LEAVE", "PREFAB_List_Item_SCARLETT_QUIT",
        "PREFAB_List_Item_Credits", "SS_SaveGame_Index_Open", "SS_SCARLETT_LEAVE", "SS_SCARLETT_QUIT", "SS_Last"};
    Check(main == want, "they come right after the settings, and their pages after the one that was copied");

    bool words = true, links = true, icons = true, pages = true, events = true, rules = true;
    for (const Row& r : RowsFor(true, scarlett::i18n::Lang::Es)) {
        const std::string event = EventOf(r.pick), page = "SS_" + event;
        const int row = Named(p, ("PREFAB_List_Item_" + event).c_str()), chosen = Named(p, "selectable", row), label = Named(p, "TXT_Label", row);
        words = words && Child(p, label, "Text") < 0 && TextOf(p, Child(p, label, "RawText")) == r.title;
        links = links && TextOf(p, Child(p, chosen, "SubscreenLink")) == page && Child(p, chosen, "FlowOp") < 0 && p[chosen + 1].name == "Name";
        icons = icons && TextOf(p, Child(p, Named(p, "IMG_Icon_Focused", row), "Texture")) == std::string(r.icon) + "_focus" && TextOf(p, Child(p, Named(p, "IMG_Icon", row), "Texture")) == r.icon;
        const int opened = Named(p, page.c_str()), list = Named(p, ("STACK_Navigation_" + page).c_str(), opened);
        pages = pages && NamesIn(p, list) == std::vector<std::string>{"SPACE", "PREFAB_List_Item_" + event + "_SURE", "AFTER"} &&
            TextOf(p, Child(p, Named(p, "TXT_Header", opened), "RawText")) == r.title && Named(p, ("PREFAB_Options_" + page).c_str(), opened) >= 0;
        const int sure = Named(p, "selectable", list), op = Child(p, sure, "ScriptEventOp");
        const std::string sent = TextOf(p, Child(p, op, "HashParameter")), channel = TextOf(p, Child(p, op, "EventChannel"));
        const uint32_t news[3] = {kPicked, 0, NameHash(sent.c_str())};
        events = events && PickOf(NameHash(channel.c_str()), news) == r.pick && Child(p, sure, "FlowOp") < 0;
        int found = 0;
        for (int i = 0; i < static_cast<int>(p.size()); ++i) if (p[i].kind == Mark::Kind::Open && p[i].name == "Path" && TextOf(p, i) == "@.SCRN_PauseMenu.Children." + page + ".Visible") ++found;
        rules = rules && found == 1;
    }
    Check(words, "each one says its words, and not a key of the game");
    Check(links, "each one opens its own page and does nothing else");
    Check(icons, "each one has its icon, with and without the focus");
    Check(pages, "each page has only the row that does it");
    Check(events, "that row sends what the plugin waits for");
    Check(rules, "and the main list hides while its page is open");

    for (const char* mine : {"PREFAB_List_Item_SCARLETT_LEAVE", "PREFAB_List_Item_SCARLETT_QUIT", "SS_SCARLETT_LEAVE", "SS_SCARLETT_QUIT"}) Erase(p, Named(p, mine));
    for (int i = static_cast<int>(p.size()) - 1; i >= 0; --i)
        if (p[i].kind == Mark::Kind::Open && p[i].name == "Path" && TextOf(p, i).find("SCARLETT") != std::string::npos) Erase(p, Parent(p, Parent(p, i)));
    Check(Bytes(p) == game, "everything else is exactly as the game had it");

    AddRows(game.data(), game.size(), RowsFor(false, scarlett::i18n::Lang::En), out, why);
    Read(out.data(), out.size(), p);
    Check(Named(p, "PREFAB_List_Item_SCARLETT_LEAVE") < 0 && Named(p, "PREFAB_List_Item_SCARLETT_QUIT") >= 0, "outside a server there is nothing to leave");

    bool refused = true;
    for (const char* gone : {"PREFAB_List_Item_Settings", "SS_SaveGame_Index_Open", "PREFAB_Options_SaveGame_Index", "STACK_Navigation_SaveGame_Index", "TXT_Header",
             kRows[0], kRows[1], kRows[2], kRows[3]}) {
        const std::vector<uint8_t> odd = Bytes(Layout(gone));
        why.clear();
        refused = refused && !AddRows(odd.data(), odd.size(), RowsFor(true, scarlett::i18n::Lang::Es), out, why) && !why.empty();
    }
    Check(refused, "a menu with another shape is left alone, and the reason is told");
}

static void News() {
    Check(NameHash("PAUSE_MENU") == 0x01C46AD2u && NameHash("pause_menu") == 0x01C46AD2u, "the names are hashed as the game does");
    const uint32_t leave[3] = {kPicked, 0, NameHash("SCARLETT_LEAVE")}, other[3] = {kPicked, 0, NameHash("EXIT_TO_GAME")}, step[3] = {0xBB5C7348u, 1, NameHash("SCARLETT_LEAVE")};
    Check(PickOf(0x01C46AD2u, leave) == Pick::Leave && PickOf(0x72417E17u, leave) == Pick::None && PickOf(0x01C46AD2u, other) == Pick::None && PickOf(0x01C46AD2u, step) == Pick::None,
        "only our rows, chosen in the pause menu, count");
}

using Fn = uint8_t(__fastcall*)(void*, uint32_t, const uint32_t*);
static Fn g_before = nullptr;
static int g_calls = 0;
static uint8_t __fastcall Ours(void* a, uint32_t b, const uint32_t* c) { ++g_calls; return static_cast<uint8_t>(g_before(a, b, c) + 100); }

static void Hook() {
    const uint8_t first[] = {0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53, 0x48, 0x81, 0xEC, 0x78, 0x01, 0x00, 0x00};
    const uint8_t rest[] = {0x8D, 0x42, 0x01, 0x48, 0x81, 0xC4, 0x78, 0x01, 0x00, 0x00, 0x5B, 0x5D, 0x5F, 0x5E, 0x41, 0x5C, 0x41, 0x5D, 0x41, 0x5E, 0x41, 0x5F, 0xC3};  // returns b + 1
    auto* code = static_cast<uint8_t*>(VirtualAlloc(nullptr, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
    std::memcpy(code, first, sizeof(first));
    std::memcpy(code + sizeof(first), rest, sizeof(rest));
    DWORD old = 0;
    VirtualProtect(code, 4096, PAGE_EXECUTE_READ, &old);
    const Fn call = reinterpret_cast<Fn>(code);
    Check(call(nullptr, 4, nullptr) == 5, "the function of the game before");
    uint8_t wrong[sizeof(first)];
    std::memcpy(wrong, first, sizeof(first));
    wrong[18] = 9;
    static scarlett::hook::InlineHook refused, hook;
    Check(!refused.Install(code, wrong, sizeof(wrong), reinterpret_cast<void*>(&Ours), reinterpret_cast<void**>(&g_before)) && call(nullptr, 4, nullptr) == 5,
        "with other first bytes nothing is touched");
    Check(hook.Install(code, first, sizeof(first), reinterpret_cast<void*>(&Ours), reinterpret_cast<void**>(&g_before)) && call(nullptr, 4, nullptr) == 105 && g_calls == 1,
        "ours is called, and it can call the one of the game");
    // Somebody was there before: the port. Ours is called first, and it calls the other one, which calls the one of the game.
    static Fn g_second = nullptr;
    static int g_order = 0;
    struct Second { static uint8_t __fastcall Run(void* a, uint32_t b, const uint32_t* c) { g_order = g_order * 10 + 2; return static_cast<uint8_t>(g_second(a, b, c) + 1); } };
    static scarlett::hook::InlineHook none, second;
    Check(!none.Install(code, first, sizeof(first), reinterpret_cast<void*>(&Second::Run), reinterpret_cast<void**>(&g_second)) && call(nullptr, 4, nullptr) == 105,
        "with another one there, it is not touched if nobody says so");
    Check(second.Install(code, first, sizeof(first), reinterpret_cast<void*>(&Second::Run), reinterpret_cast<void**>(&g_second), true) && call(nullptr, 4, nullptr) == 106 && g_order == 2 && g_calls == 3,
        "and if it is said, both are called, and the game");
    MEMORY_BASIC_INFORMATION m{};
    VirtualQuery(code, &m, sizeof(m));
    const bool sealed = m.Protect == PAGE_EXECUTE_READ;
    VirtualQuery(reinterpret_cast<void*>(g_before), &m, sizeof(m));
    Check(sealed && m.Protect == PAGE_EXECUTE_READ, "no page stays writable and executable");
}

/// The menu of the studio: whoever is on the roof has it.
static void Studio() {
    scarlett::ui::StudioMenu m;
    bool open = false;
    const auto step = [&](bool studio, bool ready) {
        const scarlett::ui::StudioMenu::Do d = m.Step(studio, ready, open);
        if (d.open) open = true;
        if (d.close) open = false;
        return d;
    };
    Check(!step(false, true).open && !open, "studio: no menu without a studio");
    for (int i = 0; i < 200; ++i) step(true, false);
    Check(!open, "studio: the layer cannot draw yet");
    Check(step(true, true).first && open, "studio: and when it can, the menu is there, however late");
    open = false;  // the window of the game was hidden
    const auto back = step(true, true);
    Check(back.open && !back.first && open, "studio: it comes back where it was");
    open = false;
    m.Left();
    Check(!step(true, true).open, "studio: not when the player left");
    step(false, true);
    step(true, true);
    Check(open && step(false, false).close && !open, "studio: and it ends with the studio, also when nothing is drawn");
    open = true;  // the one of the key, without a studio
    Check(!step(false, true).close && open, "studio: the one of the key is not its own");
}

int main() {
    Format();
    Rows();
    News();
    Hook();
    Studio();
    std::printf("selfcheck_menu: %d failed\n", g_failed);
    return g_failed == 0 ? 0 : 1;
}
