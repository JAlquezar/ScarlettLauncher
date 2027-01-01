// SPDX-License-Identifier: Apache-2.0
// Two more rows in the pause menu of the game, under Settings: leave the server and close the game. Each one opens a page
// with a single row that does it, so that a stray press does nothing; going back is the same as in any other page.
// They are copies of rows and pages that the menu already has, so they look and are handled like the rest.
// Kept free of the game so that selfcheck_menu.cpp can run it.
#pragma once

#include "MenuLayout.h"
#include "NativeI18n.h"

#include <string>
#include <vector>

namespace scarlett::menu {

/// What the player picked.
enum class Pick : int { None = 0, Leave = 1, Quit = 2 };

struct Row {
    Pick pick = Pick::None;
    std::string title;  // of the row, and of its page
    std::string sure;   // the row that does it
    const char* icon = "";
};

/// The hash of the names of the game: the letters count as small ones.
inline uint32_t NameHash(const char* s) {
    uint32_t h = 0;
    for (; *s; ++s) {
        h += static_cast<uint8_t>(*s >= 'A' && *s <= 'Z' ? *s + 32 : *s);
        h += h << 10;
        h ^= h >> 6;
    }
    h += h << 3;
    h ^= h >> 11;
    return h + (h << 15);
}

constexpr const char* kChannel = "PAUSE_MENU";
constexpr uint32_t kPicked = 0xB841988Cu;  // the first word of the news that a row was chosen

inline const char* EventOf(Pick p) { return p == Pick::Leave ? "SCARLETT_LEAVE" : "SCARLETT_QUIT"; }

/// @param words the first three of the news: its kind, a number, and the name of the event
inline Pick PickOf(uint32_t channel, const uint32_t words[3]) {
    if (channel != NameHash(kChannel) || words[0] != kPicked) return Pick::None;
    for (Pick p : {Pick::Leave, Pick::Quit}) if (words[2] == NameHash(EventOf(p))) return p;
    return Pick::None;
}

/// The words that the player sees. They are UTF-8, as the ones of the game.
inline std::vector<Row> RowsFor(bool online, i18n::Lang lang) {
    using i18n::TrIn;
    std::vector<Row> rows;
    if (online) rows.push_back({Pick::Leave, TrIn(lang, "Disconnect", "Desconectarse"), TrIn(lang, "Yes, leave the server", "S\xC3\xAD, salir del servidor"), "index_personal"});
    const char* lost = TrIn(lang, "Yes, close the game (anything not saved is lost)", "S\xC3\xAD, cerrar el juego (se pierde lo que no hayas guardado)");
    rows.push_back({Pick::Quit, TrIn(lang, "Quit game", "Salir del juego"), online ? TrIn(lang, "Yes, close the game", "S\xC3\xAD, cerrar el juego") : lost, "index_quit"});
    return rows;
}

namespace detail {

// Names in the layout of build 1.0.2.1. The page that is copied is the one of the saved games.
constexpr const char* kSettingsRow = "PREFAB_List_Item_Settings";
constexpr const char* kPage = "SS_SaveGame_Index_Open", *kPageBox = "PREFAB_Options_SaveGame_Index", *kPageList = "STACK_Navigation_SaveGame_Index";
constexpr const char* kPageRows[] = {"PREFAB_List_Item_Save", "PREFAB_List_Item_Load", "PREFAB_List_Item_New", "PREFAB_List_Item_Exit"};

inline std::string ShownPath(const std::string& page) { return "@.SCRN_PauseMenu.Children." + page + ".Visible"; }

inline bool Rename(Piece& p, const char* from, const std::string& to) {
    const int at = Named(p, from);
    return at >= 0 && SetText(p, Child(p, at, "Name"), to);
}

/// The words of an element were a key of the texts of the game; now they are the words themselves.
inline bool SetWords(Piece& p, const char* element, const std::string& words) {
    const int at = Named(p, element);
    const int key = Child(p, at, "Text"), own = Child(p, at, "RawText"), text = key >= 0 ? key : own;
    if (text < 0) return false;
    p[text].name = "RawText";
    return SetText(p, text, words);
}

/// A row that does what is said here and nothing of what the copied one did.
inline bool MakeRow(Piece& p, const std::string& name, const std::string& words, const Piece& does) {
    if (!SetText(p, Child(p, 0, "Name"), name) || !SetWords(p, "TXT_Label", words)) return false;
    const int chosen = Named(p, "selectable");
    if (chosen < 0) return false;
    for (const char* old : {"FlowOp", "ScriptEventOp", "SubscreenLink"})
        for (int at = Child(p, chosen, old); at >= 0; at = Child(p, chosen, old)) Erase(p, at);
    Append(p, chosen, does);
    return true;
}

inline bool SetIcon(Piece& p, const std::string& icon) {
    const int off = Child(p, Named(p, "IMG_Icon"), "Texture"), on = Child(p, Named(p, "IMG_Icon_Focused"), "Texture");
    return off >= 0 && on >= 0 && SetText(p, off, icon) && SetText(p, Child(p, Named(p, "IMG_Icon_Focused"), "Texture"), icon + "_focus");
}

inline bool MakePage(Piece& p, const std::string& name, const std::string& title, const Piece& row) {
    if (!SetText(p, Child(p, 0, "Name"), name) || !SetWords(p, "TXT_Header", title) ||
        !Rename(p, kPageBox, "PREFAB_Options_" + name)) return false;
    int put = -1;
    for (const char* old : kPageRows) {
        const int at = Named(p, old, Named(p, kPageList));
        if (at < 0) return false;
        put = put < 0 || at < put ? at : put;
        Erase(p, at);
    }
    Insert(p, put, row);
    return Rename(p, kPageList, "STACK_Navigation_" + name);
}

/// The rule that hides the main list while the copied page is open.
inline int HidingRule(const Piece& p) {
    for (int i = 0; i < static_cast<int>(p.size()); ++i) {
        if (p[i].kind != Mark::Kind::Open || p[i].name != "Path" || TextOf(p, i) != ShownPath(kPage)) continue;
        const int setup = Parent(p, i), rule = Parent(p, setup);
        if (setup >= 0 && rule >= 0 && p[setup].name == "BindingSetup" && p[rule].name == "Item") return rule;
    }
    return -1;
}

inline bool Holds(const uint8_t* data, size_t size, const char* text) {
    const size_t n = std::strlen(text);
    return std::search(data, data + size, text, text + n) != data + size;
}

}  // namespace detail

/// Every layout of every menu goes through the same function. This tells the one of the pause menu.
inline bool IsPauseMenu(const uint8_t* data, size_t size) {
    using namespace detail;
    return data != nullptr && size > 1000 && size < (4u << 20) && std::memcmp(data, kStart, 4) == 0 &&
        Holds(data, size, "SCRN_PauseMenu") && Holds(data, size, kSettingsRow) && Holds(data, size, kPage);
}

/// @returns false, with the reason, when the layout is not the one that we know. Then the menu of the game has to stay as it is.
inline bool AddRows(const uint8_t* data, size_t size, const std::vector<Row>& rows, std::vector<uint8_t>& out, std::string& why) {
    using namespace detail;
    Piece all;
    if (!Read(data, size, all)) { why = "it cannot be read"; return false; }
    const int settings = Named(all, kSettingsRow), page = Named(all, kPage), rule = HidingRule(all);
    const int save = Named(all, kPageRows[0], Named(all, kPageList, page));
    if (settings < 0 || page < 0 || rule < 0 || save < 0) {
        why = settings < 0 ? "no settings row" : page < 0 ? "no page to copy" : rule < 0 ? "no rule that hides the list" : "no row to copy";
        return false;
    }
    Piece newRows, newPages, newRules;
    for (const Row& r : rows) {
        const std::string event = EventOf(r.pick), name = "SS_" + event;
        Piece sure = Copy(all, save), opened = Copy(all, page), row = Copy(all, settings), hides = Copy(all, rule);
        if (!MakeRow(sure, "PREFAB_List_Item_" + event + "_SURE", r.sure, Element("ScriptEventOp", {Element("EventChannel", kChannel), Element("HashParameter", event)}))) { why = "the row to copy has another shape"; return false; }
        if (!MakePage(opened, name, r.title, sure)) { why = "the page to copy has another shape"; return false; }
        if (!MakeRow(row, "PREFAB_List_Item_" + event, r.title, Element("SubscreenLink", name)) || !SetIcon(row, r.icon)) { why = "the settings row has another shape"; return false; }
        SetText(hides, Child(hides, Child(hides, 0, "BindingSetup"), "Path"), ShownPath(name));
        newRows.insert(newRows.end(), row.begin(), row.end());
        newPages.insert(newPages.end(), opened.begin(), opened.end());
        newRules.insert(newRules.end(), hides.begin(), hides.end());
    }
    // From the last place to the first, so that the others do not move.
    std::vector<std::pair<int, const Piece*>> puts{{After(all, settings), &newRows}, {After(all, page), &newPages}, {After(all, rule), &newRules}};
    std::sort(puts.begin(), puts.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    for (const auto& [at, what] : puts) Insert(all, at, *what);
    if (!Write(all, out)) { why = "it needs too many names"; return false; }
    return true;
}

}  // namespace scarlett::menu
