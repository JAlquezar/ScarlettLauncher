// SPDX-License-Identifier: Apache-2.0
// The icons of the phone of the game, build 1.0.2.1. Its script keeps them in a list of objects of its own: here one of ours is made
// like the ones that are there, goes at the end, and leaves. The script moves its objects whenever a new one is made, so an address
// is good only until the next step: everything is looked for again. The game is behind a template, and the checks run an invented one.
//
// That there is such a list, and the numbers of its fields, was learnt from VISE (MIT, github.com/letilav0/VISE), and checked in the
// executable before it was used. See NOTICE.md.
#pragma once

#include <algorithm>
#include <cstdint>
#include <set>
#include <vector>

namespace scarlett::phone {

constexpr uint32_t kHomeName = 0x5AF9E133, kHomeClass = 0x910D6A0F;  // "UiHomeScreenApp"
constexpr uint32_t kBoxClass = 0x3300F2B0, kTileClass = 0x5E564F80;  // the list has boxes, and each box has one icon
constexpr uint32_t kMostRoom = 64;

// Where the things are. The home and the icon, from their first field, which is 8 after the object.
constexpr uint64_t kInputs = 0x40, kLabel = 0x44, kSpoken = 0x48, kNameShown = 0x90, kOpens = 0x98;
constexpr uint64_t kLists[] = {0x28, 0x30};  // the second one was seen with another runner
constexpr uint64_t kListStore = 0x08, kListCount = 0x10, kListChanges = 0x14;
constexpr uint64_t kStoreLength = 0x08, kStoreRoom = 0x0C, kStoreFirst = 0x28;
constexpr uint64_t kBoxTile = 0x08, kBoxWord = 0x10;
constexpr uint64_t kTileId = 0x00, kTileLabel = 0x04, kTileIcon = 0x08, kTileDot = 0x10, kTileOn = 0x11, kTilePulse = 0x12;
constexpr size_t kTileBytes = 0x20;
constexpr uint64_t kClassId = 0x18, kClassFlags = 0x6C;
constexpr uint32_t kNotPlain = 0x405C;  // an object with one of these is not made among the young ones

struct App {
    uint32_t id = 0, label = 0;  // the label is the key of a text
    uint64_t icon = 0;
    bool dot = false;
};

struct List {
    uint64_t field = 0, list = 0, store = 0;
    uint32_t count = 0, changes = 0, length = 0, room = 0;
};

struct Tile {
    uint64_t box = 0, at = 0;  // at: its first field
    uint64_t boxClass = 0, tileClass = 0, word = 0, icon = 0;
    uint32_t id = 0, label = 0;
    uint8_t dot = 0, on = 0;
};

template <class G, class T> bool Get(G& g, uint64_t at, T& value) { return g.Read(at, &value, sizeof(T)); }
template <class G, class T> bool Set(G& g, uint64_t at, T value) { return g.Write(at, &value, sizeof(T)); }

/// The high byte of the first word of an object belongs to the one that cleans the memory.
template <class G> uint32_t ClassOf(G& g, uint64_t object, uint64_t& of) {
    uint32_t id = 0;
    of = 0;
    if (object == 0 || !Get(g, object, of)) return 0;
    of &= 0x00FFFFFFFFFFFFFFull;
    return of != 0 && Get(g, of + kClassId, id) ? id : 0;
}

/// @param index also one that is not in sight yet
template <class G> bool ReadTile(G& g, const List& l, uint32_t index, Tile& t) {
    t = Tile{};
    uint64_t tile = 0;
    if (index >= l.room || !Get(g, l.store + kStoreFirst + index * 8ull, t.box) || ClassOf(g, t.box, t.boxClass) != kBoxClass) return false;
    if (!Get(g, t.box + kBoxTile, tile) || ClassOf(g, tile, t.tileClass) != kTileClass || !Get(g, t.box + kBoxWord, t.word)) return false;
    t.at = tile + 8;
    return Get(g, t.at + kTileId, t.id) && Get(g, t.at + kTileLabel, t.label) && Get(g, t.at + kTileIcon, t.icon) && Get(g, t.at + kTileDot, t.dot) && Get(g, t.at + kTileOn, t.on);
}

/// False when there is no home, when it is empty, or when anything is not what it should be.
template <class G> bool ReadList(G& g, List& l) {
    const uint64_t home = g.Home();
    if (home == 0) return false;
    for (const uint64_t where : kLists) {
        l = List{};
        l.field = home + where;
        Tile first;
        if (Get(g, l.field, l.list) && l.list != 0 && Get(g, l.list + kListStore, l.store) && l.store != 0 && Get(g, l.list + kListCount, l.count) &&
            Get(g, l.list + kListChanges, l.changes) && Get(g, l.store + kStoreLength, l.length) && Get(g, l.store + kStoreRoom, l.room) &&
            l.count != 0 && l.count <= l.length && l.length <= l.room && l.room <= kMostRoom && ReadTile(g, l, 0, first)) return true;
    }
    return false;
}

template <class G> int Find(G& g, const List& l, uint32_t id) {
    Tile t;
    for (uint32_t i = 0; i < l.count; ++i) if (ReadTile(g, l, i, t) && t.id == id) return int(i);
    return -1;
}

/// One of the icons that are there, to make another like it. The last one that has a picture.
template <class G> bool ReadModel(G& g, const List& l, Tile& t, uint8_t bytes[kTileBytes]) {
    for (uint32_t i = l.count; i-- > 0;) {
        uint32_t flags = ~0u;
        if (ReadTile(g, l, i, t) && t.icon != 0 && Get(g, t.boxClass + kClassFlags, flags) && (flags & kNotPlain) == 0 && g.Read(t.at, bytes, kTileBytes)) return true;
    }
    return false;
}

/// One more icon at the end. Until its last step nobody sees it, so when it stops half way the phone goes on as it was.
/// @return where it stopped, or nothing if it is there
template <class G> const char* Append(G& g, const App& app) {
    List l;
    Tile model, mine;
    uint8_t bytes[kTileBytes];
    if (!ReadList(g, l)) return "the list";
    const uint32_t slot = l.count;
    if (slot >= l.room) return "no room";
    const auto again = [&] { return ReadList(g, l) && l.count == slot && slot < l.room; };

    // The box waits in the list, past the end, so that it is found again after the icon is made. If the memory was cleaned in between,
    // the box is not a young one any more, and a young icon must not be written in it by hand: then both are made again.
    bool made = false;
    for (int i = 0; i < 4 && !made; ++i) {
        if (!ReadModel(g, l, model, bytes)) return "the model";
        const uint64_t box = g.New(model.boxClass);
        if (box == 0) return "a new box";
        if (!again() || !g.Put(l.store, slot, box)) return "the place of the box";
        if (!Set(g, l.store + kStoreLength, (std::max)(l.length, slot + 1))) return "the length";
        if (!again() || !ReadModel(g, l, model, bytes)) return "the model again";
        const uint64_t tile = g.New(model.tileClass);
        if (tile == 0) return "a new icon";
        uint64_t now = 0;
        if (!again() || !Get(g, l.store + kStoreFirst + slot * 8ull, now)) return "the list again";
        if (now != box) continue;
        const uint8_t dot = app.dot ? 1 : 0, on = 1, still = 0;
        const uint64_t at = tile + 8;
        if (!g.Write(at, bytes, kTileBytes) || !Set(g, at + kTileId, app.id) || !Set(g, at + kTileLabel, app.label) || !Set(g, at + kTileIcon, app.icon) ||
            !Set(g, at + kTileDot, dot) || !Set(g, at + kTileOn, on) || !Set(g, at + kTilePulse, still)) return "the fields";
        if (!Set(g, box + kBoxTile, tile) || !Set(g, box + kBoxWord, model.word)) return "the box";
        made = true;
    }
    if (!made) return "the memory does not stay still";

    for (const uint64_t field : {kTileId, kTileIcon, kTileDot, kTileLabel})
        if (!again() || !ReadTile(g, l, slot, mine) || !g.Changed(mine.at + field)) return "to tell its fields";
    if (!again() || !ReadTile(g, l, slot, mine) || mine.id != app.id || mine.label != app.label || mine.icon != app.icon) return "to read it back";
    if (!Set(g, l.list + kListCount, slot + 1) || !Set(g, l.list + kListChanges, l.changes + 1)) return "the count";
    return g.Added(l.field) ? nullptr : "to tell the list";
}

/// The ones that come after it move one place. The object of an icon of the game stays with its script.
template <class G> bool Remove(G& g, uint32_t index) {
    List l;
    if (!ReadList(g, l) || index >= l.count || l.count < 2) return false;
    for (uint32_t i = index; i + 1 < l.count; ++i) {
        uint64_t next = 0;
        if (!Get(g, l.store + kStoreFirst + (i + 1) * 8ull, next) || !g.Put(l.store, i, next)) return false;
    }
    // First the count: a place without a box must never be in sight.
    return Set(g, l.list + kListCount, l.count - 1) && Set(g, l.list + kListChanges, l.changes + 1) && g.Put(l.store, l.count - 1, 0) && g.Gone(l.field, index);
}

struct Wish {
    std::vector<App> apps;                // in their order
    std::set<uint32_t> hidden, locked;    // of the game
    bool Has(uint32_t id) const { return std::any_of(apps.begin(), apps.end(), [id](const App& a) { return a.id == id; }); }
};

struct Outcome {
    bool read = false;                    // the list was there
    int added = 0, waiting = 0, hidden = 0, removed = 0;
    uint32_t count = 0, room = 0;         // when it ends
    const char* failed = nullptr;         // the step that did not go well: nothing more should be tried
};

/// @param mine every icon that was ever ours, also the ones that nobody wants any more
/// @param grow only when the script of the phone has just filled its list: no object is made at any other time
template <class G> Outcome Arrange(G& g, const Wish& wish, const std::set<uint32_t>& mine, bool grow) {
    Outcome o;
    List l;
    if (!ReadList(g, l)) return o;
    o.read = true;
    for (uint32_t i = l.count; i-- > 0;) {
        Tile t;
        if (!ReadTile(g, l, i, t)) continue;
        const bool ours = mine.count(t.id) != 0;
        if (ours ? wish.Has(t.id) : wish.hidden.count(t.id) == 0) continue;
        if (l.count < 2) break;           // the last one stays: a phone without icons has nowhere to go
        if (!Remove(g, i) || !ReadList(g, l)) { o.failed = "to take one away"; return o; }
        ++(ours ? o.removed : o.hidden);
    }
    for (const App& app : wish.apps) {
        const int there = Find(g, l, app.id);
        if (there >= 0) {
            Tile t;
            const uint8_t dot = app.dot ? 1 : 0;
            if (ReadTile(g, l, uint32_t(there), t) && t.dot != dot && (!Set(g, t.at + kTileDot, dot) || !g.Changed(t.at + kTileDot))) { o.failed = "its dot"; return o; }
            continue;
        }
        if (!grow || l.count >= l.room) { ++o.waiting; continue; }
        o.failed = Append(g, app);
        if (o.failed != nullptr || !ReadList(g, l)) return o;
        ++o.added;
    }
    o.count = l.count;
    o.room = l.room;
    return o;
}

/// What is written under the icons: the name of the chosen one, and whether the button opens it. The script of the phone knows
/// nothing of our icons, so for them it is written here, and what there was is put back when the player goes on to another.
class Caption {
public:
    static constexpr uint32_t kLockedLabel = 0x29A913F4, kLockedSpoken = 0xFF4552BE;  // what the game says of one that cannot be opened

