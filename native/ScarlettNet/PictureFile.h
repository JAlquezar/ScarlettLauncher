// SPDX-License-Identifier: Apache-2.0
// Reads the drawings of the resources: PNG files, up to 512 points each side. They come from a server, so nothing in them is believed: how
// much they fill is known from their first bytes, before anything is unpacked, and what does not add up is not a drawing.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

namespace scarlett::picture {

inline constexpr size_t kMostBytes = 512 * 1024;
inline constexpr uint32_t kMostSide = 512, kLeastSide = 8;

struct Image {
    uint32_t width = 0, height = 0;
    std::vector<uint8_t> rgba;  // one row after another
    uint64_t id = 0;            // the same drawing has the same one, in any file
};

namespace detail {

inline uint32_t Big(const uint8_t* p) { return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3]; }

inline uint32_t Crc(const uint8_t* p, size_t n) {
    static const std::array<uint32_t, 256> table = [] {
        std::array<uint32_t, 256> t{};
        for (uint32_t i = 0; i < 256; ++i) { uint32_t c = i; for (int k = 0; k < 8; ++k) c = (c & 1) != 0 ? 0xEDB88320u ^ c >> 1 : c >> 1; t[i] = c; }
        return t;
    }();
    uint32_t c = 0xFFFFFFFFu;
    for (size_t i = 0; i < n; ++i) c = table[(c ^ p[i]) & 0xFF] ^ c >> 8;
    return ~c;
}

/// Words of up to 15 bits. For each length, where its words end when all of them are written to the left in 15 bits.
struct Words {
    uint16_t ends[16]{}, first[16]{}, skip[16]{}, symbols[288]{};

    /// @return false if the lengths ask for more words than there are, or leave some without a meaning
    bool Make(const uint8_t* lengths, int n) {
        int of[16]{}, used = 0;
        for (int i = 0; i < n; ++i) if (lengths[i] != 0) { ++of[lengths[i]]; ++used; }
        uint32_t word = 0;
        uint16_t before = 0, places[16]{};
        for (int l = 1; l < 16; ++l) {
            first[l] = uint16_t(word << (15 - l));
            word += uint32_t(of[l]);
            if (word > 1u << l) return false;
            ends[l] = uint16_t((std::min)(word << (15 - l), 0x8000u));
            skip[l] = places[l] = before;
            before = uint16_t(before + of[l]);
            word <<= 1;
        }
        for (int i = 0; i < n; ++i) if (lengths[i] != 0) symbols[places[lengths[i]]++] = uint16_t(i);
        return word == 1u << 16 || used <= 1;  // a single word, or none, is allowed to leave the rest empty
    }
};

/// What a file of the kind of ZIP has inside, when it is known how much it is: not a byte more and not one less.
class Unpack {
public:
    Unpack(const uint8_t* data, size_t n, uint8_t* out, size_t size) : in_(data), end_(data + n), out_(out), size_(size) {}

