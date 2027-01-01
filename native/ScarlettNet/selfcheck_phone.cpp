// SPDX-License-Identifier: Apache-2.0
// Checks of the icons of the phone without the game. The memory here is worse than the real one: it moves everything when it wants, and
// what is left behind is rubbish. Build and run: selfcheck.ps1
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <windows.h>

#include "PhoneApps.h"
#include "PhoneGlass.h"

#include <cstdio>
#include <cstring>
#include <list>
#include <map>
#include <memory>
#include <string>

using namespace scarlett::phone;

static int g_failed = 0;
static void Check(bool ok, const std::string& what) {
    std::printf("%s %s\n", ok ? "OK  " : "FAIL", what.c_str());
    if (!ok) ++g_failed;
}

/// The memory of the scripts of the game. An object is its class and its fields.
class Memory {
public:
    struct Class { uint8_t bytes[0x80]{}; std::vector<uint32_t> links; uint32_t size = 0; };
    struct Object { std::unique_ptr<uint8_t[]> at; Class* of = nullptr; bool young = true, told = false; };

    Class home, list, store, box, tile;
    int cleanEvery = 0;                 // the memory is cleaned in every so many objects
    int breaksAt = -1;                  // the step that fails, counted from here
    bool lost = false, wild = false;    // a young object was written by hand in an old one; something touched what is not an object
    std::vector<std::string> told;
    int made = 0;

    Memory(uint32_t icons, uint32_t room, uint64_t where = 0x28) : where_(where) {
        Init(home, kHomeClass, 0xB0, {uint32_t(where + 8)});
        Init(list, 0x1111, 0x20, {uint32_t(kListStore)});
        Init(store, 0x2222, uint32_t(kStoreFirst + kMostRoom * 8), {});
        for (uint32_t i = 0; i < kMostRoom; ++i) store.links.push_back(uint32_t(kStoreFirst + i * 8));
        Init(box, kBoxClass, 0x18, {uint32_t(kBoxTile)});
        Init(tile, kTileClass, 0x28, {});
        root_ = Make(home);
        const uint64_t l = Make(list), s = Make(store);
        Raw(root_ + 8 + where, l);
        Raw(l + kListStore, s);
        Raw(l + kListCount, icons);
        Raw(s + kStoreLength, icons);
        Raw(s + kStoreRoom, room);
        Raw(s + 0x20, reinterpret_cast<uint64_t>(box.bytes));  // the kind of what it has, which the game reads
        Raw(root_ + 8 + kInputs, uint8_t(1));
        for (uint32_t i = 0; i < icons; ++i) {
            const uint64_t b = Make(box), t = Make(tile);
            Raw(t + 8 + kTileId, uint32_t(100 + i));
            Raw(t + 8 + kTileLabel, uint32_t(500 + i));
            Raw(t + 8 + kTileIcon, uint64_t(i == icons - 1 ? 0 : 0xA000 + i));  // the last one has no picture, as it happens
            Raw(t + 8 + kTileOn, uint8_t(1));
            Raw(t + 8 + 0x18, uint64_t(0xC0FFEE));  // a field that is not known here has to be copied
            Raw(b + kBoxTile, t);
            Raw(s + kStoreFirst + i * 8, b);
        }
        Clean();
        made = 0;
    }

    // ---- what the plugin sees
    uint64_t Home() { return closed ? 0 : root_ + 8; }
    bool Read(uint64_t at, void* to, size_t n) {
        const uint8_t* p = Real(at, n);
        if (p == nullptr) return false;
        std::memcpy(to, p, n);
        return true;
    }
    bool Write(uint64_t at, const void* from, size_t n) {
        if (Breaks()) return false;
        uint8_t* p = Real(at, n);
        if (p == nullptr) { wild = true; return false; }
        std::memcpy(p, from, n);
        Object* o = Of(at);
        if (n == 8 && o != nullptr && !o->young && !o->told) {
            uint64_t v = 0;
            std::memcpy(&v, from, 8);
            const auto to = objects_.find(v);
            if (to != objects_.end() && to->second.young) lost = true;
        }
        return true;
    }
    uint64_t New(uint64_t of) {
        if (Breaks()) return 0;
        ++made;
        if (cleanEvery != 0 && made % cleanEvery == 0) Clean();
        for (Class* c : {&box, &tile}) if (reinterpret_cast<uint64_t>(c->bytes) == of) return Make(*c);
        wild = true;
        return 0;
    }
    bool Put(uint64_t array, uint32_t index, uint64_t object) {
        if (Breaks()) return false;
        Object* o = Of(array);
        if (o == nullptr || o->of != &store || index >= kMostRoom || (object != 0 && objects_.count(object) == 0)) { wild = true; return false; }
        o->told = true;
        Raw(array + kStoreFirst + index * 8ull, object);
        return true;
    }
    bool Changed(uint64_t field) { return Tell("changed", field, 0); }
    bool Added(uint64_t field) { return Tell("added", field, 0); }
    bool Gone(uint64_t field, uint32_t index) { return Tell("gone", field, index); }

