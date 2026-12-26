// SPDX-License-Identifier: Apache-2.0
// What the scripts draw over the game, in the 1080 lines of a screen of design. The scripts give one list each frame and the screen of
// the plugin, which goes at its own pace, paints the last one.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace scarlett::script {

struct Shape {
    enum Kind : uint8_t { Box, Slanted, Text } kind = Box;
    float x = 0, y = 0, w = 0, h = 0;  // of a text, h is the size of its letters and w is not used
    uint32_t colour = 0xFFFFFF;
    float alpha = 1;
    int align = 0;  // 0 begins at x, 1 has it in the middle, 2 ends there
    std::string text;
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
inline Shape OnScreen(Shape s, int height) {
    const float k = float(height) / kDesignHeight;
    s.x *= k; s.y *= k; s.w *= k; s.h *= k;
    return s;
}

}  // namespace scarlett::script