    bool All() {
        bool last = false;
        while (!last) {
            last = Bits(1) != 0;
            switch (Bits(2)) {
                case 0: if (!Plain()) return false; break;
                case 1: if (!Usual()) return false; break;
                case 2: if (!Own()) return false; break;
                default: return false;
            }
            if (bad_) return false;
        }
        return at_ == size_;
    }

private:
    uint32_t Bits(int n) {
        while (have_ < n) {
            if (in_ == end_) { if (++past_ > 4) bad_ = true; } else bits_ |= uint64_t(*in_++) << have_;
            have_ += 8;
        }
        const uint32_t v = uint32_t(bits_ & ((uint64_t(1) << n) - 1));
        bits_ >>= n;
        have_ -= n;
        return v;
    }
    int Word(const Words& w) {
        while (have_ < 15) {
            if (in_ == end_) { if (++past_ > 4) { bad_ = true; return -1; } } else bits_ |= uint64_t(*in_++) << have_;
            have_ += 8;
        }
        uint32_t turned = 0;
        for (uint32_t i = 0, b = uint32_t(bits_); i < 15; ++i, b >>= 1) turned = turned << 1 | (b & 1);
        for (int l = 1; l < 16; ++l) {
            if (turned >= w.ends[l] || turned < w.first[l]) continue;
            bits_ >>= l;
            have_ -= l;
            return w.symbols[w.skip[l] + ((turned - w.first[l]) >> (15 - l))];
        }
        bad_ = true;
        return -1;
    }
    bool Plain() {
        bits_ >>= have_ % 8;
        have_ -= have_ % 8;
        const uint32_t n = Bits(16), check = Bits(16);
        if (bad_ || (n ^ check) != 0xFFFF || n > size_ - at_) return false;
        uint32_t left = n;
        for (; left > 0 && have_ >= 8; --left) out_[at_++] = uint8_t(Bits(8));
        if (left > size_t(end_ - in_)) return false;
        if (left > 0) std::memcpy(out_ + at_, in_, left);
        in_ += left;
        at_ += left;
        return true;
    }
    bool Usual() {
        uint8_t l[288], d[30];
        for (int i = 0; i < 288; ++i) l[i] = uint8_t(i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8);
        std::memset(d, 5, sizeof(d));
        Words letters, back;
        letters.Make(l, 288);
        back.Make(d, 30);  // two of its words mean nothing, and nobody writes them
        return Body(letters, back);
    }
    bool Own() {
        static constexpr uint8_t order[] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
        const int nl = int(Bits(5)) + 257, nd = int(Bits(5)) + 1, nc = int(Bits(4)) + 4;
        uint8_t l[320]{}, c[19]{};
        if (nl > 286 || nd > 30) return false;
        for (int i = 0; i < nc; ++i) c[order[i]] = uint8_t(Bits(3));
        Words how, letters, back;
        if (bad_ || !how.Make(c, 19)) return false;
        for (int i = 0; i < nl + nd;) {
            const int s = Word(how);
            if (s < 0 || bad_) return false;
            if (s < 16) { l[i++] = uint8_t(s); continue; }
            if (s == 16 && i == 0) return false;
            const uint8_t again = s == 16 ? l[i - 1] : uint8_t(0);
            int n = s == 16 ? 3 + int(Bits(2)) : s == 17 ? 3 + int(Bits(3)) : 11 + int(Bits(7));
            if (i + n > nl + nd) return false;
            while (n-- > 0) l[i++] = again;
        }
        if (l[256] == 0 || !letters.Make(l, nl) || !back.Make(l + nl, nd)) return false;
        return Body(letters, back);
    }
    bool Body(const Words& letters, const Words& back) {
        static constexpr uint16_t from[] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
        static constexpr uint8_t more[] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
        for (;;) {
            const int s = Word(letters);
            if (s < 0 || bad_) return false;
            if (s == 256) return true;
            if (s < 256) { if (at_ == size_) return false; out_[at_++] = uint8_t(s); continue; }
            if (s > 285) return false;
            size_t n = from[s - 257] + Bits(more[s - 257]);
            const int d = Word(back);
            if (d < 0 || d > 29) return false;
            const int extra = d < 4 ? 0 : d / 2 - 1;
            const size_t away = d < 4 ? size_t(d) + 1 : (size_t(2 + d % 2) << extra) + 1 + Bits(extra);
            if (bad_ || away > at_ || n > size_ - at_) return false;
            for (; n > 0; --n, ++at_) out_[at_] = out_[at_ - away];
        }
    }

    const uint8_t *in_, *end_;
    uint8_t* out_;
    size_t size_, at_ = 0;
    uint64_t bits_ = 0;
    int have_ = 0, past_ = 0;
    bool bad_ = false;
};

}  // namespace detail

