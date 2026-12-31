// SPDX-License-Identifier: Apache-2.0
// A part of the picture of the pages, in pixels and as the resources say it. Only numbers, for the checks to go through.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace scarlett::nui {

/// In pixels of the picture: from the first to just after the last.
struct Cut {
    int left = 0, top = 0, right = 0, bottom = 0;
    bool Any() const { return right > left && bottom > top; }
    int Width() const { return right - left; }
    int Height() const { return bottom - top; }
    bool Has(int x, int y) const { return x >= left && x < right && y >= top && y < bottom; }
    bool operator==(const Cut& o) const { return left == o.left && top == o.top && right == o.right && bottom == o.bottom; }
    bool operator!=(const Cut& o) const { return !(*this == o); }
    /// With one pixel more on each side: a page may paint half of the ones on its edge.
    Cut Wider(int w, int h) const { return Any() ? Cut{(std::max)(0, left - 1), (std::max)(0, top - 1), (std::min)(w, right + 1), (std::min)(h, bottom + 1)} : Cut{}; }
    /// In one number, to pass it between threads.
    uint64_t Packed() const { return uint64_t(uint16_t(left)) | uint64_t(uint16_t(top)) << 16 | uint64_t(uint16_t(right)) << 32 | uint64_t(uint16_t(bottom)) << 48; }
    static Cut From(uint64_t p) { return {int(uint16_t(p)), int(uint16_t(p >> 16)), int(uint16_t(p >> 32)), int(uint16_t(p >> 48))}; }
};

/// In hundredths of the height of the window (vh), from its lower right corner: as the page of a phone is placed.
struct Place {
    double right = 0, bottom = 0, width = 0, height = 0;
    bool walk = false;  // who is there uses the keys of the phone, without the mouse, and the rest is of the game
    bool Good() const {
        for (const double v : {right, bottom, width, height}) if (!std::isfinite(v) || v < 0 || v > 400) return false;
        return width >= 5 && height >= 5 && bottom + height <= 100.001;
    }
    /// Only whole pixels: half of one would show what is behind.
    Cut On(int w, int h) const {
        const double unit = h / 100.0, slack = 1e-6;
        const auto in = [](double v, int most) { return (std::max)(0, (std::min)(most, int(v))); };
        const Cut c{in(std::ceil(w - (right + width) * unit - slack), w), in(std::ceil(h - (bottom + height) * unit - slack), h),
                    in(std::floor(w - right * unit + slack), w), in(std::floor(h - bottom * unit + slack), h)};
        return c.Any() ? c : Cut{};
    }
};

}  // namespace scarlett::nui
