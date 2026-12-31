// SPDX-License-Identifier: Apache-2.0
// What the scripts draw over the game, in the 1080 lines of a screen of design. The scripts give one list each frame and the screen of
// the plugin, which goes at its own pace, paints the last one.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace scarlett::script {

struct Shape {
    enum Kind : uint8_t { Box, Slanted, Text, Area } kind = Box;
    float x = 0, y = 0, w = 0, h = 0;  // of a text, h is the size of its letters and w is not used
    uint32_t colour = 0xFFFFFF;
    float alpha = 1;
    int align = 0;  // 0 begins at x, 1 has it in the middle, 2 ends there
    std::string text;
    bool part = false;    // the measures are parts of the window, from 0 to 1, as FiveM writes them
    bool fade = false;    // the whole screen going dark: the pages stay over it
    uint8_t edge = 0;     // of a text: 1 a shadow, 2 a line around it
    std::vector<std::pair<uint32_t, uint32_t>> inks;  // of a text: from which byte, another colour
    std::vector<float> points;                        // of an area, that has no hollows: x and y of each corner
};

constexpr size_t kMaxShapes = 256, kMaxShapeText = 256;
constexpr float kDesignHeight = 1080.0f;

/// How wide each letter of Segoe UI is, more or less, in parts of its size. A script asks for it to place a box around a text:
/// it cannot wait for the thread that has the real letters.
inline float TextWidth(const std::string& text, float size) {
    float units = 0;
    for (size_t i = 0; i < text.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(text[i]);
        if ((c & 0xC0) == 0x80) continue;                        // the rest of a letter that began before
        if (c >= 0xE3 && c < 0xF0) units += 1.0f;                // Asian writing: as wide as it is tall
        else if (c >= 0x80) units += 0.56f;
        else if (std::string("iIjl.,:;'|!").find(char(c)) != std::string::npos) units += 0.25f;
        else if (std::string(" ftr()[]{}-/\\\"").find(char(c)) != std::string::npos) units += 0.33f;
        else if (std::string("mwMW@%").find(char(c)) != std::string::npos) units += 0.86f;
        else units += c >= 'A' && c <= 'Z' ? 0.63f : 0.54f;
    }
    return units * size;
}

/// The same shape in the pixels of this window.
inline Shape OnScreen(Shape s, int width, int height) {
    const float down = s.part ? float(height) : float(height) / kDesignHeight, along = s.part ? float(width) : down;
    s.x *= along; s.y *= down; s.w *= along; s.h *= down;
    for (size_t i = 0; i < s.points.size(); ++i) s.points[i] *= i % 2 == 0 ? along : down;
    return s;
}

/// The corners of the smallest area without hollows that has all these points inside.
inline std::vector<float> Around(std::vector<std::pair<float, float>> p) {
    std::sort(p.begin(), p.end());
    p.erase(std::unique(p.begin(), p.end()), p.end());
    if (p.size() < 3) return {};
    std::vector<std::pair<float, float>> hull;
    const auto side = [&](size_t least) {
        const size_t from = hull.size();
        for (const auto& c : p) {
            while (hull.size() >= from + least) {
                const auto &a = hull[hull.size() - 2], &b = hull.back();
                if ((b.first - a.first) * (c.second - a.second) - (b.second - a.second) * (c.first - a.first) > 0) break;
                hull.pop_back();
            }
            hull.push_back(c);
        }
        hull.pop_back();  // the other side begins with it
    };
    side(2);
    std::reverse(p.begin(), p.end());
    side(2);
    std::vector<float> out;
    for (const auto& c : hull) { out.push_back(c.first); out.push_back(c.second); }
    return out;
}

}  // namespace scarlett::script
