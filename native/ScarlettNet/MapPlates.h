// SPDX-License-Identifier: Apache-2.0
// Small plates with letters on the big map of the game: the postal codes of a city. A resource may have thousands. Here is which ones are seen,
// by how near the map is, and the drawing of each one. Nothing of the game is here: PlateIcons.h makes them icons of its map, and
// ScriptWorldPlates.h puts them on it.
#pragma once

#include "PictureFile.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace scarlett::plates {

inline constexpr size_t kMostOfOne = 10000;   // that a resource may say
inline constexpr size_t kMostShown = 200;    // on the map at the same time, of all the resources: each one is a mark of the game
inline constexpr size_t kMostLetters = 5;
inline constexpr float kApart = 1024.0f;     // metres between two of them with the map as far as it goes
inline constexpr float kAsClose = 0.95f;     // of the nearest that the map goes: from there on all of them are seen

/// Two styles of the marks of the game. With the first, the map shows the icon also from far away; the second leaves the picture with its own colours.
inline constexpr uint32_t kStyle = 0x63B83205, kPlain = 0x3D9C88B0;

struct Plate { float x = 0, y = 0; std::string text; };

/// The big map as the player has it. Closer is how many times nearer than as far as it goes, most the nearest that it can be, and ago the
/// milliseconds since it was moved. Without zoom nothing of it is known.
struct View { float x = 0, y = 0, closer = 1, most = 0; bool zoom = false; uint64_t ago = 0; };

// ---- which ones are seen

/// Metres between them for that view: half each time that the map is twice as near, so that the ones of before go on there. Zero: all.
inline float Gap(const View& v, float apart) {
    if (!(apart > 0)) return 0;
    if (!v.zoom || !(v.closer > 1)) return apart;
    if (v.most > 1 && v.closer >= v.most * kAsClose) return 0;
    return std::ldexp(apart, -int((std::min)(std::floor(std::log2(v.closer) + 0.01f), 16.0f)));
}

/// One for each square of that side and not two that touch each other, the same ones from wherever it is looked at. It is the nearest to a corner:
/// the one of a square is then also the one of a square half as big, and it stays when the map comes nearer.
inline std::vector<uint32_t> Thin(const std::vector<Plate>& all, float gap) {
    std::vector<uint32_t> out;
    if (!(gap > 0)) {
        for (uint32_t i = 0; i < all.size(); ++i) out.push_back(i);
        return out;
    }
    std::map<std::pair<int, int>, std::pair<int, uint32_t>> best;  // in whole metres: of two at the same distance, the first of the list
    for (uint32_t i = 0; i < all.size(); ++i) {
        const float column = std::floor(all[i].x / gap), row = std::floor(all[i].y / gap);
        const int far_ = int(std::hypot(all[i].x - column * gap, all[i].y - row * gap));
        const auto put = best.emplace(std::make_pair(int(column), int(row)), std::make_pair(far_, i));
        if (!put.second && far_ < put.first->second.first) put.first->second = {far_, i};
    }
    std::map<std::pair<int, int>, uint32_t> taken;
    for (const auto& one : best) {
        const Plate& p = all[one.second.second];
        bool room = true;
        for (int i = 0; i < 9 && room; ++i) {
            const auto other = taken.find({one.first.first + i % 3 - 1, one.first.second + i / 3 - 1});
            room = other == taken.end() || std::hypot(all[other->second].x - p.x, all[other->second].y - p.y) >= gap * 0.6f;
        }
        if (!room) continue;
        taken[one.first] = one.second.second;
        out.push_back(one.second.second);
    }
    return out;
}

/// Of those, the ones that are nearest to what the player looks at.
inline std::vector<uint32_t> Nearest(const std::vector<Plate>& all, std::vector<uint32_t> which, float x, float y, size_t most) {
    const auto far_ = [&](uint32_t i) { const float dx = all[i].x - x, dy = all[i].y - y; return dx * dx + dy * dy; };
    const auto nearer = [&](uint32_t a, uint32_t b) { const float p = far_(a), q = far_(b); return p != q ? p < q : a < b; };
    if (which.size() > most) { std::nth_element(which.begin(), which.begin() + std::ptrdiff_t(most), which.end(), nearer); which.resize(most); }
    std::sort(which.begin(), which.end(), nearer);
    return which;
}

/// What a resource wants, and which ones of it are seen. It is only worked out again when something changed enough to be noticed.
class Board {
public:
    void Set(std::vector<Plate> all, float apart) { all_ = std::move(all); apart_ = apart; gap_ = -1; }
    const std::vector<Plate>& All() const { return all_; }

    /// @return true if they are not the ones of before
    bool Look(const View& v, size_t most) {
        const float gap = Gap(v, apart_), moved = std::hypot(v.x - x_, v.y - y_);
        if (gap == gap_ && most == most_ && moved < (gap > 0 ? gap * 0.5f : 64.0f)) return false;
        if (gap != gap_) thin_ = Thin(all_, gap);
        gap_ = gap;
        most_ = most;
        x_ = v.x;
        y_ = v.y;
        seen_ = Nearest(all_, thin_, x_, y_, most);
        return true;
    }
    /// The nearest to the middle of the map first.
    const std::vector<uint32_t>& Seen() const { return seen_; }

private:
    std::vector<Plate> all_;
    std::vector<uint32_t> thin_, seen_;
    float apart_ = kApart, gap_ = -1, x_ = 0, y_ = 0;
    size_t most_ = 0;
};

