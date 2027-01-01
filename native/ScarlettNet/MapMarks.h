// SPDX-License-Identifier: Apache-2.0
// The marks of the map that the resources of FiveM ask for, with what this game has: the number of an icon and of a colour of GTA V become an
// icon, a style and a colour of this one. What has no icon here is a dot with its colour and its name, which says more than another icon.
#pragma once

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace scarlett::marks {

enum Ink : uint8_t { kWhite, kBlack, kGrey, kRed, kBlue, kGreen, kYellow, kPink, kPurple, kTeal, kInks };

/// The same colour for each kind of mark: a pin is painted with a style of the game, an icon without a pin with another, a dot with a colour by
/// its name, and an area has the one of its style.
struct Paint { uint32_t pin, icon, dot, area; };
inline constexpr Paint kPaints[kInks] = {
    {0, 0x2F8DC236, 0x41DD2EAF, 0x3ED1133E},           // a pin is already white
    {0xBB360971, 0, 0x8F8E8F11, 0x3ED1133E},
    {0xBB360971, 0x07D256F7, 0x87110F7A, 0x3ED1133E},
    {0x93EFB87C, 0x50F499FF, 0x333FC632, 0x6D6BE4B8},
    {0xC277C3A0, 0x76743D16, 0x20D8288E, 0x3ED1133E},
    {0x7CB769AB, 0x8ED59B22, 0x30A77F66, 0x3ED1133E},
    {0x2302EB23, 0x4CCDB7E8, 0x96085F9C, 0xB8052E36},
    {0x589CBAB2, 0x20D2D6CA, 0x561646E4, 0x4A60B7C0},
    {0x1EB0123A, 0x55AC73F2, 0x561646E4, 0x4A60B7C0},  // there is no purple among the colours with a name
    {0xC0C51D12, 0x8884F563, 0x20D8288E, 0x3ED1133E},
};

/// The colours of the marks of GTA V, by their number.
inline Ink InkOf(int64_t colour) {
    //                             0         1         2         3         4         5         6         7         8
    static constexpr char kOf[] = "wrgbwyrupyygbuutyybpyyepggbuybtybyprywbeerbgywyyprurgbbeyburypebyeybbgyykybrrbubeygubk";
    if (colour < 0 || colour >= int64_t(sizeof(kOf) - 1)) return kWhite;
    switch (kOf[colour]) {
        case 'k': return kBlack; case 'e': return kGrey; case 'r': return kRed; case 'b': return kBlue; case 'g': return kGreen;
        case 'y': return kYellow; case 'p': return kPink; case 'u': return kPurple; case 't': return kTeal; default: return kWhite;
    }
}

enum class Kind : uint8_t { Dot, Pin, Icon, Race, House };
struct Icon { const char* name; Kind kind; uint32_t hash; };

/// What this game has for the icon that GTA V knows by this number.
inline Icon IconOf(int64_t sprite);

/// As the game keeps every name.
inline uint32_t HashOf(const char* s) {
    uint32_t h = 0;
    for (; *s; ++s) { h += static_cast<uint8_t>(*s >= 'A' && *s <= 'Z' ? *s + 32 : *s); h += h << 10; h ^= h >> 6; }
    h += h << 3; h ^= h >> 11; h += h << 15;
    return h;
}

inline constexpr uint32_t kBase = 0x19365607;       // blip_style_companion: what every mark is made with
inline constexpr uint32_t kDot = 0xFAAB68A9;        // blip_style_friendly: a dot
inline constexpr uint32_t kOnAPin = 0xB10E6543;     // blip_style_store_priority: what the game puts under the icons of its shops
inline constexpr uint32_t kHouse = 0xFA79D23F;      // blip_style_safehouse
inline constexpr uint32_t kRace = 0xC277C3A0, kRaceIcon = 0x7FEC961B;
inline constexpr uint32_t kPulse = 0xD34253F0;      // blip_modifier_pulse_forever
inline constexpr uint32_t kHidden = 0xB946AEF0;     // blip_modifier_hidden
inline constexpr uint32_t kOnlyNear = 0xF6299840;   // not at the edge of the small map

inline Icon IconOf(int64_t sprite) {
    struct Row { const char* name; Kind kind; int16_t of[7]; };
    static constexpr Row kRows[] = {
        {"blip_ambient_atm", Kind::Icon, {108, 207, 277, 500, 0, 0, 0}},
        {"blip_store_bar", Kind::Pin, {93, 121, 136, 0, 0, 0, 0}},
        {"blip_store_clothes", Kind::Pin, {73, 366, 0, 0, 0, 0, 0}},
        {"blip_store_barber", Kind::Pin, {71, 0, 0, 0, 0, 0, 0}},
        {"blip_store_tattoo", Kind::Pin, {75, 0, 0, 0, 0, 0, 0}},
        {"blip_store_gun", Kind::Pin, {110, 313, 0, 0, 0, 0, 0}},
        {"blip_store_convenience", Kind::Pin, {52, 59, 0, 0, 0, 0, 0}},
        {"blip_store_gas_station", Kind::Pin, {361, 415, 0, 0, 0, 0, 0}},
        {"blip_store_electronics", Kind::Pin, {459, 521, 606, 619, 0, 0, 0}},
        {"blip_car", Kind::Pin, {50, 56, 198, 225, 326, 357, 523}},
        {"blip_ambient_bus_stop", Kind::Icon, {513, 0, 0, 0, 0, 0, 0}},
        {"blip_ambient_charge_station", Kind::Icon, {354, 0, 0, 0, 0, 0, 0}},
        {"", Kind::Race, {38, 309, 315, 316, 611, 0, 0}},
        {"", Kind::House, {40, 374, 375, 350, 411, 492, 0}},
    };
    if (sprite > 0) for (const Row& row : kRows) for (const int16_t n : row.of) if (n == sprite) return {row.name, row.kind, *row.name ? HashOf(row.name) : row.kind == Kind::Race ? kRaceIcon : 0};
    // A number this big is not one of GTA V: it is the name of an icon of this game.
    if (sprite > 0xFFFF || sprite < 0) return {"", Kind::Pin, static_cast<uint32_t>(sprite)};
    return {"", Kind::Dot, 0};
}

/// What a resource has said of one of its marks.
struct Look {
    int64_t sprite = 0, colour = 0;  // the colour of an area that nobody painted is below zero
    bool pulse = false, hidden = false, onlyNear = false;
};

/// The styles that have to be on it, from the first to the last: each one covers what the ones before say.
inline std::vector<uint32_t> Worn(const Look& l) {
    std::vector<uint32_t> w;
    const Icon icon = IconOf(l.sprite);
    const Paint paint = l.colour >= 0 ? kPaints[InkOf(l.colour)] : Paint{};
    switch (icon.kind) {
        case Kind::Pin: w.push_back(kOnAPin); if (paint.pin) w.push_back(paint.pin); break;
        case Kind::Icon: w.push_back(kOnAPin); w.push_back(paint.icon ? paint.icon : l.colour >= 0 ? 0 : kPaints[kWhite].icon); break;
        case Kind::Race: w.push_back(kRace); if (paint.pin && paint.pin != kRace) w.push_back(paint.pin); break;
        case Kind::House: w.push_back(kHouse); break;
        case Kind::Dot: w.push_back(kDot); break;
    }
    if (l.onlyNear) w.push_back(kOnlyNear);
    if (l.pulse) w.push_back(kPulse);
    if (l.hidden) w.push_back(kHidden);
    std::vector<uint32_t> out;
    for (const uint32_t s : w) if (s != 0) out.push_back(s);
    return out;
}

/// The colour with a name, for what has neither a pin nor a picture. Zero: the one that it has.
inline uint32_t DotColour(const Look& l) {
    const Kind k = IconOf(l.sprite).kind;
    return l.colour >= 0 && (k == Kind::Dot || k == Kind::House) ? kPaints[InkOf(l.colour)].dot : 0;
}
inline uint32_t AreaStyle(const Look& l) { return kPaints[l.colour >= 0 ? InkOf(l.colour) : kBlue].area; }

/// A name as the game draws it: without what it reads as orders, and not longer than what fits.
inline std::string Label(const std::string& text, size_t most = 64) {
    std::string t;
    bool order = false;
    for (const char c : text) {
        if (c == '~') { order = !order; continue; }  // ~r~ and its family
        if (order || static_cast<unsigned char>(c) < 32 || c == '<' || c == '>') continue;
        t += c;
    }
    size_t end = (std::min)(t.size(), most);
    while (end > 0 && end < t.size() && (static_cast<unsigned char>(t[end]) & 0xC0) == 0x80) --end;
    t.resize(end);
    while (!t.empty() && t.back() == ' ') t.pop_back();
    return t;
}

/// The text of a mark as the game wants it: an object whose last word is who gives the text, and that one has a table of functions.
/// The fourth is the one that is called, and the game copies what it gives.
struct MarkText {
    using Ask = const char*(__fastcall*)(const void*, int);
    struct Giver { const Ask* table; char text[72]; };
    Giver giver{};
    const void* words[4]{};

    explicit MarkText(const std::string& text) {
        static constexpr Ask kTable[8] = {&Give, &Give, &Give, &Give, &Give, &Give, &Give, &Give};
        giver.table = kTable;
        std::memcpy(giver.text, text.data(), (std::min)(text.size(), sizeof(giver.text) - 1));
        words[3] = &giver;
    }
    MarkText(const MarkText&) = delete;
    MarkText& operator=(const MarkText&) = delete;
    const void* Object() const { return words; }

private:
    static const char* __fastcall Give(const void* self, int) { return static_cast<const Giver*>(self)->text; }
};

}  // namespace scarlett::marks
