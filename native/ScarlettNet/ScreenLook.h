// SPDX-License-Identifier: Apache-2.0
// What the game had drawn on a screen before a picture of ours covered it. It says which part of the texture the player sees, and leaves in
// the log a small drawing made of signs: with it, one try in the game is enough to know if something is upside down or out of its place.
#pragma once

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <string>

namespace scarlett::screen {

/// From the first to just after the last.
struct Box {
    uint32_t left = 0, top = 0, right = 0, bottom = 0;
    uint32_t Width() const { return right > left ? right - left : 0; }
    uint32_t Height() const { return bottom > top ? bottom - top : 0; }
    bool operator==(const Box& o) const { return left == o.left && top == o.top && right == o.right && bottom == o.bottom; }
};

struct Looked {
    Box box;             // where the page goes: all of it, or what is between two black bars
    std::string text;
};

/// The interface of the phone is made for 864 x 1536. If the game kept that shape in a texture with another one, there are two empty bars,
/// and exactly of the size that is missing. Anything else is a picture that fills the texture.
inline Looked LookAt(const uint8_t* pixels, size_t pitch, uint32_t width, uint32_t height) {
    static constexpr uint32_t kWide = 9, kHigh = 16, kClose = 3, kLeastBar = 8, kSide = 16;
    static constexpr char kSigns[] = " .:-=+*#%@";
    Looked out;
    out.box = {0, 0, width, height};
    if (width < kSide || height < kSide) return out;
    Box used{width, height, 0, 0};
    uint64_t sum[3]{}, cells[kSide][kSide]{}, in[kSide][kSide]{};
    uint8_t clearest = 255, solidest = 0;
    for (uint32_t y = 0; y < height; ++y) {
        const uint8_t* p = pixels + size_t(y) * pitch;
        for (uint32_t x = 0; x < width; ++x, p += 4) {
            clearest = (std::min)(clearest, p[3]);
            solidest = (std::max)(solidest, p[3]);
            for (int c = 0; c < 3; ++c) sum[c] += p[c];
            const uint32_t light = uint32_t(p[0]) + p[1] + p[2];
            cells[y * kSide / height][x * kSide / width] += light;
            ++in[y * kSide / height][x * kSide / width];
            if (light <= 6) continue;
            used = {(std::min)(used.left, x), (std::min)(used.top, y), (std::max)(used.right, x + 1), (std::max)(used.bottom, y + 1)};
        }
    }
    const auto close = [](uint32_t a, uint32_t b) { return a <= b + kClose && b <= a + kClose; };
    const uint32_t wide = height * kWide / kHigh, high = width * kHigh / kWide;
    if (high + kLeastBar < height && close(used.Height(), high) && used.Width() * 2 > width) out.box = {0, used.top, width, used.bottom};
    if (wide + kLeastBar < width && close(used.Width(), wide) && used.Height() * 2 > height) out.box = {used.left, 0, used.right, height};
    const uint64_t all = uint64_t(width) * height;
    char t[160];
    std::snprintf(t, sizeof(t), "drawn from %u,%u to %u,%u of %ux%u, colour %u,%u,%u, alpha %u to %u, seen ", used.left, used.top, used.right, used.bottom, width, height,
        unsigned(sum[0] / all), unsigned(sum[1] / all), unsigned(sum[2] / all), clearest, solidest);
    out.text = t;
    for (uint32_t y = 0; y < kSide; ++y) {
        out.text += y == 0 ? '[' : '|';
        for (uint32_t x = 0; x < kSide; ++x) out.text += kSigns[(std::min)(uint64_t(9), cells[y][x] / (std::max)(uint64_t(1), in[y][x]) * 10 / 766)];
    }
    out.text += ']';
    return out;
}

}  // namespace scarlett::screen