    // ---- what the checks see
    bool closed = false;
    void Clean() {
        std::map<uint64_t, uint64_t> to;
        std::map<uint64_t, Object> kept;
        std::vector<uint64_t> queue{root_};
        while (!queue.empty()) {
            const uint64_t from = queue.back();
            queue.pop_back();
            if (from == 0 || to.count(from) != 0) continue;
            const auto it = objects_.find(from);
            if (it == objects_.end()) { wild = true; continue; }
            Object copy;
            copy.of = it->second.of;
            copy.young = false;
            copy.at.reset(new uint8_t[copy.of->size]);
            std::memcpy(copy.at.get(), it->second.at.get(), copy.of->size);
            const uint32_t used = copy.of == &store ? *reinterpret_cast<uint32_t*>(copy.at.get() + kStoreLength) : ~0u;
            for (size_t i = 0; i < copy.of->links.size(); ++i) {
                uint64_t& link = *reinterpret_cast<uint64_t*>(copy.at.get() + copy.of->links[i]);
                if (i >= used) link = 0xDDDDDDDDDDDDDDDDull;  // past its length nobody looks after what there is
                else queue.push_back(link);
            }
            to[from] = reinterpret_cast<uint64_t>(copy.at.get());
            const uint64_t key = to[from];
            kept.emplace(key, std::move(copy));
        }
        for (auto& kv : kept) {
            const uint32_t used = kv.second.of == &store ? *reinterpret_cast<uint32_t*>(kv.second.at.get() + kStoreLength) : ~0u;
            for (size_t i = 0; i < kv.second.of->links.size() && i < used; ++i) {
                uint64_t& link = *reinterpret_cast<uint64_t*>(kv.second.at.get() + kv.second.of->links[i]);
                if (link != 0) link = to[link];
            }
        }
        root_ = to[root_];
        for (auto& kv : objects_) std::memset(kv.second.at.get(), 0xDD, kv.second.of->size);
        rubbish_.push_back(std::move(objects_));
        objects_ = std::move(kept);
    }
    std::vector<uint32_t> Shown() {
        std::vector<uint32_t> ids;
        List l;
        Tile t;
        if (ReadList(*this, l)) for (uint32_t i = 0; i < l.count; ++i) ids.push_back(ReadTile(*this, l, i, t) ? t.id : 0);
        return ids;
    }
    Tile At(uint32_t id) { List l; Tile t; if (ReadList(*this, l)) if (const int i = Find(*this, l, id); i >= 0) ReadTile(*this, l, uint32_t(i), t); return t; }
    template <class T> T HomeField(uint64_t where) { T v{}; Read(root_ + 8 + where, &v, sizeof(T)); return v; }
    template <class T> void ByScript(uint64_t where, T v) { Raw(root_ + 8 + where, v); }
    bool Fine() const { return !lost && !wild; }

private:
    static void Init(Class& c, uint32_t id, uint32_t size, std::vector<uint32_t> links) { std::memcpy(c.bytes + kClassId, &id, 4); c.size = size; c.links = std::move(links); }
    uint64_t Make(Class& c) {
        Object o;
        o.of = &c;
        o.at.reset(new uint8_t[c.size]());
        const uint64_t key = reinterpret_cast<uint64_t>(o.at.get());
        const uint64_t head = reinterpret_cast<uint64_t>(c.bytes) | 0x0100000000000000ull;  // the mark of the one that cleans
        std::memcpy(o.at.get(), &head, 8);
        objects_.emplace(key, std::move(o));
        return key;
    }
    template <class T> void Raw(uint64_t at, T v) { std::memcpy(reinterpret_cast<void*>(at), &v, sizeof(v)); }
    Object* Of(uint64_t at) {
        auto it = objects_.upper_bound(at);
        if (it == objects_.begin()) return nullptr;
        --it;
        return at < it->first + it->second.of->size ? &it->second : nullptr;
    }
    uint8_t* Real(uint64_t at, size_t n) {
        if (Object* o = Of(at)) return at + n <= reinterpret_cast<uint64_t>(o->at.get()) + o->of->size ? reinterpret_cast<uint8_t*>(at) : nullptr;
        for (Class* c : {&home, &list, &store, &box, &tile}) {
            const uint64_t b = reinterpret_cast<uint64_t>(c->bytes);
            if (at >= b && at + n <= b + sizeof(c->bytes)) return reinterpret_cast<uint8_t*>(at);
        }
        return nullptr;
    }
    bool Tell(const char* what, uint64_t field, uint32_t index) {
        if (Breaks()) return false;
        if (Of(field) == nullptr) { wild = true; return false; }
        told.push_back(std::string(what) + (std::strcmp(what, "gone") == 0 ? " " + std::to_string(index) : ""));
        return true;
    }
    bool Breaks() { return breaksAt >= 0 && breaksAt-- == 0; }

    std::map<uint64_t, Object> objects_;
    std::list<std::map<uint64_t, Object>> rubbish_;
    uint64_t root_ = 0, where_;
};

using Ids = std::vector<uint32_t>;
static App One(uint32_t id, bool dot = false) { App a; a.id = id; a.label = id + 1000; a.icon = 0xBEEF0000ull + id; a.dot = dot; return a; }
static const std::set<uint32_t> kMine{1, 2, 3, 4};

static void Icons() {
    Memory m(14, 16);
    Wish w;
    w.apps = {One(1), One(2, true), One(3)};
    Outcome o = Arrange(m, w, kMine, true);
    Ids ids = m.Shown();
    Check(o.read && o.failed == nullptr && o.added == 2 && o.waiting == 1 && o.count == 16 && o.room == 16 && ids.size() == 16 && ids[13] == 113 && ids[14] == 1 && ids[15] == 2, "two icons of ours come after the fourteen of the game, and the third one waits: there is no room");
    const Tile t = m.At(2);
    uint64_t rest = 0;
    m.Read(t.at + 0x18, &rest, 8);
    Check(t.label == 1002 && t.icon == 0xBEEF0002ull && t.dot == 1 && t.on == 1 && rest == 0xC0FFEE, "each with its name, its picture and its dot, and the rest like the ones of the game");
    Check(m.told.back() == "added" && std::count(m.told.begin(), m.told.end(), "added") == 2 && m.told.size() == 10, "the game is told of the four fields, and then of the icon");
    m.told.clear();
    m.made = 0;
    o = Arrange(m, w, kMine, true);
    Check(o.added == 0 && o.waiting == 1 && m.told.empty() && m.made == 0, "the second time there is nothing to do");

    w.apps[0].dot = true;
    o = Arrange(m, w, kMine, false);
    Check(m.At(1).dot == 1 && m.told == std::vector<std::string>{"changed"}, "a dot changes while the phone is open");
    w.apps.erase(w.apps.begin());
    o = Arrange(m, w, kMine, false);
    ids = m.Shown();
    Check(o.removed == 1 && ids.size() == 15 && ids[14] == 2 && o.waiting == 1 && o.added == 0 && m.told.back() == "gone 14", "one that nobody wants any more goes away at once, and a new one waits until the phone is taken out again");
    o = Arrange(m, w, kMine, true);
    Check(o.added == 1 && m.Shown().back() == 3 && m.Fine(), "and then it comes");
}

