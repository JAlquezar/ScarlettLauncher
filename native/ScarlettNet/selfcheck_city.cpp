// SPDX-License-Identifier: Apache-2.0
// Development tool: how the pieces of the city are read from the memory of the game, with an invented table. Build and run: selfcheck.ps1.
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include "CityParts.h"

#include <cstdio>
#include <random>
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
    std::printf("%s\n", g_failed == 0 ? "ALL OK" : "FAILED");
    return g_failed == 0 ? 0 : 1;
}
