// SPDX-License-Identifier: Apache-2.0
// Development tool: how the pieces of the city are read from the memory of the game, with an invented table. Build and run: selfcheck.ps1.
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include "CityParts.h"
#include "PlateIcons.h"
#include "StreetMap.h"

#include <cstdio>
#include <map>
#include <random>
#include <tuple>
#include <vector>

using namespace scarlett;

static int g_failed = 0;
static void Check(bool ok, const char* what) { std::printf("%s %s\n", ok ? "OK  " : "FAIL", what); if (!ok) ++g_failed; }

/// The table of the game: where a name goes, and the next row when its own is full.
struct Table {
    std::vector<uint8_t> bytes;
    uint32_t rows;
    explicit Table(uint32_t n) : bytes(n * city::detail::kRow), rows(n) { for (uint32_t r = 0; r < n; ++r) std::memset(&bytes[r * city::detail::kRow], 0x80, 16); }
    void Put(uint64_t key, uint32_t pieces, uint8_t state) {
        for (uint32_t at = uint32_t(key) >> 7;; ++at) {
            uint8_t* row = &bytes[(at & (rows - 1)) * city::detail::kRow];
            for (int i = 0; i < 16; ++i) {
                if (row[i] != 0x80) continue;
                row[i] = uint8_t(key) & 0x7F;
                uint8_t* e = row + 16 + i * city::detail::kEntry;
                std::memcpy(e, &key, 8);
                std::memcpy(e + 12, &pieces, 4);
                e[0x18] = state;
                return;
            }
        }
    }
    int Is(uint64_t key) const { return city::detail::StateIn(bytes.data(), rows, key); }
};

/// Streets in memory, as the game has them: squares with their points and their lanes.
struct Streets {
    struct Square { std::vector<uint8_t> points, lanes; uint8_t head[0x50]{}; };
    std::vector<uint8_t> store = std::vector<uint8_t>(0x131F19);
    std::map<uint32_t, Square> squares;
    template <class T> static void Put(uint8_t* at, T v) { std::memcpy(at, &v, sizeof(v)); }
    uint32_t Point(uint32_t square, float x, float y, float z, uint32_t marks = 0) {
        Square& s = squares[square];
        const uint32_t n = uint32_t(s.points.size() / 0x34), id = square | n << 16;
        s.points.resize(s.points.size() + 0x34);
        uint8_t* p = s.points.data() + n * 0x34;
        Put(p, x); Put(p + 4, y); Put(p + 8, z); Put(p + 0x0C, marks); Put(p + 0x14, id);
        return id;
    }
    /// The lanes of a point go together, one after another.
    void Lanes(uint32_t from, std::vector<std::tuple<uint32_t, int, int, int>> all) {
        Square& s = squares[from & 0xFFFF];
        uint8_t* p = s.points.data() + (from >> 16) * 0x34;
        Put(p + 0x26, int16_t(s.lanes.size() / 0x20));
        p[0x2C] = uint8_t(all.size());
        for (const auto& [to, in, out, marks] : all) {
            s.lanes.resize(s.lanes.size() + 0x20);
            uint8_t* l = s.lanes.data() + s.lanes.size() - 0x20;
            Put(l + 4, to); l[0x14] = uint8_t(marks); l[0x1A] = uint8_t(in); l[0x1B] = uint8_t(out);
        }
    }
    uintptr_t Ready() {
        for (auto& [n, s] : squares) {
            Put(s.head, s.points.data()); Put(s.head + 8, uint16_t(s.points.size() / 0x34)); Put(s.head + 0x10, s.lanes.data());
            Put(store.data() + 0xC30 + n * 8, &s.head[0]);
        }
        return reinterpret_cast<uintptr_t>(store.data());
    }
};