static void Hiding() {
    Memory m(14, 16);
    Wish w;
    w.apps = {One(1), One(2), One(3), One(4)};
    w.hidden = {100, 105, 999};
    Outcome o = Arrange(m, w, kMine, true);
    const Ids ids = m.Shown();
    Check(o.hidden == 2 && o.added == 4 && o.waiting == 0 && ids.size() == 16 && ids[0] == 101 && std::count(ids.begin(), ids.end(), 105u) == 0 && ids[15] == 4, "taking away two of the game makes room for two more of ours");
    w = Wish{};
    for (uint32_t i = 100; i < 120; ++i) w.hidden.insert(i);
    Memory all(14, 16);
    o = Arrange(all, w, kMine, true);
    Check(all.Shown().size() == 1 && o.failed == nullptr && all.Fine(), "the last icon of the game stays");
}

/// Everything that can move, moves: in every object, in one of each two, in one of each three...
static void Moving() {
    for (int every : {1, 2, 3, 4, 5, 7}) {
        Memory m(12, 16);
        m.cleanEvery = every;
        Wish w;
        w.apps = {One(1), One(2), One(3), One(4)};
        w.hidden = {103};
        const Outcome o = Arrange(m, w, kMine, true);
        const Ids ids = m.Shown();
        bool good = m.Fine();
        for (uint32_t id : ids) good = good && id != 0;
        if (every <= 2) Check(o.failed != nullptr && std::string(o.failed) == "the memory does not stay still" && ids.size() == 11 && good, "if the memory moves each time that an icon is made, it gives up and the phone stays as it was");
        else Check(o.failed == nullptr && o.added == 4 && ids.size() == 15 && ids[14] == 4 && good && m.At(4).icon == 0xBEEF0004ull, "the memory moves in one of each " + std::to_string(every) + " objects, and nothing is lost");
        m.Clean();
        Check(m.Shown() == ids && m.Fine(), "  nor when it is cleaned later");
    }
}

/// Whatever step fails, what the player sees is a phone that works.
static void Breaking() {
    bool good = true;
    int steps = 0;
    for (;; ++steps) {
        Memory m(13, 16);
        m.breaksAt = steps;
        Wish w;
        w.apps = {One(1), One(2)};
        w.hidden = {112};
        const Outcome o = Arrange(m, w, kMine, true);
        const bool broke = m.breaksAt < 0;
        m.breaksAt = -1;
        const Ids ids = m.Shown();
        good = good && m.Fine() && !ids.empty() && std::count(ids.begin(), ids.end(), 0u) == 0 && (o.failed != nullptr) == broke;
        if (!broke) break;
    }
    Check(good && steps > 30, "each of its " + std::to_string(steps) + " steps can fail, and there is never an icon without its object");
}

static void Strange() {
    Wish w;
    w.apps = {One(1)};
    Memory other(14, 16, 0x30);
    Check(Arrange(other, w, kMine, true).added == 1 && other.Shown().size() == 15, "the list is found in its other place too");
    Memory closed(14, 16);
    closed.closed = true;
    Check(!Arrange(closed, w, kMine, true).read, "with the phone away nothing is touched");
    Memory full(16, 16);
    Outcome o = Arrange(full, w, kMine, true);
    Check(o.read && o.waiting == 1 && o.failed == nullptr && full.told.empty(), "a full phone stays as it is");
    Memory odd(14, 16);
    const uint32_t another = 0x12345678;
    std::memcpy(odd.tile.bytes + kClassId, &another, 4);
    Check(!Arrange(odd, w, kMine, true).read && odd.told.empty(), "if the icons are of another kind, nothing is touched");
    Memory heavy(14, 16);
    const uint32_t flags = 0x4000;
    std::memcpy(heavy.box.bytes + kClassFlags, &flags, 4);
    o = Arrange(heavy, w, kMine, true);
    Check(o.failed != nullptr && heavy.made == 0, "nor is one made of a kind that needs more care");
}

static void Names() {
    Memory m(14, 16);
    Caption c;
    const auto step = [&](uint32_t id, bool ours, bool locked, uint8_t on = 1) { Caption::Chosen h; h.id = id; h.label = id + 1000; h.ours = ours; h.locked = locked; h.on = on; return c.Step(m, m.Home(), h); };
    const auto script = [&](uint32_t label, uint8_t opens) { m.ByScript(kLabel, label); m.ByScript(kSpoken, label); m.ByScript(kNameShown, uint8_t(1)); m.ByScript(kOpens, opens); };
    const auto is = [&](uint32_t label, uint8_t opens) { return m.HomeField<uint32_t>(kLabel) == label && m.HomeField<uint8_t>(kOpens) == opens; };
    script(500, 0);
    Check(step(100, false, false) && is(500, 0) && m.told.empty(), "caption: the ones of the game are left alone");
    Check(step(1, true, false) && is(1001, 1) && m.told.size() == 3, "caption: one of ours has its name, and the button opens it");
    m.told.clear();
    Check(step(1, true, false) && m.told.empty(), "caption: it is not written again");
    m.ByScript(kNameShown, uint8_t(0));
    Check(step(1, true, false) && m.HomeField<uint8_t>(kNameShown) == 1, "caption: if the game takes it away, it comes back");
    Check(step(2, true, false) && is(1002, 1), "caption: from one of ours to another");
    Check(step(101, false, false) && is(500, 0), "caption: when the player leaves, what there was is back, and the game writes the next one");
    script(501, 1);
    step(1, true, false);
    script(502, 1);
    Check(step(102, false, false) && is(502, 1), "caption: if the game was faster, its name stays");
    script(503, 0);
    step(1, true, false);
    m.ByScript(kLabel, uint32_t(504));  // the game did not write whether it opens: for it nothing had changed
    Check(step(103, false, false, 0) && is(504, 0), "caption: and one that cannot be opened does not open");
    script(505, 1);
    Check(step(105, false, true) && is(Caption::kLockedLabel, 0), "caption: one of the game that the server closes says so");
    script(506, 1);
    m.ByScript(kOpens, uint8_t(0));
    Check(step(106, false, false) && is(506, 1), "caption: and the next one opens");
}