    struct Chosen {
        uint32_t id = 0, label = 0;
        bool ours = false, locked = false;
        uint8_t on = 1;  // for one of the game: whether it can be opened
    };

    /// @return false if something could not be written
    template <class G> bool Step(G& g, uint64_t home, const Chosen& c) {
        const bool wanted = c.id != 0 && (c.ours || c.locked);
        if (id_ != 0 && (!wanted || c.id != id_) && !PutBack(g, home, c)) return false;
        if (!wanted) return true;
        Four now;
        if (!Read(g, home, now)) return false;
        if (id_ == 0) { was_ = now; id_ = c.id; }
        else {  // what its script wrote meanwhile is what goes back later
            if (now.label != put_.label) was_.label = now.label;
            if (now.spoken != put_.spoken) was_.spoken = now.spoken;
            if (now.shown != put_.shown) was_.shown = now.shown;
            if (now.opens != put_.opens) was_.opens = now.opens;
        }
        put_ = c.locked ? Four{kLockedLabel, kLockedSpoken, 1, 0} : Four{c.label, c.label, 1, 1};
        return Write(g, home, now, put_);
    }
    void Forget() { id_ = 0; }
    /// Whether what is written now is ours.
    bool Holds() const { return id_ != 0; }

private:
    struct Four { uint32_t label = 0, spoken = 0; uint8_t shown = 0, opens = 0; };

