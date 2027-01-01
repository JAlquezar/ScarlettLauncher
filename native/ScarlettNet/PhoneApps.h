// SPDX-License-Identifier: Apache-2.0
// Puts icons of ours in the phone of the game, takes away those of the game, and tells which one the player touches. What is done
// with the list is in PhoneGrid.h; here is the real game, build 1.0.2.1. If a single byte is not the expected one nothing is
// installed, and if a step fails nothing more is tried until the game starts again: the phone of the game goes on as it was.
#pragma once

#include "GameAbi.h"
#include "InlineHook.h"
#include "PauseMenu.h"
#include "PhoneGrid.h"
#include "PhoneScreen.h"
#include "PhoneTypes.h"

#include <atomic>
#include <cstdio>
#include <map>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace scarlett::phone {

class PhoneApps {
public:
    /// @return why not, or nothing if it is ready
    static std::string Install(uintptr_t base) {
        if (s_base != 0) return {};
        struct Known { uint32_t rva; const char* bytes; size_t n; };
        static constexpr Known kAll[] = {
            {kNew, "\x56\x57\x53\x48\x83\xEC\x30\x48\x8D\x5C\x24\x28\x48\x89\xCE\x48\x89\xD7", 18},
            {kPut, "\x4C\x8B\x49\x20\x48\x89\xC8\x45\x8B\x51\x6C\x41\xF6\xC2\x1C", 15},
            {kChanged, "\x56\x57\x53\x48\x83\xEC\x30\x48\x89\xCE\xE8", 11},
            {kAdded, "\x56\x57\x53\x48\x83\xEC\x60\x48\x8D\x54\x24\x20", 12},
            {kGone, "\x41\x56\x56\x57\x53\x48\x83\xEC\x68\x89\xD6", 11},
            {kResolve, "\x56\x48\x83\xEC\x30\x85\xC9\x0F\x84", 9},
            {kExists, "\x56\x57\x53\x48\x83\xEC\x30\x48\x8D\x3D", 10},
            {kWords, "\x56\x57\x53\x48\x83\xEC\x40\x45\x31\xC9\x31\xF6\xE8", 13},
            {kTableUse, "\x8B\x05\x6A\x97\x40\x08\x4C\x8B\x35\x6B\x97\x40\x08", 13},
        };
        for (const Known& k : kAll)
            if (!abi::IsFunction(base, k.rva, reinterpret_cast<const uint8_t*>(k.bytes), k.n)) return "it is another one: " + abi::Begins(base, k.rva);
        if (!abi::UseGameLock(base)) return "the lock of the game is not known: " + abi::Begins(base, abi::kRvaScriptMutexLock);
        // Where its screen is. Without this the icons work the same, and the pages open on the screen.
        static constexpr Known kGlass[] = {
            {0x6C0E90, "\x84\xD2\x74\x23\x8B\x15\x4A\xFD\xF9\x06\x48\x85\xD2\x74\x3D\x48\x8D\x05\x42\xFD\xF9\x06\x39\x08\x74\x34\x48\x05\x90\x00\x00\x00", 32},
            {0x2608BD5, "\xB2\x1D\x41\xB8\x00\x02\x00\x00\x41\xB9\x00\x04\x00\x00", 14},
        };
        s_screens = true;
        for (const Known& k : kGlass) if (!abi::MatchesPrologue(base, k.rva, reinterpret_cast<const uint8_t*>(k.bytes), k.n)) s_screens = false;

        // In this order, so that an icon that is seen has its name and does what it says.
        static constexpr uint8_t kFind[] = {0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xEC, 0x78};
        static constexpr uint8_t kRegister[] = {0x56, 0x48, 0x83, 0xEC, 0x30, 0x83, 0x79, 0x10, 0x00, 0x48, 0x89, 0xCE};
        static constexpr uint8_t kText[] = {0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x30, 0x83, 0x79, 0x10, 0x00, 0x48, 0x89, 0xCE};
        if (!menu::PauseMenu::InstallNews(base)) return "the news of the menus are taken";
        if (!s_findHook.Install(reinterpret_cast<uint8_t*>(base + kFindText), kFind, sizeof(kFind), reinterpret_cast<void*>(&OnFind), reinterpret_cast<void**>(&s_find))) return "the texts are taken";
        menu::PauseMenu::Listen(&OnNews);
        if (!s_registerHook.Install(reinterpret_cast<uint8_t*>(base + kRegisterObject), kRegister, sizeof(kRegister), reinterpret_cast<void*>(&OnRegister), reinterpret_cast<void**>(&s_register))) return "the objects are taken";
        if (!s_textHook.Install(reinterpret_cast<uint8_t*>(base + kCreateText), kText, sizeof(kText), reinterpret_cast<void*>(&OnText), reinterpret_cast<void**>(&s_text))) return "the notices are taken";
        s_base = base;
        return {};
    }