static void Taps() {
    Chooser c;
    Wish w;
    w.apps = {One(1), One(2)};
    w.locked = {105};
    const auto hear = [&](uint32_t kind, uint32_t what, bool listens = true) { const uint32_t words[3] = {kind, 0, what}; return c.Hear(words, w, kMine, listens); };
    Check(!hear(kFocus, 100).keep && !hear(kPicked, kOpenIt).keep, "tap: the ones of the game go on to the game");
    Check(!hear(kFocusLost, 100).keep && hear(kFocus, 1).keep, "tap: the game does not hear of ours");
    Chooser::News n = hear(kPicked, kOpenIt);
    Check(n.keep && n.tapped == 1, "tap: and a tap on it is for its resource");
    n = hear(kPicked, kOpenIt, false);
    Check(n.keep && n.tapped == 0, "tap: not while the phone moves");
    Check(hear(kFocus, 2).keep && hear(kFocusLost, 1).keep && hear(kPicked, kOpenIt).tapped == 2, "tap: the loss of the one before may come late");
    w.apps.pop_back();
    n = hear(kPicked, kOpenIt);
    Check(n.keep && n.tapped == 0, "tap: one that has just left does nothing");
    hear(kFocus, 105);
    n = hear(kPicked, kOpenIt);
    Check(n.keep && n.tapped == 0, "tap: one of the game that is closed does not open");
    hear(kFocus, 1);
    Check(!hear(kPicked, kGoBack).keep && !hear(kPicked, kOpenIt).keep, "tap: going back is for the game, and nothing is chosen then");
}

// ---------------------------------------------------------------- the real plugin over an invented executable

