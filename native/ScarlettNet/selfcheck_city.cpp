// SPDX-License-Identifier: Apache-2.0
// Development tool: how the pieces of the city are read from the memory of the game, with an invented table. Build and run: selfcheck.ps1.
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include "CityParts.h"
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
    std::vector<uint8_t> store = std::vector<uint8_t>(0xC30 + 4800 * 8);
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
    std::printf("%s\n", g_failed == 0 ? "ALL OK" : "FAILED");
    return g_failed == 0 ? 0 : 1;
}