    /// From the thread of the scripts.
    static void Want(const Order& order) {
        if (s_base == 0) return;
        Wish wish;
        wish.hidden = order.hidden;
        wish.locked = order.locked;
        std::map<uint32_t, std::string> keys;
        for (const Icon& i : order.icons) {
            App a;
            a.id = menu::NameHash(("SCARLETT " + i.key).c_str());
            a.label = TextOf(i.name);
            a.icon = i.picture != 0 ? i.picture : kUsualPicture;
            a.dot = i.dot;
            if (a.id == 0 || a.label == 0) { Say("there is no place for the name '" + i.name + "'"); continue; }
            wish.apps.push_back(a);
            keys[a.id] = i.key;
        }
        std::lock_guard<std::mutex> lock(s_gate);
        for (const App& a : wish.apps) s_mine.insert(a.id);
        s_wish = std::move(wish);
        s_keys = std::move(keys);
        s_quiet = order.off;
        s_inside = order.inside;
        s_changed = true;
    }

    /// Once per frame, from the thread of the scripts.
    static void Step() {
        if (s_base == 0 || (s_quiet && !s_open && !s_changed)) return;
        Game g{s_base};
        const uint64_t home = g.Home();
        const bool open = home != 0;
        if (open != s_open) {
            s_open = open;
            s_caption.Forget();
            if (!open) { std::lock_guard<std::mutex> lock(s_gate); s_chooser.Forget(); }
            Say(open ? "it is out" : "it is away");
        }
        if (!open && s_quiet) s_changed = false;  // the script of the phone writes its icons again each time
        if (open) LookForScreen(g);
        if (open && !s_off) {
            uint8_t listens = 0;
            s_listens = Get(g, home + kInputs, listens) && listens == 1;
            if (s_changed.exchange(false)) Do(false);
            Name(g, home);
        }
        LearnNames(g);
    }

    static Now State() {
        Now n;
        n.ready = s_base != 0 && !s_off;
        n.open = s_open;
        std::lock_guard<std::mutex> lock(s_gate);
        n.game = s_known;
        if (s_last.read) {
            n.in = 0;
            for (const App& a : s_wish.apps) if (s_in.count(a.id) != 0) ++n.in;
            n.room = int(s_last.room) - int(s_last.count) + n.in;
        }
        char t[160];
        std::snprintf(t, sizeof(t), "%s, %d icons of the game, %d of ours wanted, %d in, room for %d", s_base == 0 ? "not in this game" : s_off ? "off after a failure" : n.open ? "out" : "away",
            int(n.game.size()), int(s_wish.apps.size()), n.in, n.room);
        n.text = t;
        return n;
    }

