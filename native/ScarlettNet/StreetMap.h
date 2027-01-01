// SPDX-License-Identifier: Apache-2.0
// The streets as the game keeps them: points joined by lanes, in squares of 512 metres that come and go with the player, and the words of
// the game for a label, which is what the name of a street is. Nothing is written. Build 1.0.2.1: in another one there are no streets.
//
// The function of the game that looks for the nearest point gives up at 50 metres. Here the squares are read one by one, with the same
// rules about which points count, and the limit is the one of whoever asks.
#pragma once

#include "GameAbi.h"
#include "Streets.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace scarlett::streets {

namespace detail {

inline constexpr uint32_t kAcross = 60, kDown = 80, kNobody = 0xFFFF;
inline constexpr float kSquare = 512.0f, kWest = -15360.0f, kSouth = -20480.0f;
/// Also of the store: the file of each square of the whole map, and how many there are. Those squares go in groups if the third one is not zero.
inline constexpr size_t kFiles = 0x12B548, kFilesCount = 0x13004C, kFilesInGroups = 0x131F18;
inline constexpr uint32_t kNoFile = 0x3FFFFF;
/// Of the store: a pointer for each square. Of a square: its points, how many, and its lanes. Of a point: 52 bytes. Of a lane: 32.
inline constexpr size_t kSquares = 0xC30, kPointBytes = 0x34, kLaneBytes = 0x20;
inline constexpr uint32_t kNotForCars = 0x48;  // the marks of a point that the search of the game leaves out

inline bool Peek(uintptr_t from, void* to, size_t size) noexcept {
    if (from < 0x10000) return false;
    __try { std::memcpy(to, reinterpret_cast<const void*>(from), size); return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
template <class T> T Field(const uint8_t* at) { T v{}; std::memcpy(&v, at, sizeof(v)); return v; }

struct Square { uintptr_t points = 0, lanes = 0; uint32_t count = 0; };

inline uint32_t Column(float x) { return uint32_t(std::clamp((x - kWest) / kSquare, 0.0f, float(kAcross - 1))); }
inline uint32_t RowOf(float y) { return uint32_t(std::clamp((y - kSouth) / kSquare, 0.0f, float(kDown - 1))); }

}  // namespace detail

/// What there is now around the player. It is read again each time: the squares come and go.
class Book {
public:
    explicit Book(uintptr_t store) : store_(store) {}

    /// The nearest first.
    std::vector<Point> Near(float x, float y, float z, float metres, size_t most) const {
        std::vector<Point> out;
        if (store_ == 0 || most == 0 || !(metres > 0) || !std::isfinite(x + y + z + metres)) return out;
        std::vector<uint8_t> raw;
        for (uint32_t row = detail::RowOf(y - metres); row <= detail::RowOf(y + metres); ++row) {
            for (uint32_t column = detail::Column(x - metres); column <= detail::Column(x + metres); ++column) {
                detail::Square s;
                if (!Open(row * detail::kAcross + column, s)) continue;
                raw.resize(s.count * detail::kPointBytes);
                if (!detail::Peek(s.points, raw.data(), raw.size())) continue;
                for (uint32_t i = 0; i < s.count; ++i) {
                    const uint8_t* const at = raw.data() + i * detail::kPointBytes;
                    if ((detail::Field<uint32_t>(at + 0x0C) & detail::kNotForCars) != 0) continue;
                    Point p{detail::Field<float>(at), detail::Field<float>(at + 4), detail::Field<float>(at + 8), detail::Field<uint32_t>(at + 0x14), 0};
                    const float dx = p.x - x, dy = p.y - y, dz = p.z - z;
                    p.metres = std::sqrt(dx * dx + dy * dy + dz * dz);
                    if (p.metres <= metres) out.push_back(p);  // and not when it is no number
                }
            }
        }
        const auto nearer = [](const Point& a, const Point& b) { return a.metres != b.metres ? a.metres < b.metres : a.id < b.id; };
        if (out.size() > most) { std::nth_element(out.begin(), out.begin() + std::ptrdiff_t(most), out.end(), nearer); out.resize(most); }
        std::sort(out.begin(), out.end(), nearer);
        return out;
    }

    /// Cells from the south west, by rows: '1' a street goes through that one, '0' there are none in its square, '.' there are, but not in that
    /// cell, '?' there are, and the square is not loaded now. So '0' is the same for everybody, wherever they are. Nothing in another build, or
    /// if the game keeps them in another way.
    std::string Grid(double x, double y, double cell, uint32_t across, uint32_t down) const {
        constexpr size_t kAll = size_t(detail::kAcross) * detail::kDown;
        std::vector<uint32_t> files(kAll);
        uint32_t count = 0;
        uint8_t groups = 1;
        if (store_ == 0 || !(cell > 0) || across == 0 || down == 0 || !std::isfinite(x + y + cell) || !detail::Peek(store_ + detail::kFilesInGroups, &groups, 1) || groups != 0 ||
            !detail::Peek(store_ + detail::kFilesCount, &count, sizeof(count)) || count == 0 || count > kAll || !detail::Peek(store_ + detail::kFiles, files.data(), kAll * sizeof(uint32_t))) return {};
        std::string out(size_t(across) * down, '0');
        const auto cells = [&](double from, double origin, uint32_t most, int64_t& first, int64_t& last) {
            first = (std::max)(int64_t(std::floor((from - origin) / cell)), int64_t(0));
            last = (std::min)(int64_t(std::ceil((from + detail::kSquare - origin) / cell)), int64_t(most));
        };
        std::vector<uint8_t> raw;
        for (uint32_t number = 0; number < kAll; ++number) {
            if ((files[number] & detail::kNoFile) == detail::kNoFile) continue;
            int64_t left = 0, right = 0, low = 0, high = 0;
            cells(detail::kWest + double(number % detail::kAcross) * detail::kSquare, x, across, left, right);
            cells(detail::kSouth + double(number / detail::kAcross) * detail::kSquare, y, down, low, high);
            if (left >= right || low >= high) continue;
            detail::Square s;
            const bool open = Open(number, s);
            if (open) raw.resize(s.count * detail::kPointBytes);
            const bool read = open && detail::Peek(s.points, raw.data(), raw.size());
            for (int64_t r = low; r < high; ++r) for (int64_t c = left; c < right; ++c) if (char& it = out[size_t(r * across + c)]; it != '1' && it != '?') it = read ? '.' : '?';
            if (!read) continue;
            for (uint32_t i = 0; i < s.count; ++i) {
                const uint8_t* const at = raw.data() + i * detail::kPointBytes;
                const double c = std::floor((detail::Field<float>(at) - x) / cell), r = std::floor((detail::Field<float>(at + 4) - y) / cell);
                if ((detail::Field<uint32_t>(at + 0x0C) & detail::kNotForCars) == 0 && c >= 0 && r >= 0 && c < across && r < down) out[size_t(r) * across + size_t(c)] = '1';
            }
        }
        return out;
    }

    /// False when its square is not loaded.
    bool Find(uint32_t id, Point& out) const {
        uint8_t raw[detail::kPointBytes];
        detail::Square s;
        if (!Read(id, s, raw)) return false;
        out = {detail::Field<float>(raw), detail::Field<float>(raw + 4), detail::Field<float>(raw + 8), id, 0};
        return std::isfinite(out.x + out.y + out.z);
    }

    /// Of all the ways out of a point, the one that goes most like (dx, dy): in a street of two directions there are at least two.
    Way From(uint32_t id, float dx, float dy) const {
        uint8_t raw[detail::kPointBytes];
        detail::Square s;
        Way best;
        if (!Read(id, s, raw) || s.lanes == 0) return best;
        const float x = detail::Field<float>(raw), y = detail::Field<float>(raw + 4);
        const int first = detail::Field<int16_t>(raw + 0x26), count = raw[0x2C];
        int rank = 0;
        float like = 0;
        for (int i = first; i < first + count; ++i) {
            uint8_t lane[detail::kLaneBytes];
            Point other;
            if (i < 0 || !detail::Peek(s.lanes + size_t(i) * detail::kLaneBytes, lane, sizeof(lane)) || !Find(detail::Field<uint32_t>(lane + 4), other)) continue;
            const int in = lane[0x1A], go = lane[0x1B];
            if (in + go == 0) continue;
            // At the end of a street of one direction there is no way out: then, the way that the ones who arrive bring.
            float ox = other.x - x, oy = other.y - y;
            if (go == 0) { ox = -ox; oy = -oy; }
            const float length = std::sqrt(ox * ox + oy * oy);
            if (!(length > 0.01f)) continue;
            const int worth = (go != 0 ? 2 : 0) + ((lane[0x14] & 4) == 0 ? 1 : 0) + 1;  // with that mark it is a short cut, not the street
            const float same = (ox * dx + oy * dy) / length;
            if (worth < rank || (worth == rank && same <= like)) continue;
            rank = worth;
            like = same;
            best = {true, Degrees(ox, oy), in + go};
        }
        return best;
    }

private:
    bool Open(uint32_t number, detail::Square& out) const {
        uint8_t raw[0x18];
        uintptr_t at = 0;
        if (number >= detail::kAcross * detail::kDown || !detail::Peek(store_ + detail::kSquares + size_t(number) * 8, &at, sizeof(at)) || !detail::Peek(at, raw, sizeof(raw))) return false;
        out = {detail::Field<uintptr_t>(raw), detail::Field<uintptr_t>(raw + 0x10), detail::Field<uint16_t>(raw + 8)};
        return out.points != 0 && out.count != 0;
    }
    bool Read(uint32_t id, detail::Square& s, uint8_t (&raw)[detail::kPointBytes]) const {
        const uint32_t number = id & 0xFFFF, i = id >> 16;
        return store_ != 0 && number != detail::kNobody && Open(number, s) && i < s.count && detail::Peek(s.points + size_t(i) * detail::kPointBytes, raw, sizeof(raw));
    }

    uintptr_t store_ = 0;
};

namespace detail {

constexpr uintptr_t kWritesFile = 0x0165D13A;  // where the game says that a square has no file
constexpr uintptr_t kStore = 0x0A9E88C0, kTakesStore = 0x018102AC, kTakesSquare = 0x01810448, kTakesPoint = 0x01810482;
constexpr uintptr_t kHasWords = 0x01CD5270, kWords = 0x0375D280, kWordsLock = 0x0AB444B8;
constexpr size_t kMostWords = 128;

/// How the game itself reaches a point.
inline bool StreetsAreThere(uintptr_t base) {
    static const bool there = [base] {
        static constexpr uint8_t store[] = {0x4C, 0x8B, 0x35, 0x0D, 0x86, 0x1D, 0x09}, square[] = {0x48, 0x8B, 0x84, 0xC1, 0x30, 0x0C, 0x00, 0x00}, point[] = {0x48, 0x6B, 0xC9, 0x34};
        static constexpr uint8_t file[] = {0x89, 0x84, 0xBE, 0x48, 0xB5, 0x12, 0x00, 0xF7, 0xD0, 0x25, 0xFF, 0xFF, 0x3F, 0x00};
        return base != 0 && abi::MatchesPrologue(base, kWritesFile, file, sizeof(file)) && abi::MatchesPrologue(base, kTakesStore, store, sizeof(store)) && abi::MatchesPrologue(base, kTakesSquare, square, sizeof(square)) &&
               abi::MatchesPrologue(base, kTakesPoint, point, sizeof(point));
    }();
    return there;
}
/// The function that DOES_TEXT_LABEL_EXIST calls: what it gives are the words, and the native only says whether there are any.
inline bool WordsAreThere(uintptr_t base) {
    static const bool there = [base] {
        static constexpr uint8_t has[] = {0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x30, 0x48, 0x8D, 0x3D, 0x3A, 0xF2, 0xE6, 0x08};
        static constexpr uint8_t words[] = {0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x40, 0x45, 0x31, 0xC9, 0x31, 0xF6, 0xE8, 0x3F, 0xAE, 0xFF, 0xFF};
        return base != 0 && abi::MatchesPrologue(base, kHasWords, has, sizeof(has)) && abi::MatchesPrologue(base, kWords, words, sizeof(words));
    }();
    return there;
}

struct Asked { uintptr_t base; uint32_t label; char text[kMostWords + 1]; };
inline void __fastcall Fetch(void* at) {
    Asked& q = *static_cast<Asked*>(at);
    void* const gate = reinterpret_cast<void*>(q.base + kWordsLock);
    uint64_t any = 0xFFFFFFFF00000000ull;  // of any of the tables of texts
    reinterpret_cast<void(__fastcall*)(void*)>(q.base + abi::kRvaScriptMutexLock)(gate);
    const char* const words = reinterpret_cast<const char*(__fastcall*)(uint64_t*, uint32_t, bool)>(q.base + kWords)(&any, q.label, true);
    for (size_t i = 0; words != nullptr && i < kMostWords && Peek(reinterpret_cast<uintptr_t>(words) + i, q.text + i, 1) && q.text[i] != 0; ++i) {}
    reinterpret_cast<void(__fastcall*)(void*)>(q.base + abi::kRvaScriptMutexUnlock)(gate);
}

}  // namespace detail

/// Without the marks of the game between two ~, without what is no letter, and without half a letter at the end.
inline std::string Clean(const char* text) {
    std::string out;
    bool mark = false;
    for (const char* c = text; *c != 0; ++c) {
        if (*c == '~') { mark = !mark; continue; }
        if (!mark && static_cast<unsigned char>(*c) >= 0x20) out += *c;
    }
    size_t whole = out.size();
    while (whole > 0 && (static_cast<unsigned char>(out[whole - 1]) & 0xC0) == 0x80) --whole;
    if (whole > 0) {
        const unsigned char lead = static_cast<unsigned char>(out[whole - 1]);
        const size_t needs = lead >= 0xF0 ? 3 : lead >= 0xE0 ? 2 : lead >= 0xC0 ? 1 : 0;
        if (out.size() - whole != needs) out.resize(whole - 1);
    } else out.clear();
    const size_t from = out.find_first_not_of(' '), to = out.find_last_not_of(' ');
    return from == std::string::npos ? std::string() : out.substr(from, to - from + 1);
}

/// The streets of the game, or an empty book.
inline Book TheBook(uintptr_t base) {
    uintptr_t store = 0;
    return Book(detail::StreetsAreThere(base) && detail::Peek(base + detail::kStore, &store, sizeof(store)) ? store : 0);
}

/// What the game writes for a label, in the language of the player. Nothing when it has no words for it.
inline std::string Words(uintptr_t base, uint32_t label) {
    if (label == 0 || !detail::WordsAreThere(base)) return {};
    detail::Asked q{base, label, {}};
    const uint64_t args[1] = {label};
    return calls::Run(detail::kWords, &detail::Fetch, &q, args, 1, false) ? Clean(q.text) : std::string();
}

}  // namespace scarlett::streets