static void TheStreets() {
    Streets s;
    const uint32_t here = 40 * 60 + 30, west = here - 1;  // the one that begins in (0, 0), and the one before it
    const uint32_t a = s.Point(here, 10, 100, 5), b = s.Point(here, 10, 200, 5), c = s.Point(west, -40, 100, 5), dead = s.Point(here, 12, 101, 5, 0x40), far_ = s.Point(here, 500, 500, 5), lost = s.Point(here, NAN, 0, 0);
    // From a: two lanes to the north and one back, a short cut to the west, and a square that is not loaded.
    s.Lanes(a, {{b, 1, 2, 0}, {c, 0, 1, 4}, {uint32_t(7), 1, 1, 0}});
    s.Lanes(b, {{a, 2, 1, 0}});
    s.Lanes(c, {{a, 1, 0, 0}});
    const streets::Book book(s.Ready());
    auto all = book.Near(0, 100, 5, 300, 10);
    Check(all.size() == 3 && all[0].id == a && all[1].id == c && all[2].id == b && std::fabs(all[0].metres - 10) < 0.01f, "streets: the nearest points first, also of the square beside, and not the ones that are not for cars");
    Check(book.Near(0, 100, 5, 300, 1).size() == 1 && book.Near(0, 100, 5, 300, 1)[0].id == a && book.Near(0, 100, 5, 5, 10).empty() && book.Near(0, 100, 5, 2000, 10).size() == 4, "streets: only as many, and as far, as somebody asks for");
    streets::Point p;
    Check(book.Find(b, p) && p.y == 200 && !book.Find(here | 99u << 16, p) && !book.Find(0xFFFFFFFF, p) && !book.Find(5, p) && !book.Find(lost, p), "streets: a point by its number, and none for one that is not there");
    streets::Way w = book.From(a, 0, 1);
    Check(w.known && w.heading < 0.01f && w.lanes == 3, "streets: to the north, which is zero, with its three lanes");
    w = book.From(a, -1, 0);
    Check(w.known && w.heading < 0.01f, "streets: a short cut is not the street, although it goes where somebody looks");
    w = book.From(b, 0, 1);
    Check(w.known && std::fabs(w.heading - 180) < 0.01f, "streets: with one way out, that one");
    w = book.From(c, 1, 0);
    Check(w.known && std::fabs(w.heading - 90) < 0.01f && w.lanes == 1, "streets: where nobody can leave, the way of the ones who arrive");
    Check(!book.From(far_, 0, 1).known && !book.From(dead | 0x00FF0000, 0, 1).known, "streets: a point without lanes has no way");
    Check(streets::Book(0).Near(0, 0, 0, 100, 5).empty() && streets::Book(0x20000).Near(0, 0, 0, 100, 5).empty() && book.Near(NAN, 0, 0, 100, 5).empty() && book.Near(1e9f, 1e9f, 0, 100, 5).empty(), "streets: nothing outside of the map, nor in another build");
    // Which squares of the whole map have streets: the file of each one. The one of (1024, 0) has, and it is not loaded.
    Check(book.Grid(0, 0, 256, 4, 2).empty(), "streets: no grid while the game has not said which squares have streets");
    for (uint32_t i = 0; i < 4800; ++i) Streets::Put(s.store.data() + 0x12B548 + i * 4, i == here || i == west || i == here + 2 ? 0x14000000u + i : 0x3FFFFFu);
    Streets::Put(s.store.data() + 0x13004C, uint32_t(3));
    Check(book.Grid(-512, 0, 256, 8, 2) == ".11.00??" "...100??", "streets: the cells of a grid with a street, without any, and the ones that nobody knows yet");
    Check(book.Grid(-512, 0, 1024, 3, 1) == "1?0" && book.Grid(-9000, 0, 256, 4, 1) == "0000" && book.Grid(NAN, 0, 256, 4, 1).empty() && book.Grid(0, 0, 0, 4, 1).empty(), "streets: with other cells, and where there is no map");
    s.store[0x131F18] = 1;
    Check(book.Grid(-512, 0, 256, 8, 2).empty() && streets::Book(0).Grid(0, 0, 256, 4, 2).empty(), "streets: no grid if the game keeps them in groups, nor in another build");
    s.store[0x131F18] = 0;
    Check(std::fabs(streets::Degrees(1, 0) - 270) < 0.01f && std::fabs(streets::Degrees(-1, 0) - 90) < 0.01f, "streets: the degrees of the game: zero is the north and ninety the west");

    Check(streets::Clean("~h~Ocean Drive~s~ ") == "Ocean Drive" && streets::Clean("").empty() && streets::Clean("  \x01 ").empty() && streets::Clean("Calle Ocho\xC3") == "Calle Ocho" && streets::Clean("Ca\xC3\xB1" "a") == "Ca\xC3\xB1" "a" &&
          streets::Clean("Ca\xC3\xB1") == "Ca\xC3\xB1", "names: without the marks of the game, and never half a letter");
    Check(streets::Words(0, 5).empty(), "names: none in another build");

    const std::vector<streets::Area> areas = {{0, 0, 0, 200, 0, 0.5f}, {1000, 0, 0, 30, 0, 0}, {0, 0, 0, 300, 0.4f, -1}};
    streets::Amount n = streets::Around(areas, 0, 0, 0, {-1, -1});
    Check(n.cars == 0 && n.people == 0.5f, "areas: in the middle of two, the one that wants less");
    n = streets::Around(areas, 190, 0, 0, {1, 0.2f});
    Check(n.cars == 0.4f && n.people == 0.2f, "areas: near the edge of one the game goes on making its traffic, for the street outside");
    n = streets::Around(areas, 1000, 0, 0, {-1, 1});
    Check(n.cars == -1 && n.people == 1, "areas: and a small place does not empty the streets around it");
    Check(streets::Bare(areas, 1010, 0, 0, true) && streets::Bare(areas, 1010, 0, 0, false) && !streets::Bare(areas, 1031, 0, 0, true) && streets::Bare(areas, 199, 0, 0, true) && !streets::Bare(areas, 199, 0, 0, false) && !streets::Bare({}, 0, 0, 0, true),
          "areas: what comes into one without traffic is not wanted there");
}