    static bool Out() { return s_open; }
    /// The server lets a page be in its screen.
    static bool Inside() { return s_inside && !s_quiet; }
    /// How many icons of ours are in it.
    static int Ours() { std::lock_guard<std::mutex> lock(s_gate); return int(s_in.size()); }
    /// The texture of its screen, as the game has it now.
    static Glass Screen() { std::lock_guard<std::mutex> lock(s_gate); return s_glass; }
    static void Say(const std::string& text) {
        std::lock_guard<std::mutex> lock(s_gate);
        if (s_said < 400) { ++s_said; s_lines.push_back("[phone] " + text); }
    }
    static std::vector<std::string> TakeTaps() { std::lock_guard<std::mutex> lock(s_gate); return std::exchange(s_taps, {}); }
    static void TakeLines(std::vector<std::string>& out) {
        std::lock_guard<std::mutex> lock(s_gate);
        out.insert(out.end(), s_lines.begin(), s_lines.end());
        s_lines.clear();
    }

private:
    // Functions of the game. The first four are called by the scripts, and get their numbers in cells.
    static constexpr uint32_t kRegisterObject = 0x44CCEE0, kCreateText = 0x37589B0;
    static constexpr uint32_t kFindText = 0x37580D0;                               // the entry of a text, from its key
    static constexpr uint32_t kNew = 0x7CD470, kPut = 0x3DFDBB0;                   // an object of a class; an object in a place of a list
    static constexpr uint32_t kChanged = 0x1517F10, kAdded = 0x44D1310, kGone = 0x5E526E0;  // what the screen has to hear
    static constexpr uint32_t kResolve = 0x1540FD0, kExists = 0x1CD5270, kWords = 0x375D280;
    static constexpr uint32_t kTableUse = 0x1A1B1D8, kTable = 0x9E24948;           // the names that the scripts give to their screens
    static constexpr uint64_t kUsualPicture = 0x6FC7906F07CE87BA;                  // the one of the settings
    // What the script of the phone writes just after its icons: how many notices there are. Many, one, none.
    static constexpr uint32_t kCounts[] = {0xA7853678, 0xB779D600, 0xCC808DDD};
    // The keys of our texts. No text of the game has them: it is asked before each one is used.
    static constexpr uint32_t kFirstText = 0x5CA27000, kTexts = 128;

    using CellsFn = void(__fastcall*)(void*);
    using FindFn = void*(__fastcall*)(void*, uint32_t, uint8_t, void*);

    // ---------------------------------------------------------------- the game, for PhoneGrid.h