    template <class G> static bool Read(G& g, uint64_t home, Four& f) {
        return Get(g, home + kLabel, f.label) && Get(g, home + kSpoken, f.spoken) && Get(g, home + kNameShown, f.shown) && Get(g, home + kOpens, f.opens);
    }
    template <class G, class T> static bool One(G& g, uint64_t at, T now, T to) { return now == to || (Set(g, at, to) && g.Changed(at)); }
    template <class G> static bool Write(G& g, uint64_t home, const Four& now, const Four& to) {
        return One(g, home + kLabel, now.label, to.label) && One(g, home + kSpoken, now.spoken, to.spoken) && One(g, home + kNameShown, now.shown, to.shown) && One(g, home + kOpens, now.opens, to.opens);
    }
    template <class G> bool PutBack(G& g, uint64_t home, const Chosen& next) {
        id_ = 0;
        Four now;
        if (!Read(g, home, now)) return false;
        if (now.label == put_.label) return Write(g, home, now, was_);  // its script has not got to the next one yet
        // It has, and wrote the name. Whether it opens it writes only when it thinks that it changed.
        return next.ours || next.id == 0 || now.opens != put_.opens || One(g, home + kOpens, now.opens, next.on);
    }

    uint32_t id_ = 0;
    Four was_, put_;
};

// ---------------------------------------------------------------- what the player does

constexpr uint32_t kChannel = 0xC44A10D7;  // "CELLPHONE"
constexpr uint32_t kFocus = 0x984750E7, kFocusLost = 0xDA4D50F6, kPicked = 0xB841988C;
constexpr uint32_t kOpenIt = 0xE15DE0A1, kGoBack = 0xDE4D21CB;

/// Follows which icon is chosen. The script of the phone never hears of ours: it would look for them among its own.
class Chooser {
public:
    struct News { bool keep = false; uint32_t tapped = 0; };  // keep: it does not go on to the game

    /// @param listens the phone takes orders. While it moves, it does not
    News Hear(const uint32_t words[3], const Wish& wish, const std::set<uint32_t>& mine, bool listens) {
        const uint32_t kind = words[0], what = words[2];
        News n;
        if (kind == kFocus) {
            chosen_ = what;
            n.keep = mine.count(what) != 0;
        } else if (kind == kFocusLost) {  // it may come after the focus of the next one
            if (chosen_ == what) chosen_ = 0;
            n.keep = mine.count(what) != 0;
        } else if (kind == kPicked && what == kGoBack) {
            chosen_ = 0;
        } else if (kind == kPicked && what == kOpenIt && chosen_ != 0) {
            const bool ours = mine.count(chosen_) != 0;
            n.keep = ours || wish.locked.count(chosen_) != 0;
            if (ours && listens && wish.Has(chosen_)) n.tapped = chosen_;
        }
        return n;
    }
    uint32_t Chosen() const { return chosen_; }
    void Forget() { chosen_ = 0; }

private:
    uint32_t chosen_ = 0;
};

}  // namespace scarlett::phone