/// The list of icons of the game with one of ours more, in a game that only has that list.
static void PlatesAsIcons() {
    namespace g = plates::game;
    struct Game {
        uint8_t* base = static_cast<uint8_t*>(VirtualAlloc(nullptr, 0x0A000000, MEM_RESERVE, PAGE_NOACCESS));
        uint8_t* At(uintptr_t rva, DWORD how = PAGE_READWRITE) { VirtualAlloc(base + (rva & ~uintptr_t(0xFFF)), 0x2000, MEM_COMMIT, how); return base + rva; }
        ~Game() { VirtualFree(base, 0, MEM_RELEASE); }
    } game;
    const auto memory = +[](uint64_t size) -> void* { return std::calloc(1, size_t(size)); };
    uint8_t* const allocate = game.At(picture::game::kAllocate, PAGE_EXECUTE_READWRITE);
    hook::InlineHook::Jump(allocate, reinterpret_cast<const void*>(memory));

    std::vector<std::vector<uint8_t>> cards(3, std::vector<uint8_t>(g::kCard, 0x11));
    const uint32_t beyond = 0x700, back = 9, none = 0;
    std::memcpy(cards[1].data() + g::kItsFar, &beyond, 4);
    std::memcpy(cards[1].data() + g::kItsBack, &back, 4);
    std::memcpy(cards[0].data() + g::kItsFar, &none, 4);
    std::vector<g::Icon> list = {{beyond, 0, cards[0].data()}, {g::kLike, 0, cards[1].data()}, {0xA0000000u, 0, cards[2].data()}};
    auto** const where = reinterpret_cast<g::Icon**>(game.At(g::kIcons));
    auto* const many = reinterpret_cast<uint32_t*>(game.At(g::kIconCount));
    const uintptr_t base = reinterpret_cast<uintptr_t>(game.base);
    g::Add q{base, 0x1122334455667788ull, 0xABCD, 8, nullptr, 0, 0};
    g::PutIcon(&q);
    Check(q.is == 1 && q.mine == nullptr, "plates: it waits for the icons of the game");
    *where = list.data();
    *many = 3;
    g::PutIcon(&q);
    const g::Icon* const now = *where;
    const auto word = [](const uint8_t* card, size_t at) { uint32_t v = 0; std::memcpy(&v, card + at, 4); return v; };
    Check(q.is == 0 && q.name == 0xA0000001u && now != list.data() && q.mine == now && *many == 5 && std::memcmp(now, list.data(), 3 * sizeof(g::Icon)) == 0 && list.size() == 3, "plates: the game has a copy of its list, with ours behind and the rest where it was");
    const g::Icon* const ours = g::FindIcon(now, 5, q.name);
    const g::Icon* const far_ = ours ? g::FindIcon(now, 5, word(ours->card, g::kItsFar)) : nullptr;
    Check(ours && far_ && far_ != ours && word(ours->card, g::kItsTexture) == 0xABCD && word(far_->card, g::kItsTexture) == 0xABCD && word(ours->card, g::kItsPicture) == 0x55667788 && word(ours->card, g::kItsBack) == 0 && ours->card[0] == 0x11 && word(far_->card, g::kItsFar) == 0,
        "plates: its card says our picture, from near and from far, and nothing behind it");
    Check(g::FindIcon(now, 5, g::kLike)->card == cards[1].data() && word(cards[1].data(), g::kItsBack) == 9 && g::FindIcon(now, 5, 5) == nullptr, "plates: the cards of the game are as they were");
    g::PutIcon(&q);
    Check(q.is == 0 && q.name == 0xA0000003u && *where == now && *many == 7, "plates: the next one goes in the same list");
    *where = list.data();
    g::PutIcon(&q);
    Check(q.is == 3, "plates: if somebody gives the game another list, ours are over");
    std::swap(list[0], list[1]);
    *many = 3;
    q.mine = nullptr;
    g::PutIcon(&q);
    Check(q.is == 2 && *where == list.data(), "plates: a list that is not in order is not touched");

    Check(plates::PlateIcons::MarksLeft(0) == 0 && plates::PlateIcons::MarksLeft(base) == 0, "plates: no marks are left in a game without them");
    std::vector<uint32_t> states = {0x81000000u, 0x01000000u, 0x80000000u, 0x00000000u};
    std::vector<uint8_t> pool(0x40);
    const uint32_t room = 4, full = 0x80000000u;
    const uintptr_t itsStates = reinterpret_cast<uintptr_t>(states.data()), itself = reinterpret_cast<uintptr_t>(pool.data());
    std::memcpy(pool.data() + 0x0C, &room, 4);
    std::memcpy(pool.data() + 0x28, &itsStates, 8);
    std::memcpy(pool.data() + 0x30, &full, 4);
    std::memcpy(game.At(g::kMarks), &itself, 8);
    Check(plates::PlateIcons::MarksLeft(base) == 2, "plates: how many marks the game can still have");
    std::vector<uint8_t> map(0x400);
    const auto put = [&](size_t at, float v) { std::memcpy(map.data() + at, &v, 4); };
    const uint64_t kind = 0x1122334455667788ull;
    std::memcpy(map.data(), &kind, 8);
    put(0x300, -150), put(0x304, 420), put(0x314, 3), put(0x3A0, 12), put(0x3A4, 1.5f);
    plates::View v;
    const bool looks = plates::PlateIcons::Look(map.data(), kind, v);
    Check(looks && v.x == -150 && v.y == 420 && v.closer == 2 && v.most == 8, "plates: where the map looks, and how near");
    plates::View same = v;
    const bool other = plates::PlateIcons::Look(map.data(), 5, same) || plates::PlateIcons::Look(nullptr, 0, same) || plates::PlateIcons::Look(reinterpret_cast<const uint8_t*>(0x10000), 0, same);
    put(0x304, NAN);
    Check(!other && !plates::PlateIcons::Look(map.data(), kind, same) && same.y == 420, "plates: what is not a map any more changes nothing");
    uint32_t name = 0;
    Check(plates::PlateIcons::The().Ready(0) == "wait" && plates::PlateIcons::The().Icon("1", name) == "wait" && name == 0 && !plates::PlateIcons::The().Last(5).zoom, "plates: and before there is a game, it waits");
}