/// Each function has the first bytes of the real one, runs one of here, and leaves the stack as it was.
namespace invented {

static uint8_t* g_image = nullptr;
static std::unique_ptr<Memory> g_memory;
static uint8_t g_link[0x500]{};
static std::vector<uint8_t> g_rows;
static std::vector<uint32_t> g_news;                 // what got to the game
static int g_texts = 0, g_objects = 0;
static const char* g_said = nullptr;

static uintptr_t Base() { return reinterpret_cast<uintptr_t>(g_image); }
static int32_t& Locks() { return *reinterpret_cast<int32_t*>(g_image + scarlett::abi::kRvaScriptEntityMutex + 0x10); }

static void __fastcall Enter(void*) { ++Locks(); }
static void __fastcall New(void** out, uint64_t of) { *out = reinterpret_cast<void*>(g_memory->New(of)); }
static void __fastcall Put(uint64_t array, uint32_t index, uint64_t object) { g_memory->Put(array, index, object); }
static void __fastcall Changed(uint64_t field) { g_memory->Changed(field); }
static void __fastcall Added(uint64_t field) { g_memory->Added(field); }
static void __fastcall Gone(uint64_t field, uint32_t index) { g_memory->Gone(field, index); }
static uint64_t __fastcall Resolve(uint32_t handle) { const uint64_t home = g_memory->Home(); return handle == 0x80000012 && home != 0 ? home - 8 : 0; }
static bool __fastcall Exists(uint32_t key) { return key == 0x5CA27000; }  // the first one that we would take is of the game
static void __fastcall Text(void*) { ++g_texts; }
static void __fastcall Object(void*) { ++g_objects; }
static uint8_t __fastcall News(void*, uint32_t, const uint32_t* words) { g_news.push_back(words[2]); return 1; }

struct GameEntry { const void* const* table; };
static bool __fastcall GameTells(GameEntry*, int, uint8_t* record) { g_said = "Ajustes"; std::memcpy(record + 0x18, &g_said, 8); return true; }
static const void* const kGameTable[2] = {nullptr, reinterpret_cast<const void*>(&GameTells)};
static GameEntry g_entry{kGameTable};
static void* __fastcall FindText(uint64_t* table, uint32_t key, uint8_t, void*) {
    if ((key < 500 || key > 600) && key != 0xCC808DDD) return nullptr;
    *table = 0x77;
    return &g_entry;
}
static uint64_t g_table = 0;
/// As the game does it: the entry is looked for, and its second function leaves the words in a record.
static const char* __fastcall Words(uint64_t* table, uint32_t key, uint8_t exact) {
    void* const e = reinterpret_cast<void*(__fastcall*)(uint64_t*, uint32_t, uint8_t, void*)>(Base() + 0x37580D0)(table, key, exact, nullptr);
    g_table = *table;
    if (e == nullptr) return nullptr;
    uint8_t record[0x20]{};
    const void* const* const t = *static_cast<const void* const* const*>(e);
    if (!reinterpret_cast<bool(__fastcall*)(void*, int, uint8_t*)>(reinterpret_cast<uintptr_t>(t[1]))(e, 0, record)) return nullptr;
    const char* said = nullptr;
    std::memcpy(&said, record + 0x18, 8);
    return said;
}

static uint8_t* Page(uintptr_t rva) {
    uint8_t* const at = g_image + rva;
    VirtualAlloc(reinterpret_cast<void*>(reinterpret_cast<uintptr_t>(at) & ~uintptr_t(0xFFF)), 0x2000, MEM_COMMIT, PAGE_EXECUTE_READWRITE);
    return at;
}
/// @param first the bytes of the real one; @param last how it gives the stack back, or nothing if it goes on somewhere else
template <class F> static void Make(uintptr_t rva, const std::string& first, F* fn, const std::string& last) {
    uint8_t* const at = Page(rva);
    std::string code = first + "\x48\xB8" + std::string(reinterpret_cast<const char*>(&fn), 8) + (last.empty() ? "\xFF\xE0" : "\xFF\xD0") + last;
    std::memcpy(at, code.data(), code.size());
}
template <size_t N> static std::string B(const char (&t)[N]) { return std::string(t, N - 1); }

static void Build() {
    g_image = static_cast<uint8_t*>(VirtualAlloc(nullptr, 0xB000000, MEM_RESERVE, PAGE_NOACCESS));
    const std::string three = B("\x48\x83\xC4\x30\x5B\x5F\x5E\xC3"), one = B("\x48\x83\xC4\x30\x5E\xC3");
    const std::string call = B("\x02\x00\x00\x00\xEB\x01\xC3");  // a call to a function that only returns, and what comes next
    // The lock as Suspect 3.2.1 leaves it: a jump to its own, CC over the rest of what it took, and after that the code of the game.
    Make(0x2000, {}, &Enter, {});
    std::memcpy(Page(0x4B40), "\xE9\xBB\xD4\xFF\xFF\xCC\xCC\xCC\xCC\xCC\xCC\xCC\x8B\x69\x1C\x48\x8B\x19", 18);
    uint8_t* const leave = Page(0x4D9DAB0);
    std::memset(leave, 0xC3, 0x40);
    std::memcpy(leave, "\x48\x8B\x01\xFF\x49\x10\x75\x2A\x49\xB8\x00\x00\x00\x00\xFF\xFF\xFF\xFF", 18);
    Page(scarlett::abi::kRvaScriptEntityMutex);
    Make(0x7CD470, B("\x56\x57\x53\x48\x83\xEC\x30\x48\x8D\x5C\x24\x28\x48\x89\xCE\x48\x89\xD7"), &New, three);
    Make(0x3DFDBB0, B("\x4C\x8B\x49\x20\x48\x89\xC8\x45\x8B\x51\x6C\x41\xF6\xC2\x1C"), &Put, {});
    Make(0x1517F10, B("\x56\x57\x53\x48\x83\xEC\x30\x48\x89\xCE\xE8") + call, &Changed, three);
    Make(0x44D1310, B("\x56\x57\x53\x48\x83\xEC\x60\x48\x8D\x54\x24\x20"), &Added, B("\x48\x83\xC4\x60\x5B\x5F\x5E\xC3"));
    Make(0x5E526E0, B("\x41\x56\x56\x57\x53\x48\x83\xEC\x68\x89\xD6"), &Gone, B("\x48\x83\xC4\x68\x5B\x5F\x5E\x41\x5E\xC3"));
    Make(0x1540FD0, B("\x56\x48\x83\xEC\x30\x85\xC9\x0F\x84\x00\x00\x00\x00"), &Resolve, one);
    Make(0x1CD5270, B("\x56\x57\x53\x48\x83\xEC\x30\x48\x8D\x3D\x00\x00\x00\x00"), &Exists, three);
    Make(0x375D280, B("\x56\x57\x53\x48\x83\xEC\x40\x45\x31\xC9\x31\xF6\xE8") + call, &Words, B("\x48\x83\xC4\x40\x5B\x5F\x5E\xC3"));
    Make(0x37580D0, B("\x41\x57\x41\x56\x41\x55\x41\x54\x56\x57\x55\x53\x48\x83\xEC\x78"), &FindText, B("\x48\x83\xC4\x78\x5B\x5D\x5F\x5E\x41\x5C\x41\x5D\x41\x5E\x41\x5F\xC3"));
    Make(0x44CCEE0, B("\x56\x48\x83\xEC\x30\x83\x79\x10\x00\x48\x89\xCE"), &Object, one);
    Make(0x37589B0, B("\x56\x57\x53\x48\x83\xEC\x30\x83\x79\x10\x00\x48\x89\xCE"), &Text, three);
    Make(0x1B96760, B("\x41\x57\x41\x56\x41\x55\x41\x54\x56\x57\x55\x53\x48\x81\xEC\x78\x01\x00\x00"), &News, B("\x48\x81\xC4\x78\x01\x00\x00\x5B\x5D\x5F\x5E\x41\x5C\x41\x5D\x41\x5E\x41\x5F\xC3"));
    std::memcpy(Page(0x1A1B1D8), "\x8B\x05\x6A\x97\x40\x08\x4C\x8B\x35\x6B\x97\x40\x08", 13);

    // The textures of the scripts: in the first table one of another thing, and in the second one the phone, with a place of its own.
    std::memcpy(Page(0x6C0E90), "\x84\xD2\x74\x23\x8B\x15\x4A\xFD\xF9\x06\x48\x85\xD2\x74\x3D\x48\x8D\x05\x42\xFD\xF9\x06\x39\x08\x74\x34\x48\x05\x90\x00\x00\x00", 32);
    std::memcpy(Page(0x2608BD5), "\xB2\x1D\x41\xB8\x00\x02\x00\x00\x41\xB9\x00\x04\x00\x00", 14);
    Page(kScreenTables[0]);
    Page(kScreenTables[1]);

    // The table of the names, with four groups of sixteen places. All of them are taken, so that it has to look in the next one.
    g_rows.assign(4 * 0x190, 0);
    uint32_t h = kHomeName;
    h = (h ^ h >> 16) * 0x85EBCA6B;
    h = (h ^ h >> 13) * 0xC2B2AE35;
    h ^= h >> 16;
    uint8_t* const next = g_rows.data() + ((h >> 7) + 1 & 3) * 0x190;
    next[5] = uint8_t(h & 0x7F);
    std::memcpy(next + 0x10 + 5 * 0x18, &kHomeName, 4);
    const uint8_t* const link = g_link;
    std::memcpy(next + 0x10 + 5 * 0x18 + 8, &link, 8);
    const uint32_t handle = 0x80000012, groups = 4;
    std::memcpy(g_link + 0x4C0, &handle, 4);
    std::memcpy(g_link + 0x4C8, &kHomeClass, 4);
    const uint8_t* const rows = g_rows.data();
    uint8_t* const table = Page(0x9E24948);
    std::memcpy(table, &groups, 4);
    std::memcpy(table + 8, &rows, 8);
}

struct Row { int32_t number; uint32_t format, width, height; uint8_t place; const uint8_t* texture; };
static void Rows(size_t table, const std::vector<Row>& rows) {
    uint8_t* const at = g_image + kScreenTables[table];
    const uint32_t n = uint32_t(rows.size());
    std::memcpy(at, &n, 4);
    for (size_t i = 0; i < rows.size() && i < 32; ++i) {
        uint8_t* const r = at + 4 + i * kRowBytes;
        std::memcpy(r + kRowNumber, &rows[i].number, 4);
        std::memcpy(r + kRowFormat, &rows[i].format, 4);
        std::memcpy(r + kRowWidth, &rows[i].width, 4);
        std::memcpy(r + kRowHeight, &rows[i].height, 4);
        std::memcpy(r + kRowTexture, &rows[i].texture, 8);
        r[kRowPlace] = rows[i].place;
    }
}

/// What a script does when it calls a function of the game.
static void Script(uintptr_t rva, uint64_t a, uint64_t b = 0, uint64_t c = 0) {
    uint64_t args[4] = {a, b, c, 0}, ret[4]{};
    struct { uint64_t* args; uint64_t* ret; int32_t count; } ctx{args, ret, 3};
    reinterpret_cast<void(__fastcall*)(void*)>(Base() + rva)(&ctx);
}
static uint8_t Tell(uint32_t kind, uint32_t what, uint32_t channel = kChannel) {
    const uint32_t words[6] = {kind, 0, what, 0, 0, 0};
    return reinterpret_cast<uint8_t(__fastcall*)(void*, uint32_t, const uint32_t*)>(Base() + 0x1B96760)(nullptr, channel, words);
}
static std::string Said(uint32_t key) {
    uint64_t table = ~0ull;
    const char* const t = reinterpret_cast<const char*(__fastcall*)(uint64_t*, uint32_t, uint8_t)>(Base() + 0x375D280)(&table, key, 0);
    return t != nullptr ? t : "";
}

static void Run() {
    Build();
    uint8_t& odd = g_image[0x7CD470];
    odd = 0x90;
    const std::string why = PhoneApps::Install(Base());
    Check(why.find("it is another one: 0x007CD470 begins with 90 57 53") == 0 && g_image[0x37589B0] == 0x56 && !PhoneApps::State().ready, "game: with another build nothing is touched, and it says why");
    odd = 0x56;
    g_memory = std::make_unique<Memory>(14, 16);
    g_memory->closed = true;
    const std::string installed = PhoneApps::Install(Base());
    Check(installed.empty() && g_image[0x37589B0] == 0xE9 && PhoneApps::State().ready, "game: it is installed " + installed);

    Order order;
    Icon garage, bank;
    garage.key = "scarlett-garage/garage"; garage.name = "Garaje";
    bank.key = "bank/app"; bank.name = "M\xC3\xB3vil"; bank.picture = 0xABCDEF0123456789ull; bank.dot = true;
    order.icons = {garage, bank};
    PhoneApps::Want(order);
    PhoneApps::Step();
    Check(!PhoneApps::Out() && PhoneApps::State().room == -1, "game: the phone is away");

    // The script of the phone takes it out: it says that it is there, writes its icons, and then how many notices there are.
    g_memory->closed = false;
    g_memory->cleanEvery = 3;
    Script(0x44CCEE0, kHomeName);
    PhoneApps::Step();
    Check(PhoneApps::Out() && g_memory->Shown().size() == 14, "game: it is out, and nothing is made before its turn");
    Script(0x37589B0, 0x1234, 7, 0);
    Check(g_memory->Shown().size() == 14, "game: another text is not its turn either");
    Script(0x37589B0, 7, 0xA7853678, 0);
    Ids ids = g_memory->Shown();
    Check(ids.size() == 16 && g_memory->Fine() && g_texts == 2 && g_objects == 1 && Locks() == 0, "game: after the notices there are two more icons, the game did its part, and its lock is free");
    const Tile a = g_memory->At(ids[14]), b = g_memory->At(ids[15]);
    Check(a.icon == 0x6FC7906F07CE87BA && b.icon == 0xABCDEF0123456789ull && b.dot == 1, "game: with their drawings, and the usual one for whoever brings none");
    Check(a.label == 0x5CA27001 && Said(a.label) == "Garaje" && g_table == 0x77 && Said(b.label) == "M\xC3\xB3vil", "game: the game reads their names as it reads its own, and a key that it uses is left alone");
    Check(Said(503) == "Ajustes" && Said(0x5CA27050).empty() && Said(3).empty(), "game: its own texts are the same");

    g_memory->ByScript(kLabel, uint32_t(500));
    PhoneApps::Step();
    g_news.clear();
    Tell(kFocus, 103);
    Tell(kFocus, ids[14]);
    PhoneApps::Step();
    Check(g_news == std::vector<uint32_t>{103} && g_memory->HomeField<uint32_t>(kLabel) == a.label && g_memory->HomeField<uint8_t>(kOpens) == 1, "game: under the chosen one its name is written, and the script of the phone does not hear of it");
    Check(Tell(kPicked, kOpenIt) == 1 && g_news.size() == 1 && PhoneApps::TakeTaps() == std::vector<std::string>{"scarlett-garage/garage"} && PhoneApps::TakeTaps().empty(), "game: the tap is told once, to its resource");
    Tell(kFocusLost, ids[14]);
    Tell(kFocus, 104);
    PhoneApps::Step();
    Check(g_news == std::vector<uint32_t>{103, 104} && g_memory->HomeField<uint32_t>(kLabel) == 500, "game: and what there was is back");
    Tell(kPicked, kOpenIt);
    Check(g_news.back() == kOpenIt && PhoneApps::TakeTaps().empty(), "game: the ones of the game open as always");
    Tell(kPicked, 5, 0x1111);
    Check(g_news.back() == 5, "game: and the news of other menus go on");

    order.icons.erase(order.icons.begin());
    PhoneApps::Want(order);
    PhoneApps::Step();
    Check(g_memory->Shown().size() == 15 && g_memory->Shown().back() == ids[15], "game: an icon goes away while the phone is out");
    for (int i = 0; i < 20; ++i) PhoneApps::Step();
    Now now = PhoneApps::State();
    Check(now.game.size() == 14 && now.game[3].id == 103 && now.game[3].name == "Ajustes" && now.game[3].picture == 0xA003 && now.in == 1 && now.room == 2, "game: it knows the fourteen of the game by their names, and that there is room for two: " + now.text);

    // The next time: the icons come before the phone says that it is there.
    g_memory = std::make_unique<Memory>(14, 16);
    g_memory->closed = true;
    PhoneApps::Step();
    Check(!PhoneApps::Out(), "game: it is away again");
    order.icons = {garage, bank};
    order.hidden = {101};
    PhoneApps::Want(order);
    Script(0x37589B0, 0, 0xCC808DDD, 0);
    g_memory->closed = false;
    Script(0x44CCEE0, 0x1111);
    Check(g_memory->Shown().size() == 14, "game: another object says that it is there");
    Script(0x44CCEE0, kHomeName);
    const Ids second = g_memory->Shown();
    Check(second.size() == 15 && second[1] == 102 && second[13] == ids[14] && g_memory->Fine() && Locks() == 0, "game: the icons come then, and the one that the server does not want is not there");

    // The server turns it off with the phone in the hand, and later on again.
    Order nothing;
    nothing.off = true;
    PhoneApps::Want(nothing);
    PhoneApps::Step();
    Check(g_memory->Shown().size() == 13 && PhoneApps::Out(), "game: turned off, ours go at once");
    g_memory->closed = true;
    PhoneApps::Step();
    const auto before = std::exchange(g_memory, std::make_unique<Memory>(14, 16));
    PhoneApps::Step();
    Script(0x37589B0, 0, 0xCC808DDD, 0);
    PhoneApps::Step();
    Check(g_memory->Shown().size() == 14 && !PhoneApps::Out(), "game: and the next time it is not even looked at");
    PhoneApps::Want(order);
    PhoneApps::Step();
    Script(0x37589B0, 0, 0xCC808DDD, 0);
    Check(g_memory->Shown().size() == 15 && PhoneApps::Out(), "game: turned on, it is as before");

    std::vector<std::string> lines;
    PhoneApps::TakeLines(lines);
    const auto wrote = [&](const std::string& t) { return std::any_of(lines.begin(), lines.end(), [&](const std::string& l) { return l.find(t) != std::string::npos; }); };
    Check(wrote("[phone] it is out") && wrote("[phone] 16 icons with room for 16: 2 of ours came, 0 left, 0 wait; 0 of the game taken away") && wrote("the game has 0x00000067 'Ajustes', drawing 0x000000000000A003") && !wrote("ERROR"), "game: all of it is written down");

    // Its screen. While it is out and has icons of ours, the texture is watched.
    auto& screen = scarlett::screen::GameScreen::The();
    wchar_t folder[MAX_PATH]{};
    GetTempPathW(MAX_PATH, folder);
    const std::wstring trial = std::wstring(folder) + PhoneGlass::kFile;
    const auto there = [&] { return GetFileAttributesW(trial.c_str()) != INVALID_FILE_ATTRIBUTES; };
    DeleteFileW(trial.c_str());
    PhoneGlass::Open(folder, "test");
    uint8_t texture[0x60]{};
    const uint16_t sides[2] = {512, 1024};
    std::memcpy(texture + kTextureWidth, sides, 4);
    texture[kTextureFormat] = 29;
    Rows(0, {{4, 28, 1024, 256, 2, nullptr}});
    Rows(1, {{5, 28, 256, 256, 2, nullptr}, {36, 28, 300, 300, 1, nullptr}});
    PhoneGlass::Step(false);
    Check(!screen.On() && !there(), "screen: if the server does not want it, nothing is looked at");
    PhoneApps::Step();
    PhoneGlass::Step(true);
    Check(screen.Is(512, 1024) && there() && PhoneGlass::Why().find("was not found") != std::string::npos, "screen: the one of the phone is the one with a place of its own, whatever its script asked for: " + PhoneGlass::Why());
    lines.clear();
    PhoneApps::TakeLines(lines);
    Check(wrote("the screens on which the game draws: 4 1024x256/28, 5 256x256/28, 36 own 512x1024/29"), "screen: all of them are in the log, once");
    const uint16_t other[2] = {768, 1366};
    std::memcpy(texture + kTextureWidth, other, 4);
    Rows(1, {{5, 28, 256, 256, 2, nullptr}, {36, 28, 300, 300, 1, texture}});
    PhoneApps::Step();
    PhoneGlass::Step(true);
    Check(screen.Is(768, 1366), "screen: what its texture says goes before");
    for (int i = 0; i < 200; ++i) PhoneGlass::Step(true);
    lines.clear();
    PhoneApps::TakeLines(lines);
    Check(std::count_if(lines.begin(), lines.end(), [](const std::string& l) { return l.find("its screen is not there") != std::string::npos; }) == 1, "screen: if it does not appear it is said once, with what there is");
    g_memory->closed = true;
    PhoneApps::Step();
    PhoneGlass::Step(true);
    Check(!screen.On() && !there() && PhoneGlass::Why() == "the phone is not out", "screen: with the phone away nothing is watched, and the trial went well");
    g_memory->closed = false;
    PhoneApps::Step();
    PhoneGlass::Step(true);
    screen.Show(300, 200);
    PhoneGlass::Step(true);
    PhoneGlass::Step(true);
    Check(screen.Is(300, 200), "screen: a script that shows something of its own is left alone");
    screen.Hide();
    PhoneGlass::Step(true);
    const bool again = screen.On();
    PhoneGlass::OnExit();
    Check(again && !there(), "screen: closing the game with the phone in the hand is not a fall");
    scarlett::Trial fell;
    fell.Open(trial, "test");
    fell.Begin();
    fell.Begin();
    PhoneGlass::Open(folder, "another");
    const bool newer = PhoneGlass::Why().find("closed twice") == std::string::npos;
    PhoneGlass::Open(folder, "test");
    PhoneGlass::Step(true);
    Check(newer && !screen.On() && PhoneGlass::Why() == "the game closed twice with a page in it", "screen: after two falls it is left alone, until another version");
    Rows(0, std::vector<Row>(33, Row{9, 28, 256, 256, 2, nullptr}));
    Rows(1, {{6, 28, 700, 1244, 2, nullptr}});
    struct Plain { bool Read(uint64_t at, void* to, size_t n) const { std::memcpy(to, reinterpret_cast<const void*>(at), n); return true; } } plain;
    const std::vector<Screen> all = ReadScreens(plain, Base());
    const Glass only = ChooseGlass(all), none = ChooseGlass({});
    Check(all.size() == 1 && only.width == 700 && only.height == 1244 && !only.raw && none.width == 512 && none.height == 1024 && none.raw, "screen: a table that cannot be is not read; with only one texture, it is that; with none, the usual one");
    DeleteFileW(trial.c_str());

    // Something goes wrong inside.
    g_memory = std::make_unique<Memory>(14, 16);
    g_memory->cleanEvery = 1;
    Script(0x37589B0, 0, 0xCC808DDD, 0);
    Check(PhoneApps::State().ready && g_memory->Shown().size() == 13, "game: with the memory too busy it is tried again the next time");
    g_memory->cleanEvery = 0;
    Script(0x37589B0, 0, 0xCC808DDD, 0);
    Check(g_memory->Shown().size() == 15, "game: and then they come");
    g_memory = std::make_unique<Memory>(14, 16);
    const uint64_t heavy = 0x4000;
    std::memcpy(g_memory->box.bytes + kClassFlags, &heavy, 4);
    order.hidden.clear();
    PhoneApps::Want(order);
    Script(0x37589B0, 0, 0xCC808DDD, 0);
    lines.clear();
    PhoneApps::TakeLines(lines);
    Check(!PhoneApps::State().ready && wrote("ERROR the model: the phone is left alone until the game starts again"), "game: anything else turns it off, and it says so");
    g_news.clear();
    Tell(kFocus, ids[14]);
    Check(g_news.empty() && Locks() == 0, "game: even then the script of the phone does not hear of our icons");
}

}  // namespace invented

