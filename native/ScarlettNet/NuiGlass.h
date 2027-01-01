// SPDX-License-Identifier: Apache-2.0
// Copies a part of the pages to the screen of the phone of the game, or to that of an object, with a dot where the cursor is. All in the thread of the pages, and only
// when something changed: the game never waits for it.
#pragma once

#include "GameScreen.h"
#include "NuiPicture.h"

#include <emmintrin.h>

#include <vector>

namespace scarlett::nui {

/// @param from blue first, as the pages have it   @param to red first and solid, over black. `row` pixels from one line to the next, in both
inline void Resample(const uint32_t* from, uint32_t fromRow, uint32_t fw, uint32_t fh, uint32_t* to, uint32_t toRow, uint32_t tw, uint32_t th) {
    struct Step { uint32_t first, second; int16_t part; };  // of 128
    const auto steps = [](uint32_t n, uint32_t m) {
        std::vector<Step> out(n);
        for (uint32_t i = 0; i < n; ++i) {
            const double at = (std::max)(0.0, (i + 0.5) * m / n - 0.5);
            const uint32_t first = (std::min)(uint32_t(at), m - 1);
            out[i] = {first, (std::min)(first + 1, m - 1), int16_t(std::lround((at - first) * 128))};
        }
        return out;
    };
    if (fw == 0 || fh == 0) return;
    const std::vector<Step> across = steps(tw, fw), down = steps(th, fh);
    std::vector<uint32_t> mixed(fw);
    const __m128i zero = _mm_setzero_si128(), half = _mm_set1_epi16(64), solid = _mm_set1_epi32(int(0xFF000000u));
    const auto mix = [&](__m128i a, __m128i b, __m128i part) { return _mm_add_epi16(a, _mm_srai_epi16(_mm_add_epi16(_mm_mullo_epi16(_mm_sub_epi16(b, a), part), half), 7)); };
    for (uint32_t y = 0; y < th; ++y) {
        const uint32_t *a = from + size_t(down[y].first) * fromRow, *b = from + size_t(down[y].second) * fromRow;
        const __m128i part = _mm_set1_epi16(down[y].part);
        uint32_t x = 0;
        for (; x + 4 <= fw; x += 4) {
            const __m128i p = _mm_loadu_si128(reinterpret_cast<const __m128i*>(a + x)), q = _mm_loadu_si128(reinterpret_cast<const __m128i*>(b + x));
            const __m128i low = mix(_mm_unpacklo_epi8(p, zero), _mm_unpacklo_epi8(q, zero), part), high = mix(_mm_unpackhi_epi8(p, zero), _mm_unpackhi_epi8(q, zero), part);
            _mm_storeu_si128(reinterpret_cast<__m128i*>(mixed.data() + x), _mm_packus_epi16(low, high));
        }
        for (; x < fw; ++x) mixed[x] = uint32_t(_mm_cvtsi128_si32(_mm_packus_epi16(mix(_mm_unpacklo_epi8(_mm_cvtsi32_si128(int(a[x])), zero), _mm_unpacklo_epi8(_mm_cvtsi32_si128(int(b[x])), zero), part), zero)));
        uint32_t* const line = to + size_t(y) * toRow;
        for (x = 0; x < tw; ++x) {
            const __m128i p = _mm_unpacklo_epi8(_mm_cvtsi32_si128(int(mixed[across[x].first])), zero), q = _mm_unpacklo_epi8(_mm_cvtsi32_si128(int(mixed[across[x].second])), zero);
            const __m128i turned = _mm_shufflelo_epi16(mix(p, q, _mm_set1_epi16(across[x].part)), _MM_SHUFFLE(3, 0, 1, 2));
            line[x] = uint32_t(_mm_cvtsi128_si32(_mm_or_si128(_mm_packus_epi16(turned, zero), solid)));
        }
    }
}

/// A finger: white, with a dark edge so that it is also seen on a white page.
inline void Dot(std::vector<uint32_t>& picture, int width, int height, double x, double y, double radius) {
    const double edge = (std::max)(1.0, radius * 0.28);
    for (int row = (std::max)(0, int(y - radius - 2)); row < (std::min)(height, int(y + radius + 3)); ++row)
        for (int col = (std::max)(0, int(x - radius - 2)); col < (std::min)(width, int(x + radius + 3)); ++col) {
            const double away = std::hypot(col + 0.5 - x, row + 0.5 - y);
            const auto inside = [&](double r) { return (std::max)(0.0, (std::min)(1.0, r - away + 0.5)); };
            const double all = inside(radius) * 0.9, white = inside(radius - edge);
            uint32_t& p = picture[size_t(row) * size_t(width) + size_t(col)];
            uint32_t out = 0;
            for (int c = 0; c < 32; c += 8) {
                const double ours = c == 24 ? 255 : 24 + 231 * white;
                out |= uint32_t(std::lround((p >> c & 255) * (1 - all) + ours * all)) << c;
            }
            p = out;
        }
}

class GlassPainter {
public:
    explicit GlassPainter(screen::GameScreen& screen = screen::GameScreen::The()) : screen_(screen) {}