int main() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    Table t(64);
    std::mt19937_64 random(5);
    std::vector<uint64_t> keys;
    for (int i = 0; i < 700; ++i) { keys.push_back(random() & ~uint64_t(0x1F80) | uint64_t(i % 3) << 7); t.Put(keys.back(), i % 7 == 0 ? 0 : 3, uint8_t(i % 4)); }
    bool good = true;
    for (int i = 0; i < 700; ++i) good = good && t.Is(keys[size_t(i)]) == (i % 7 == 0 ? -1 : i % 4);
    Check(good, "parts: each name in its place, also when its row is full, and the ones without pieces are as if they were not");
    good = true;
    for (int i = 0; i < 5000; ++i) good = good && t.Is(random()) == -1;
    Check(good, "parts: a name that is not there");
    Table full(2);
    for (int i = 0; i < 32; ++i) full.Put(uint64_t(i) << 40 | 5, 1, 0);
    Check(full.Is(5) == 0 && full.Is(77) == -1 && city::detail::StateIn(nullptr, 64, 1) == -1 && city::detail::StateIn(full.bytes.data(), 3, 1) == -1 && city::detail::StateIn(full.bytes.data(), 0, 1) == -1, "parts: a full table ends, and one that makes no sense is not read");
    Check(city::StateOf(0, 5) == places::PartIs::Unknown && city::detail::ReadState(0x10000, 5) == -1, "parts: in another build nothing is known");

    const auto box = [](uint64_t model, uint32_t kind, float size, float x) { city::Piece p; p.model = model; p.kind = kind; for (int k = 0; k < 3; ++k) { p.low[k] = (k == 0 ? x : 0) - size; p.high[k] = (k == 0 ? x : 0) + size; } return p; };
    city::Piece all[] = {box(1, 12, 50, 0), box(2, 12, 4, 0), box(3, 5, 0.5f, 0.2f), box(4, city::kPerson, 0.3f, 0), box(5, city::kCar, 0.4f, 0), box(6, 12, 0.1f, 9), box(0, 12, 0.01f, 0)};
    const city::Piece* p = city::Smallest(all, 7, 0, 0, 0);
    Check(p != nullptr && p->model == 3, "pieces: of all the ones that hold the point, the smallest, and not a car nor somebody");
    p = city::Smallest(all, 7, 30, 0, 0);
    Check(p != nullptr && p->model == 1 && city::Smallest(all, 7, 300, 0, 0) == nullptr && city::Smallest(all, 0, 0, 0, 0) == nullptr, "pieces: or the street, or none");
    all[2].high[1] = NAN;
    p = city::Smallest(all, 7, 0, 0, 0);
    Check(p != nullptr && p->model == 2, "pieces: one whose size is no number is left out");
    static city::Piece out[city::kMostPieces];
    Check(city::Find(0, 0, 0, 0, 1, out) == -1 && city::Find(0x10000, NAN, 0, 0, 1, out) == -1 && city::Find(0x10000, 0, 0, 0, 1000, out) == -1, "pieces: nothing is asked of a game that is not this one, nor for a place that cannot be");
    TheStreets();
    PlatesAsIcons();
    std::printf("%s\n", g_failed == 0 ? "ALL OK" : "FAILED");
    return g_failed == 0 ? 0 : 1;
}