// ---- the drawing

namespace detail {

/// Each letter as the lines of a pen on a sheet four wide and six high: a column and a row for each point, and a bar lifts the pen.
inline const char* Strokes(char c) {
    static constexpr const char* kDigits[10] = {
        "1030414536160501" "10", "11202616" "36", "0110304142" "0646", "01103041423313|3344453616" "05", "300444|3236",
        "400002324345361605", "413010010516364544330" "4", "004016", "1030414233130201" "10|130405163645" "4433", "05163645413010010213" "3342"};
    static constexpr const char* kLetters[26] = {
        "0602204246|0444", "000636454433|0333424130" "00", "4130100105163645", "00062644422000", "40000646|0333", "400006|0333", "41301001051636454323", "0006|4046|0343", "1030|2026|1636",
        "4045361605", "0006|400346", "000646", "0600234046", "06004640", "103041453616050110", "06003041423303", "103041453616050110|2446", "06003041423303|2346", "4130100102133344453616" "05",
        "0040|2026", "000516364540", "002640", "0016233640", "0046|4006", "002340|2326", "00400646"};
    return c >= '0' && c <= '9' ? kDigits[c - '0'] : c >= 'A' && c <= 'Z' ? kLetters[c - 'A'] : c == '-' ? "0343" : nullptr;
}

/// From a point to a line between two.
inline float Away(float x, float y, float ax, float ay, float bx, float by) {
    const float dx = bx - ax, dy = by - ay, length = dx * dx + dy * dy;
    const float t = length > 0 ? std::clamp(((x - ax) * dx + (y - ay) * dy) / length, 0.0f, 1.0f) : 0;
    return std::hypot(x - ax - t * dx, y - ay - t * dy);
}

}  // namespace detail

/// Up to five digits, letters without accents or a dash. In capitals.
inline bool Good(std::string& text) {
    if (text.empty() || text.size() > kMostLetters) return false;
    for (char& c : text) {
        if (c >= 'a' && c <= 'z') c = char(c - 'a' + 'A');
        if (!detail::Strokes(c)) return false;
    }
    return true;
}

inline constexpr uint32_t kSide = 64;

/// Light letters on a dark plate with round corners, clear around it.
inline picture::Image Draw(const std::string& text) {
    constexpr float kMiddle = kSide / 2.0f, kGap = 1.55f, kNarrow = 0.74f, kPen = 0.62f;  // the last three in squares of the sheet of a letter
    const float letters = float(text.size()), wide = letters * 4 * kNarrow + (letters - 1) * kGap;
    const float k = (std::min)(50.0f / (wide + 2 * kPen), 3.4f), left = kMiddle - wide * k / 2, top = kMiddle - 3 * k;
    const float halfWide = wide * k / 2 + kPen * k + 4.5f, halfHigh = 3 * k + kPen * k + 4.5f, round = 6;
    struct Line { float ax, ay, bx, by; };
    std::vector<Line> pen;
    for (size_t i = 0; i < text.size(); ++i) {
        const auto at = [&](const char* p) { return std::make_pair(left + (float(i) * (4 * kNarrow + kGap) + float(p[0] - '0') * kNarrow) * k, top + float(p[1] - '0') * k); };
        const char* from = nullptr;
        for (const char* p = detail::Strokes(text[i]); p && *p != 0;) {
            if (*p == '|') { from = nullptr; ++p; continue; }
            if (from) { const auto a = at(from), b = at(p); pen.push_back({a.first, a.second, b.first, b.second}); }
            from = p;
            p += 2;
        }
    }
    picture::Image out;
    out.width = out.height = kSide;
    out.rgba.reserve(size_t(kSide) * kSide * 4);
    for (uint32_t row = 0; row < kSide; ++row) for (uint32_t column = 0; column < kSide; ++column) {
        const float x = float(column) + 0.5f, y = float(row) + 0.5f;
        const float dx = (std::max)(std::fabs(x - kMiddle) - halfWide + round, 0.0f), dy = (std::max)(std::fabs(y - kMiddle) - halfHigh + round, 0.0f);
        const float in = round - std::hypot(dx, dy);  // how far inside of the plate
        float ink = 1e9f;
        for (const Line& l : pen) ink = (std::min)(ink, detail::Away(x, y, l.ax, l.ay, l.bx, l.by));
        const float light = (std::max)(std::clamp(kPen * k - ink + 0.5f, 0.0f, 1.0f), 0.55f * std::clamp(2.2f - in, 0.0f, 1.0f));  // the letters, and a thin edge
        const auto mix = [light](float dark, float clear) { return uint8_t(dark + (clear - dark) * light + 0.5f); };
        out.rgba.push_back(mix(18, 244));
        out.rgba.push_back(mix(22, 246));
        out.rgba.push_back(mix(38, 252));
        out.rgba.push_back(uint8_t(std::clamp(in + 0.5f, 0.0f, 1.0f) * 255 + 0.5f));
    }
    return out;
}

}  // namespace scarlett::plates