    /// @param x, y the cursor, in pixels of the page. Outside of the part there is none
    void Step(PictureSource& pages, const Cut& cut, int x, int y) {
        screen::GameScreen& s = screen_;
        if (!cut.Any()) { if (on_) { on_ = false; s.Clear(); } return; }
        const auto [width, height] = s.Size();
        const screen::Box part = s.Part();
        const bool other = !on_ || cut != cut_ || width != width_ || height != height_ || !(part == part_);
        bool fresh = false;
        pages.Borrow([&](const PictureReader& p, uint32_t generation) {
            const PictureHead& h = *p.Head();
            if (cut.right > int(h.width) || cut.bottom > int(h.height)) return;
            const bool all = other || generation != generation_;
            bool changed = all;
            for (uint32_t i = uint32_t(cut.top) / kStripRows; !changed && i <= uint32_t(cut.bottom - 1) / kStripRows; ++i) changed = p.StripIsNew(i, seen_);
            seen_ = p.Number();
            generation_ = generation;
            if (!changed) return;
            page_.resize(size_t(cut.Width()) * size_t(cut.Height()));
            for (int row = 0; row < cut.Height(); ++row)
                std::memcpy(page_.data() + size_t(row) * size_t(cut.Width()), p.Pixels() + size_t(cut.top + row) * h.stride + size_t(cut.left) * 4, size_t(cut.Width()) * 4);
            fresh = true;
        });
        if (other && !fresh) return;  // there is no page yet
        const bool finger = cut.Has(x, y);
        if (!fresh && finger == finger_ && (!finger || (x == x_ && y == y_))) return;
        on_ = true;
        cut_ = cut; width_ = width; height_ = height; part_ = part; finger_ = finger; x_ = x; y_ = y;
        const std::vector<uint32_t>* from = &page_;
        if (finger) {
            touched_ = page_;
            Dot(touched_, cut.Width(), cut.Height(), x - cut.left + 0.5, y - cut.top + 0.5, (std::max)(4.0, cut.Height() * 0.013));
            from = &touched_;
        }
        std::vector<uint32_t> out(size_t(width) * height, 0xFF000000u);
        Resample(from->data(), uint32_t(cut.Width()), uint32_t(cut.Width()), uint32_t(cut.Height()), out.data() + size_t(part.top) * width + part.left, width, part.Width(), part.Height());
        if (!s.Paint(std::move(out))) on_ = false;  // it is another texture now: all of it again
    }

private:
    screen::GameScreen& screen_;
    bool on_ = false, finger_ = false;
    Cut cut_;
    screen::Box part_;
    uint32_t width_ = 0, height_ = 0, seen_ = 0, generation_ = 0;
    int x_ = 0, y_ = 0;
    std::vector<uint32_t> page_, touched_;
};

}  // namespace scarlett::nui