/// @return why it is not a drawing that can be used, or nothing if `out` has it
inline const char* Read(const uint8_t* data, size_t n, Image& out) {
    static constexpr uint8_t kSign[] = {0x89, 'P', 'N', 'G', 13, 10, 26, 10};
    if (n > kMostBytes) return "it is bigger than 512 KB";
    if (n < 8 || std::memcmp(data, kSign, 8) != 0) return "it is not a PNG";
    uint32_t w = 0, h = 0, depth = 0, kind = 0, colours = 0, clears = 0;
    std::vector<uint8_t> packed;
    const uint8_t *palette = nullptr, *clear = nullptr;
    bool ended = false;
    for (size_t at = 8; !ended;) {
        if (n - at < 12) return "it is cut short";
        const uint32_t size = detail::Big(data + at);
        if (size > n - at - 12) return "it is cut short";
        const uint8_t *const name = data + at + 4, *const body = name + 4;
        if (detail::Crc(name, size_t(size) + 4) != detail::Big(body + size)) return "it is broken";
        const auto is = [&](const char* s) { return std::memcmp(name, s, 4) == 0; };
        if (w == 0) {
            if (!is("IHDR") || size != 13) return "it is not a PNG";
            w = detail::Big(body);
            h = detail::Big(body + 4);
            depth = body[8];
            kind = body[9];
            if (w < kLeastSide || h < kLeastSide || w > kMostSide || h > kMostSide) return "each side goes from 8 to 512 points";
            const bool deep = depth == 8 || depth == 16, thin = depth == 1 || depth == 2 || depth == 4;
            if (!(kind == 0 ? deep || thin : kind == 3 ? depth == 8 || thin : (kind == 2 || kind == 4 || kind == 6) && deep) || body[10] != 0 || body[11] != 0) return "it is not a PNG";
            if (body[12] != 0) return "it is saved in turns (interlaced): save it without that";
        }
        else if (is("IHDR")) return "it is broken";
        else if (is("PLTE")) { if (size == 0 || size > 768 || size % 3 != 0 || palette) return "its colours are broken"; palette = body; colours = size / 3; }
        else if (is("tRNS")) { if (size > 256) return "its colours are broken"; clear = body; clears = size; }
        else if (is("IDAT")) packed.insert(packed.end(), body, body + size);
        else if (is("IEND")) ended = true;
        else if ((name[0] & 0x20) == 0) return "it needs something that is not known here";
        at += size_t(size) + 12;
    }
    if (kind == 3 && !palette) return "its colours are broken";
    if (packed.size() < 7 || (packed[0] & 0x0F) != 8 || (packed[0] << 8 | packed[1]) % 31 != 0 || (packed[1] & 0x20) != 0) return "it is broken";
    const uint32_t parts = kind == 2 ? 3 : kind == 4 ? 2 : kind == 6 ? 4 : 1;
    const size_t line = (size_t(w) * parts * depth + 7) / 8, step = (std::max)(size_t(1), size_t(parts) * depth / 8);
    std::vector<uint8_t> rows((line + 1) * h);
    if (!detail::Unpack(packed.data() + 2, packed.size() - 6, rows.data(), rows.size()).All()) return "it is broken";
    uint32_t a = 1, b = 0;
    for (const uint8_t v : rows) { a = (a + v) % 65521; b = (b + a) % 65521; }
    if ((b << 16 | a) != detail::Big(packed.data() + packed.size() - 4)) return "it is broken";

    for (uint32_t y = 0; y < h; ++y) {  // each row says the difference with what is beside it
        uint8_t* const row = rows.data() + y * (line + 1) + 1;
        const uint8_t* const up = y == 0 ? nullptr : row - line - 1;
        const uint8_t how = row[-1];
        if (how > 4) return "it is broken";
        for (size_t i = 0; i < line; ++i) {
            const int l = i >= step ? row[i - step] : 0, u = up ? up[i] : 0, c = up && i >= step ? up[i - step] : 0;
            int add = how == 1 ? l : how == 2 ? u : how == 3 ? (l + u) / 2 : 0;
            if (how == 4) { const int dl = std::abs(u - c), du = std::abs(l - c), dc = std::abs(l + u - 2 * c); add = dl <= du && dl <= dc ? l : du <= dc ? u : c; }
            row[i] = uint8_t(row[i] + add);
        }
    }
    Image got;
    got.width = w;
    got.height = h;
    got.rgba.resize(size_t(w) * h * 4);
    for (uint32_t y = 0; y < h; ++y) {
        const uint8_t* const row = rows.data() + y * (line + 1) + 1;
        uint8_t* to = got.rgba.data() + size_t(y) * w * 4;
        for (uint32_t x = 0; x < w; ++x, to += 4) {
            uint32_t v[4]{};
            for (uint32_t p = 0; p < parts; ++p) {
                const size_t i = size_t(x) * parts + p;
                v[p] = depth == 8 ? row[i] : depth == 16 ? uint32_t(row[i * 2]) << 8 | row[i * 2 + 1] : row[i * depth / 8] >> (8 - depth - i * depth % 8) & ((1u << depth) - 1);
            }
            const auto said = [&](uint32_t i) { return clears >= (i + 1) * 2 ? uint32_t(clear[i * 2]) << 8 | clear[i * 2 + 1] : 0xFFFFFFFFu; };
            uint32_t solid = 255;
            if (kind == 3) {
                if (v[0] >= colours) return "its colours are broken";
                solid = v[0] < clears ? clear[v[0]] : 255u;
                std::memcpy(to, palette + size_t(v[0]) * 3, 3);
            } else {
                if (kind == 0 && v[0] == said(0)) solid = 0;
                if (kind == 2 && v[0] == said(0) && v[1] == said(1) && v[2] == said(2)) solid = 0;
                const uint32_t most = (1u << depth) - 1;
                for (uint32_t& one : v) one = depth == 8 ? one : depth == 16 ? one >> 8 : one * 255 / most;
                if (kind == 4) solid = v[1];
                if (kind == 6) solid = v[3];
                to[0] = uint8_t(v[0]);
                to[1] = uint8_t(kind == 2 || kind == 6 ? v[1] : v[0]);
                to[2] = uint8_t(kind == 2 || kind == 6 ? v[2] : v[0]);
            }
            to[3] = uint8_t(solid);
        }
    }
    uint64_t id = 0xCBF29CE484222325ull ^ (uint64_t(w) << 32 | h);
    for (const uint8_t v : got.rgba) id = (id ^ v) * 0x100000001B3ull;
    got.id = id == 0 ? 1 : id;
    out = std::move(got);
    return nullptr;
}