/// What the game had drawn: only its box matters, and a drawing for the log.
static void Look() {
    using scarlett::screen::Box;
    using scarlett::screen::LookAt;
    const uint32_t w = 512, h = 1024;
    std::vector<uint32_t> all(size_t(w) * h, 0xFF000000u);
    const auto fill = [&](Box b, uint32_t c) { for (uint32_t y = b.top; y < b.bottom; ++y) for (uint32_t x = b.left; x < b.right; ++x) all[size_t(y) * w + x] = c; };
    const auto look = [&] { return LookAt(reinterpret_cast<const uint8_t*>(all.data()), size_t(w) * 4, w, h); };
    const Box whole{0, 0, w, h};
    Check(look().box == whole, "look: a black screen is all of it");
    fill({0, 0, 512, 512}, 0xFFFFFFFFu);
    Check(look().box == whole && look().text.find("[@@@@@@@@@@@@@@@@|") != std::string::npos && look().text.find("|                ]") != std::string::npos, "look: half of it is not a shape: " + look().text);
    fill(whole, 0xFF000000u);
    fill({0, 57, 512, 967}, 0xFF804020u);
    Check(look().box == Box{0, 57, 512, 967}, "look: with the shape of the phone between two bars, the page goes between them");
    fill(whole, 0xFF804020u);
    Check(look().box == whole, "look: drawn to the edges, it is all of it");
}

int main() {
    Look();
    Icons();
    Hiding();
    Moving();
    Breaking();
    Strange();
    Names();
    Taps();
    invented::Run();
    std::printf("%s\n", g_failed == 0 ? "PHONE: ALL OK" : "PHONE: SOME FAILED");
    return g_failed == 0 ? 0 : 1;
}