    static bool Copy(void* to, const void* from, size_t n) {
        __try { std::memcpy(to, from, n); return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    }
    static bool Real(uint64_t at, size_t n) { return at >= 0x10000 && at < 0x00007FFFFFFF0000ull - n; }

    struct Ask {
        uintptr_t base = 0;
        uint32_t which = 0;
        uint64_t a = 0, b = 0, c = 0, out = 0;
        char words[64]{};
    };

    static uint64_t FindHome(uintptr_t base) {
        const uint8_t* const table = reinterpret_cast<const uint8_t*>(base + kTable);
        const uint32_t groups = *reinterpret_cast<const uint32_t*>(table);
        const uint8_t* const rows = *reinterpret_cast<const uint8_t* const*>(table + 8);
        if (rows == nullptr || groups == 0 || groups > 4096 || (groups & (groups - 1)) != 0) return 0;
        uint32_t h = kHomeName;
        h = (h ^ h >> 16) * 0x85EBCA6B;
        h = (h ^ h >> 13) * 0xC2B2AE35;
        h ^= h >> 16;
        for (uint32_t i = 0; i < groups; ++i) {
            const uint8_t* const group = rows + ((h >> 7) + i & (groups - 1)) * size_t(0x190);
            bool empty = false;
            for (uint32_t k = 0; k < 16; ++k) {
                empty = empty || group[k] == 0x80;
                const uint8_t* const entry = group + 0x10 + k * size_t(0x18);
                if (group[k] != (h & 0x7F) || *reinterpret_cast<const uint32_t*>(entry) != kHomeName) continue;
                const uint8_t* const link = *reinterpret_cast<const uint8_t* const*>(entry + 8);
                if (link == nullptr) return 0;
                const uint32_t handle = *reinterpret_cast<const uint32_t*>(link + 0x4C0);
                if ((handle & 0x8000000F) != 0x80000002 || *reinterpret_cast<const uint32_t*>(link + 0x4C8) != kHomeClass) return 0;
                return reinterpret_cast<uint64_t(__fastcall*)(uint32_t)>(base + kResolve)(handle);
            }
            if (empty) return 0;
        }
        return 0;
    }

    /// Runs guarded, and so nothing here has anything to clean.
    static void __fastcall Call(void* p) {
        Ask& q = *static_cast<Ask*>(p);
        using LockFn = void(__fastcall*)(void*);
        void* const gate = reinterpret_cast<void*>(q.base + abi::kRvaScriptEntityMutex);
        const uintptr_t fn = q.base + q.which;
        if (q.which == kNew) { void* made = nullptr; reinterpret_cast<void(__fastcall*)(void**, void*)>(fn)(&made, reinterpret_cast<void*>(q.a)); q.out = reinterpret_cast<uint64_t>(made); return; }
        if (q.which == kPut) { reinterpret_cast<void(__fastcall*)(uint64_t, uint32_t, uint64_t)>(fn)(q.a, uint32_t(q.b), q.c); q.out = 1; return; }
        if (q.which == kExists) { q.out = reinterpret_cast<bool(__fastcall*)(uint32_t)>(fn)(uint32_t(q.a)) ? 1 : 0; return; }
        reinterpret_cast<LockFn>(q.base + abi::kRvaScriptMutexLock)(gate);
        if (q.which == kResolve) q.out = FindHome(q.base);
        else if (q.which == kWords) {
            uint64_t table = 0xFFFFFFFF00000000ull;
            const char* const said = reinterpret_cast<const char*(__fastcall*)(uint64_t*, uint32_t, uint8_t)>(fn)(&table, uint32_t(q.a), 0);
            if (said != nullptr) for (size_t i = 0; i + 1 < sizeof(q.words) && said[i] != 0; ++i) q.words[i] = said[i];
            q.out = said != nullptr ? 1 : 0;
        } else {
            reinterpret_cast<void(__fastcall*)(uint64_t, uint32_t)>(fn)(q.a, uint32_t(q.b));
            q.out = 1;
        }
        reinterpret_cast<LockFn>(q.base + abi::kRvaScriptMutexUnlock)(gate);
    }

    struct Game {
        uintptr_t base = 0;

        bool Run(Ask& q) const {
            q.base = base;
            const uint64_t args[3] = {q.a, q.b, q.c};
            return calls::Run(q.which, &Call, &q, args, 3, true);
        }
        uint64_t Tell(uint32_t which, uint64_t a, uint64_t b = 0, uint64_t c = 0) const {
            Ask q;
            q.which = which; q.a = a; q.b = b; q.c = c;
            return Run(q) ? q.out : 0;
        }
        bool Read(uint64_t at, void* to, size_t n) const { return Real(at, n) && Copy(to, reinterpret_cast<const void*>(at), n); }
        bool Write(uint64_t at, const void* from, size_t n) const { return Real(at, n) && Copy(reinterpret_cast<void*>(at), from, n); }
        uint64_t Home() const {
            const uint64_t object = Tell(kResolve, 0);
            uint64_t of = 0;
            return object != 0 && ClassOf(*this, object, of) == kHomeClass ? object + 8 : 0;
        }
        uint64_t New(uint64_t of) const { return Tell(kNew, of); }
        bool Put(uint64_t array, uint32_t index, uint64_t object) const { return Tell(kPut, array, index, object) != 0; }
        bool Changed(uint64_t field) const { return Tell(kChanged, field) != 0; }
        bool Added(uint64_t field) const { return Tell(kAdded, field) != 0; }
        bool Gone(uint64_t field, uint32_t index) const { return Tell(kGone, field, index) != 0; }
    };

    // ---------------------------------------------------------------- the icons

    /// @param grow the script of the phone has just written its icons, and it is its turn
    static void Do(bool grow) {
        static thread_local bool t_in = false;
        if (s_off || t_in) return;
        t_in = true;
        Wish wish;
        std::set<uint32_t> mine;
        { std::lock_guard<std::mutex> lock(s_gate); wish = s_wish; mine = s_mine; }
        Game g{s_base};
        if (grow) Learn(g, mine);
        const Outcome o = Arrange(g, wish, mine, grow);
        if (grow) s_missed = !o.read;
        std::set<uint32_t> in;
        List l;
        Tile t;
        if (o.read && ReadList(g, l)) for (uint32_t i = 0; i < l.count; ++i) if (ReadTile(g, l, i, t) && mine.count(t.id) != 0) in.insert(t.id);
        {
            std::lock_guard<std::mutex> lock(s_gate);
            if (o.read) { s_last = o; s_in = std::move(in); }
        }
        if (o.failed != nullptr) {
            // The memory may be busier than usual once. Anything else means that something is not as it is known here.
            s_off = std::string(o.failed) != "the memory does not stay still";
            Say(std::string("ERROR ") + o.failed + (s_off ? ": the phone is left alone until the game starts again" : ": it is tried again the next time"));
        }
        if (o.read && (grow || o.removed + o.hidden != 0)) {
            char text[160];
            std::snprintf(text, sizeof(text), "%u icons with room for %u: %d of ours came, %d left, %d wait; %d of the game taken away", o.count, o.room, o.added, o.removed, o.waiting, o.hidden);
            Say(text);
        }
        t_in = false;
    }

    static void LookForScreen(Game& g) {
        if (!s_screens) return;
        const std::vector<phone::Screen> all = ReadScreens(g, g.base);
        std::string text = phone::TextOf(all);
        if (text == s_screensText) return;
        s_screensText = text;
        { std::lock_guard<std::mutex> lock(s_gate); s_glass = ChooseGlass(all); }
        Say("the screens on which the game draws: " + text);
    }

    /// The icons of the game, before any of them is taken away.
    static void Learn(const Game& g, const std::set<uint32_t>& mine) {
        List l;
        Tile t;
        if (!ReadList(g, l)) return;
        std::lock_guard<std::mutex> lock(s_gate);
        for (uint32_t i = 0; i < l.count; ++i) {
            if (!ReadTile(g, l, i, t) || mine.count(t.id) != 0 || s_known.size() >= kMostRoom) continue;
            if (std::any_of(s_known.begin(), s_known.end(), [&](const Known& k) { return k.id == t.id; })) continue;
            s_unnamed.push_back({s_known.size(), t.label});
            s_known.push_back(Known{t.id, {}, t.icon});
        }
    }
    /// Their names are asked for later, one in each frame, when nobody waits.
    static void LearnNames(const Game& g) {
        std::pair<size_t, uint32_t> one;
        { std::lock_guard<std::mutex> lock(s_gate); if (s_unnamed.empty()) return; one = s_unnamed.back(); s_unnamed.pop_back(); }
        Ask q;
        q.which = kWords;
        q.a = one.second;
        const bool good = g.Run(q);
        std::string line;
        {
            std::lock_guard<std::mutex> lock(s_gate);
            Known& k = s_known[one.first];
            if (good) k.name = q.words;
            line = "the game has 0x" + Hex(k.id, 8) + " '" + k.name + "', drawing 0x" + Hex(k.picture, 16) + ", text 0x" + Hex(one.second, 8);
        }
        Say(line);
    }

    /// The name under the icons.
    static void Name(Game& g, uint64_t home) {
        Caption::Chosen c;
        {
            std::lock_guard<std::mutex> lock(s_gate);
            c.id = s_chooser.Chosen();
            c.ours = s_mine.count(c.id) != 0;
            c.locked = !c.ours && s_wish.locked.count(c.id) != 0;
            if (c.ours) {
                const auto a = std::find_if(s_wish.apps.begin(), s_wish.apps.end(), [&](const App& x) { return x.id == c.id; });
                if (a == s_wish.apps.end()) c = Caption::Chosen{};  // it has just gone
                else c.label = a->label;
            }
        }
        if (s_caption.Holds() && c.id != 0 && !c.ours) {
            List l;
            Tile t;
            if (ReadList(g, l)) if (const int i = Find(g, l, c.id); i >= 0 && ReadTile(g, l, uint32_t(i), t)) c.on = t.on;
        }
        if (s_caption.Step(g, home, c)) return;
        s_off = true;
        Say("ERROR the name of the icon could not be written: the phone is left alone until the game starts again");
    }

    // ---------------------------------------------------------------- the texts

    struct Entry { const void* const* table; const char* text; };
    static bool __fastcall Tells(Entry* e, int, uint8_t* record) { if (e == nullptr || record == nullptr) return false; std::memcpy(record + 0x18, &e->text, 8); return true; }
    static bool __fastcall Nothing(Entry*, int, uint8_t*) { return false; }

    /// The key of a text. The words of a key never change: another thread of the game may be reading them.
    static uint32_t TextOf(const std::string& words) {
        for (uint32_t i = 0; i < kTexts; ++i) if (s_served[i] && words == s_words[i]) return kFirstText + i;
        if (words.empty() || words.size() >= sizeof(s_words[0])) return 0;
        static const void* const kTable8[8] = {
            reinterpret_cast<const void*>(&Nothing), reinterpret_cast<const void*>(&Tells), reinterpret_cast<const void*>(&Nothing), reinterpret_cast<const void*>(&Nothing),
            reinterpret_cast<const void*>(&Nothing), reinterpret_cast<const void*>(&Nothing), reinterpret_cast<const void*>(&Nothing), reinterpret_cast<const void*>(&Nothing)};
        const Game g{s_base};
        for (uint32_t i = 0; i < kTexts; ++i) {
            if (s_served[i] || s_taken[i]) continue;
            if (g.Tell(kExists, kFirstText + i) != 0) { s_taken[i] = true; continue; }
            std::memcpy(s_words[i], words.c_str(), words.size() + 1);
            s_entries[i] = Entry{kTable8, s_words[i]};
            s_served[i].store(true, std::memory_order_release);
            return kFirstText + i;
        }
        return 0;
    }

    /// For a text of ours the game looks for one that it has, which leaves everything as after any search, and gets our entry.
    static void* __fastcall OnFind(void* table, uint32_t key, uint8_t exact, void* found) {
        const uint32_t i = key - kFirstText;
        if (i >= kTexts || !s_served[i].load(std::memory_order_acquire)) return s_find(table, key, exact, found);
        return s_find(table, kCounts[2], exact, found) != nullptr ? &s_entries[i] : nullptr;
    }

    // ---------------------------------------------------------------- what the game says

    static bool Cells(void* ctx, uint64_t* to, size_t count) {
        uint64_t* at = nullptr;
        return ctx != nullptr && Copy(&at, ctx, sizeof(at)) && at != nullptr && Copy(to, at, count * 8);
    }

    static void __fastcall OnText(void* ctx) {
        s_text(ctx);
        uint64_t a[3]{};
        if (s_base == 0 || s_off || s_quiet || !Cells(ctx, a, 3)) return;
        bool count = false;
        for (const uint64_t v : a) for (const uint32_t k : kCounts) count = count || uint32_t(v) == k;
        if (!count) return;
        calls::Begin();
        Do(true);
    }

    /// The phone sometimes writes its icons before it says that it is there.
    static void __fastcall OnRegister(void* ctx) {
        s_register(ctx);
        uint64_t name = 0;
        if (s_base == 0 || s_off || s_quiet || !s_missed || !Cells(ctx, &name, 1) || uint32_t(name) != kHomeName) return;
        calls::Begin();
        Do(true);
    }

    /// From the thread of the menus. True when it is not for the game.
    static bool OnNews(uint32_t channel, const uint32_t* words) {
        if (channel != kChannel || s_base == 0) return false;
        std::lock_guard<std::mutex> lock(s_gate);
        const Chooser::News n = s_chooser.Hear(words, s_wish, s_mine, s_listens);
        if (n.tapped != 0) if (const auto k = s_keys.find(n.tapped); k != s_keys.end() && s_taps.size() < 16) s_taps.push_back(k->second);
        return n.keep;
    }

    static std::string Hex(uint64_t v, int digits) { char t[24]; std::snprintf(t, sizeof(t), "%0*llX", digits, static_cast<unsigned long long>(v)); return t; }

    static inline hook::InlineHook s_findHook, s_registerHook, s_textHook;
    static inline FindFn s_find = nullptr;
    static inline CellsFn s_register = nullptr, s_text = nullptr;
    static inline std::atomic<uintptr_t> s_base{0};
    static inline std::atomic<bool> s_off{false}, s_missed{false}, s_changed{false}, s_listens{false}, s_open{false}, s_quiet{false}, s_inside{true};
    static inline Caption s_caption;  // only for the thread of the scripts, and the next two
    static inline bool s_screens = false;
    static inline std::string s_screensText;

    static inline std::mutex s_gate;  // what follows. No function of the game is called with it
    static inline Wish s_wish;
    static inline std::set<uint32_t> s_mine, s_in;
    static inline std::map<uint32_t, std::string> s_keys;
    static inline Chooser s_chooser;
    static inline Outcome s_last;
    static inline Glass s_glass;
    static inline std::vector<Known> s_known;
    static inline std::vector<std::pair<size_t, uint32_t>> s_unnamed;  // a place in the list above, and its text
    static inline std::vector<std::string> s_taps, s_lines;
    static inline int s_said = 0;

    static inline char s_words[kTexts][kMostName + 1]{};
    static inline Entry s_entries[kTexts]{};
    static inline std::atomic<bool> s_served[kTexts]{};
    static inline bool s_taken[kTexts]{};
};

}  // namespace scarlett::phone
