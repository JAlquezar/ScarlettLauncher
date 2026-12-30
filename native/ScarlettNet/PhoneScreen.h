// SPDX-License-Identifier: Apache-2.0
// Which texture is the screen of the phone of the game, build 1.0.2.1. The game keeps the textures on which its scripts draw in two
// tables with the same shape. One of them is special: it lives in a place of the memory that is only for it, and its measures are always
// the same, whatever the script asks for. That is the phone. The game is behind a template, and the checks run an invented one.
//
// Where the tables are and what each number means was read in the executable, starting from the addresses that VISE documents (MIT,
// github.com/letilav0/VISE). See NOTICE.md.
#pragma once

#include "PhoneGrid.h"

#include <cstdio>
#include <string>

namespace scarlett::phone {

constexpr uint64_t kScreenTables[] = {0x765F9DC, 0x7660BE4};  // how many there are, and the rows just after
constexpr uint32_t kMostScreens = 32;
constexpr uint64_t kRowBytes = 0x90, kRowNumber = 0x00, kRowFormat = 0x34, kRowWidth = 0x38, kRowHeight = 0x3C, kRowTexture = 0x48, kRowPlace = 0x79;
constexpr uint8_t kOwnPlace = 1;
constexpr uint64_t kTextureWidth = 0x38, kTextureHeight = 0x3A, kTextureFormat = 0x3F;

struct Screen {
    int32_t number = 0;
    uint32_t width = 0, height = 0;
    uint8_t format = 0;  // the number that Direct3D gives to it
    bool own = false;    // the one with a place of its own
};

/// The one of the phone. The measures are the ones that the game has written in the function that makes it.
struct Glass {
    uint32_t width = 512, height = 1024;
    bool raw = true;  // its colours are kept as they are seen, not in linear light
};

inline bool KeepsColours(uint8_t format) { return format == 29 || format == 91; }  // the two of four bytes that end in SRGB

template <class G> std::vector<Screen> ReadScreens(G& g, uint64_t base) {
    std::vector<Screen> out;
    const auto good = [](uint32_t w, uint32_t h) { return w >= 16 && w <= 8192 && h >= 16 && h <= 8192; };
    for (const uint64_t table : kScreenTables) {
        uint32_t count = 0;
        if (!Get(g, base + table, count) || count > kMostScreens) continue;
        for (uint32_t i = 0; i < count; ++i) {
            const uint64_t row = base + table + 4 + i * kRowBytes;
            Screen s;
            uint8_t place = 0;
            uint64_t texture = 0;
            if (!Get(g, row + kRowNumber, s.number) || !Get(g, row + kRowWidth, s.width) || !Get(g, row + kRowHeight, s.height) || !Get(g, row + kRowFormat, s.format) ||
                !Get(g, row + kRowPlace, place) || !Get(g, row + kRowTexture, texture)) break;
            s.own = place == kOwnPlace;
            if (s.own) { const Glass usual; s.width = usual.width; s.height = usual.height; s.format = 29; }  // not what the script asked for
            uint16_t w = 0, h = 0;
            uint8_t format = 0;
            if (texture != 0 && Get(g, texture + kTextureWidth, w) && Get(g, texture + kTextureHeight, h) && Get(g, texture + kTextureFormat, format) && good(w, h)) { s.width = w; s.height = h; s.format = format; }
            if (good(s.width, s.height) && std::none_of(out.begin(), out.end(), [&](const Screen& x) { return x.number == s.number; })) out.push_back(s);
        }
    }
    return out;
}

/// With no special one, the only one that there is. With several, the usual measures: the graphics card will tell whether it is there.
inline Glass ChooseGlass(const std::vector<Screen>& all) {
    const auto own = std::find_if(all.begin(), all.end(), [](const Screen& s) { return s.own; });
    const Screen* const s = own != all.end() ? &*own : all.size() == 1 ? &all.front() : nullptr;
    return s != nullptr ? Glass{s->width, s->height, KeepsColours(s->format)} : Glass{};
}

/// For the log.
inline std::string TextOf(const std::vector<Screen>& all) {
    std::string out;
    for (const Screen& s : all) {
        char t[64];
        std::snprintf(t, sizeof(t), "%s%d%s %ux%u/%u", out.empty() ? "" : ", ", s.number, s.own ? " own" : "", s.width, s.height, s.format);
        out += t;
    }
    return out.empty() ? "none" : out;
}

}  // namespace scarlett::phone