// ---------------------------------------------------------------- as an icon of the map

inline constexpr uint32_t kMapSide = 64;

/// Only how solid each point is, in a square of the size of the icons of the map: the map gives them their colour. What is not square is in the middle.
inline std::vector<uint8_t> Shape(const Image& p) {
    std::vector<uint8_t> out(size_t(kMapSide) * kMapSide);
    const double big = double((std::max)(p.width, p.height)) / kMapSide, left = (kMapSide - p.width / big) / 2, top = (kMapSide - p.height / big) / 2;
    for (uint32_t y = 0; y < kMapSide; ++y)
        for (uint32_t x = 0; x < kMapSide; ++x) {
            // All that falls under this point, each thing for as much of it as there is. A point is at least one of the drawing.
            const double x0 = (x - left) * big, y0 = (y - top) * big, x1 = x0 + big, y1 = y0 + big;
            double sum = 0;
            for (int64_t j = int64_t(std::floor(y0)); double(j) < y1; ++j)
                for (int64_t i = int64_t(std::floor(x0)); double(i) < x1; ++i) {
                    if (i < 0 || j < 0 || i >= int64_t(p.width) || j >= int64_t(p.height)) continue;
                    const double wide = (std::min)(x1, double(i + 1)) - (std::max)(x0, double(i)), high = (std::min)(y1, double(j + 1)) - (std::max)(y0, double(j));
                    sum += wide * high * p.rgba[(size_t(j) * p.width + size_t(i)) * 4 + 3];
                }
            out[size_t(y) * kMapSide + x] = uint8_t((std::min)(255.0, sum / (big * big) + 0.5));
        }
    return out;
}
/// Nothing of it is clear: on the map it would be a full square.
inline bool Full(const std::vector<uint8_t>& shape) { return std::all_of(shape.begin(), shape.end(), [](uint8_t v) { return v > 250; }); }

/// That shape in white, in the kind of texture of the icons of the map (BC7, where each square of four by four goes in sixteen bytes).
inline std::vector<uint8_t> Pack(const std::vector<uint8_t>& shape) {
    static constexpr int kSteps[] = {0, 4, 9, 13, 17, 21, 26, 30, 34, 38, 43, 47, 51, 55, 60, 64};
    std::vector<uint8_t> out;
    out.reserve(size_t(kMapSide) * kMapSide);
    for (uint32_t by = 0; by < kMapSide; by += 4)
        for (uint32_t bx = 0; bx < kMapSide; bx += 4) {
            int v[16], low = 255, high = 0;
            for (uint32_t i = 0; i < 16; ++i) { v[i] = shape[size_t(by + i / 4) * kMapSide + bx + i % 4]; low = (std::min)(low, v[i]); high = (std::max)(high, v[i]); }
            int ends[2] = {low & ~1, high | 1}, at[16];  // the last bit of each end is the same in its four parts
            for (int i = 0; i < 16; ++i) {
                int best = 0, off = 1000;
                for (int k = 0; k < 16; ++k) { const int is = ((64 - kSteps[k]) * ends[0] + kSteps[k] * ends[1] + 32) >> 6, d = std::abs(is - v[i]); if (d < off) { off = d; best = k; } }
                at[i] = best;
            }
            if (at[0] >= 8) { std::swap(ends[0], ends[1]); for (int& k : at) k = 15 - k; }  // the first one has a bit less
            uint8_t block[16]{};
            int bit = 0;
            const auto put = [&](uint32_t value, int bits) { for (int i = 0; i < bits; ++i, ++bit) block[bit / 8] = uint8_t(block[bit / 8] | (value >> i & 1) << bit % 8); };
            put(1u << 6, 7);
            for (int i = 0; i < 6; ++i) put(127, 7);
            put(uint32_t(ends[0]) >> 1, 7);
            put(uint32_t(ends[1]) >> 1, 7);
            put(uint32_t(ends[0]) & 1, 1);
            put(uint32_t(ends[1]) & 1, 1);
            for (int i = 0; i < 16; ++i) put(uint32_t(at[i]), i == 0 ? 3 : 4);
            out.insert(out.end(), block, block + 16);
        }
    return out;
}

}  // namespace scarlett::picture
