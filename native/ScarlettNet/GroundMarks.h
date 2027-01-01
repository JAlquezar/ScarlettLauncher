// SPDX-License-Identifier: Apache-2.0
// The marks on the ground that a resource draws in every frame, as objects of the game: they have light and a wall hides them, which what the
// plugin draws over the picture does not do. The resource goes on drawing as in FiveM. A mark that stays as it is becomes an object, and it goes
// when nobody draws it any more. What the game does not have, or does not want, is drawn by the plugin.
#pragma once

#include "MapMarks.h"

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

namespace scarlett::ground {

enum class Shape : uint8_t { Cylinder, Arrow };

struct Spec {
    uint32_t owner = 0;
    Shape shape = Shape::Cylinder;
    float at[3]{}, size[3]{1, 1, 1};
    uint32_t colour = 0;  // the hash of its name
    float alpha = 1;
    bool operator==(const Spec& o) const {
        return owner == o.owner && shape == o.shape && colour == o.colour && alpha == o.alpha && std::memcmp(at, o.at, sizeof(at)) == 0 && std::memcmp(size, o.size, sizeof(size)) == 0;
    }
};

/// The kinds of GTA V that look like something of this game.
inline bool ShapeOf(int64_t kind, Shape& shape) {
    if (kind == 1) { shape = Shape::Cylinder; return true; }
    if (kind == 2 || (kind >= 20 && kind <= 22)) { shape = Shape::Arrow; return true; }
    return false;
}

/// The colour of the game for that one, if there is one that looks like it. @param rgb red in the high part
inline uint32_t ColourOf(uint32_t rgb) {
    struct Seen { int r, g, b; marks::Ink ink; };
    static constexpr Seen kSeen[] = {{235, 60, 60, marks::kRed}, {70, 140, 255, marks::kBlue}, {90, 215, 110, marks::kGreen}, {250, 205, 70, marks::kYellow}, {255, 255, 255, marks::kWhite}};
    const int r = int(rgb >> 16 & 255), g = int(rgb >> 8 & 255), b = int(rgb & 255);
    int least = 110 * 110;  // farther than this it would be another colour
    uint32_t best = 0;
    for (const Seen& s : kSeen) {
        const int away = (r - s.r) * (r - s.r) + (g - s.g) * (g - s.g) + (b - s.b) * (b - s.b);
        if (away < least) { least = away; best = marks::kPaints[s.ink].dot; }
    }
    return best;
}

/// The object that the game takes: eight bytes after a multiple of sixteen, because it reads its places of sixteen at a time.
/// Its first word is a table, and the third of that table says what it is.
class Object {
public:
    static Object Model(const Spec& s) {
        Object o(0x5BEAAD65474B79D6ull);
        o.Put(0x08, s.shape == Shape::Arrow ? 0x0C5B4035u : 0x94FDAE17u);
        o.Place(0x18, s.at[0], s.at[1], s.at[2], 0);
        o.Put(0x28, s.colour);
        // Without turning, the arrow lies on the ground. Half a turn more and it points down.
        if (s.shape == Shape::Arrow) o.Place(0x38, 270, 0, 0, 0);
        o.Place(0x48, s.size[0], s.size[1], s.size[2], 1);
        o.Put(0x58, s.alpha);
        return o;
    }
    /// A point of a race, with its light and the metres that are left. The server says who has passed: the game only shows it.
    static Object Point(float x, float y, float z, bool last) {
        Object o(0xE13A804E0E7E7522ull);
        o.Place(0x08, x, y, z, 0);
        o.Put(0x18, uint8_t(last));
        o.Put(0x19, uint8_t(1));
        o.Put(0x1A, uint8_t(1));
        return o;
    }
    Object(const Object& o) : type_(o.type_), bytes_(o.bytes_) {}
    Object& operator=(const Object&) = delete;
    /// For as long as this object lives.
    const void* Get() {
        table_[2] = type_;
        const uint64_t table = reinterpret_cast<uint64_t>(table_);
        std::memcpy(bytes_.data() + 8, &table, sizeof(table));
        return bytes_.data() + 8;
    }

private:
    explicit Object(uint64_t type) : type_(type) {}
    template <typename T>
    void Put(size_t at, T v) { std::memcpy(bytes_.data() + 8 + at, &v, sizeof(v)); }
    void Place(size_t at, float x, float y, float z, float w) { Put(at, x); Put(at + 4, y); Put(at + 8, z); Put(at + 12, w); }

    uint64_t table_[3]{}, type_ = 0;
    alignas(16) std::array<uint8_t, 0x80> bytes_{};
};

class Marks {
public:
    static constexpr size_t kMost = 24;         // of everybody, at once
    static constexpr int kSame = 3;             // frames in a row that it has to be the same: one that moves is drawn
    static constexpr uint64_t kRefused = 5000;  // and the game is not asked again for this long
    static constexpr uint64_t kRenew = 30000;   // the game takes them away with the script that was running when they were made

    /// Once for each time that a resource draws it. @return true if it is there, and nobody has to draw it
    bool Want(const Spec& s, uint64_t now) {
        for (One& o : all_) {
            if (!(o.spec == s)) continue;
            if (o.asked != now) { o.asked = now; ++o.times; }
            return o.handle != 0;
        }
        if (all_.size() < kMost * 2) all_.push_back(One{s, 0, 1, now, now});
        return false;
    }

    /// At the end of a frame. @param make gives the number of a new one, or zero
    template <typename Make, typename Take>
    void Step(uint64_t now, Make&& make, Take&& take) {
        size_t there = 0;
        for (size_t i = all_.size(); i-- > 0;) {
            One& o = all_[i];
            if (o.asked == now || (o.handle == 0 && now < o.refused)) { there += o.handle != 0; continue; }
            if (o.handle != 0) take(o.handle);
            all_.erase(all_.begin() + ptrdiff_t(i));
        }
        int made = 0;
        for (One& o : all_) {
            if (made == 2) break;
            const bool old = o.handle != 0 && now - o.made >= kRenew;
            if (!old && (o.handle != 0 || o.times < kSame || now < o.refused || there >= kMost)) continue;
            ++made;
            const int32_t handle = make(o.spec);
            if (handle == 0) { o.refused = now + kRefused; if (old) o.made = now; continue; }
            if (old) take(o.handle); else ++there;
            o.handle = handle;
            o.made = now;
        }
    }
    template <typename Take>
    void Clear(Take&& take) {
        for (const One& o : all_) if (o.handle != 0) take(o.handle);
        all_.clear();
    }
    size_t There() const { return size_t(std::count_if(all_.begin(), all_.end(), [](const One& o) { return o.handle != 0; })); }

private:
    struct One { Spec spec; int32_t handle = 0; int times = 0; uint64_t asked = 0, made = 0, refused = 0; };
    std::vector<One> all_;
};

}  // namespace scarlett::ground
