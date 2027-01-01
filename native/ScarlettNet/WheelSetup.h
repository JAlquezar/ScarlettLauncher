// SPDX-License-Identifier: Apache-2.0
// Steering wheels: what one says, and what each player decided about theirs. Which axis is the steering and which one each pedal, how far
// it has to be turned, and how strong its motor pushes. One for each model, in a text file next to the plugin.
// Without Windows, so selfcheck_wheel.cpp can run it.
#pragma once

#include "PadReports.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

namespace scarlett::wheel {

/// The cross goes after the buttons: up, down, left and right.
inline constexpr int kAxes = 8, kCross = 128, kAllButtons = kCross + 4;

struct Reading {
    float axis[kAxes]{};  // 0 to 1, as Windows gives it
    uint64_t down[3]{};

    bool Down(int n) const { return n >= 0 && n < kAllButtons && (down[n >> 6] >> (n & 63) & 1) != 0; }
    void Press(int n, bool on = true) {
        if (n < 0 || n >= kAllButtons) return;
        if (on) down[n >> 6] |= 1ull << (n & 63); else down[n >> 6] &= ~(1ull << (n & 63));
    }
};
using Readings = std::vector<std::pair<std::string, Reading>>;

inline const Reading* Of(const Readings& all, const std::string& id) {
    for (const auto& r : all) if (r.first == id) return &r.second;
    return nullptr;
}

/// One that Windows sees: a wheel, or pedals and a handbrake that have their own cable.
struct Device {
    std::string id;    // maker and model, and #2 when there are two the same
    std::string name;
    bool wheel = false, motor = false;
};

/// An axis between two points, or a button.
struct Source {
    std::string device;
    int axis = -1, button = -1;
    float rest = 0, full = 1;

    bool Set() const { return !device.empty() && (axis >= 0 || button >= 0); }
    /// 0 is at rest and 1 is as far as it goes. The other way it is negative, which only the steering uses.
    float At(const Reading& r) const {
        if (axis < 0) return r.Down(button) ? 1.0f : 0.0f;
        return std::fabs(full - rest) < 0.01f ? 0.0f : (r.axis[axis] - rest) / (full - rest);
    }
};

struct Button { std::string device; int number = 0; uint32_t pad = 0; };

struct Setup {
    std::string wheel, name;
    Source turn;  // its full is to the right
    Source gas, brake, clutch, hand;
    std::vector<Button> buttons;
    int degrees = 900;  // the ones that its own program gives it
    int lock = 540;     // the ones that are all of the steering, from side to side
    int dead = 1;       // percent
    int curve = 100;    // over 100 it is finer in the middle
    int force = 30;     // percent
    int push = 0;       // 1: a positive force turns it to the right. 0: nobody has looked yet

    bool Ready() const { return turn.Set() && gas.Set() && brake.Set(); }
};

/// What each number can be: the panel, the file and the order go through here.
struct Range { const char* name; int Setup::*value; int least, most; };
inline constexpr Range kRanges[] = {{"degrees", &Setup::degrees, 180, 2520}, {"lock", &Setup::lock, 90, 2520}, {"dead", &Setup::dead, 0, 30}, {"curve", &Setup::curve, 50, 250}, {"force", &Setup::force, 0, 100}, {"push", &Setup::push, -1, 1}};

inline bool SetNumber(Setup& s, const std::string& name, int value) {
    for (const Range& r : kRanges) {
        if (name != r.name) continue;
        s.*r.value = (std::clamp)(value, r.least, r.most);
        s.lock = (std::min)(s.lock, s.degrees);
        return true;
    }
    return false;
}

// ---- The ones that are known.

/// Public list of SDL: see NOTICE.md. Windows says of most of them that they are wheels; of some it does not.
inline bool IsWheel(uint16_t vendor, uint16_t product) {
    struct Known { uint16_t vendor, product; };
    static constexpr Known all[] = {
        {0x046D, 0xC24F}, {0x046D, 0xC260}, {0x046D, 0xC261}, {0x046D, 0xC262}, {0x046D, 0xC266}, {0x046D, 0xC267}, {0x046D, 0xC268}, {0x046D, 0xC269}, {0x046D, 0xC26D}, {0x046D, 0xC26E},
        {0x046D, 0xC272}, {0x046D, 0xC294}, {0x046D, 0xC295}, {0x046D, 0xC298}, {0x046D, 0xC299}, {0x046D, 0xC29A}, {0x046D, 0xC29B}, {0x046D, 0xCA03},
        {0x044F, 0xB655}, {0x044F, 0xB65D}, {0x044F, 0xB65E}, {0x044F, 0xB664}, {0x044F, 0xB669}, {0x044F, 0xB66D}, {0x044F, 0xB66E}, {0x044F, 0xB66F}, {0x044F, 0xB677}, {0x044F, 0xB67F},
        {0x044F, 0xB691}, {0x044F, 0xB692}, {0x044F, 0xB696}, {0x0483, 0x0522}, {0x0483, 0xA355}, {0x0EB7, 0x0001}, {0x0EB7, 0x0004}, {0x0EB7, 0x0005}, {0x0EB7, 0x0006}, {0x0EB7, 0x0007},
        {0x0EB7, 0x0011}, {0x0EB7, 0x0020}, {0x0EB7, 0x0197}, {0x0EB7, 0x038E}, {0x0EB7, 0x0E03}, {0x1209, 0xFFB0}, {0x16D0, 0x0D5A}, {0x16D0, 0x0D5F}, {0x16D0, 0x0D60}, {0x16D0, 0x0D61},
        {0x2433, 0xF300}, {0x2433, 0xF301}, {0x2433, 0xF303}, {0x2433, 0xF306}, {0x3416, 0x0301}, {0x3416, 0x0302}, {0x346E, 0x0000}, {0x346E, 0x0002}, {0x346E, 0x0004}, {0x346E, 0x0005},
        {0x346E, 0x0006}, {0x36E6, 0x400F}, {0x0079, 0x1864}, {0x11FF, 0x0511}};
    for (const Known& k : all) if (k.vendor == vendor && k.product == product) return true;
    return false;
}

inline std::string IdOf(uint16_t vendor, uint16_t product, int copy = 1) {
    char text[24];
    if (copy > 1) std::snprintf(text, sizeof(text), "%04x:%04x#%d", vendor, product, copy); else std::snprintf(text, sizeof(text), "%04x:%04x", vendor, product);
    return text;
}

/// What works without asking anything. Only where its maker says which axis is which: with the others, a wrong guess is a car that
/// accelerates by itself, so the player is asked once.
inline Setup Factory(const Device& d) {
    using namespace pads;
    Setup s;
    s.wheel = d.id;
    s.name = d.name;
    for (int i = 0; i < 4; ++i) s.buttons.push_back({d.id, kCross + i, 1u << i});
    unsigned vendor = 0, product = 0;
    if (sscanf_s(d.id.c_str(), "%4x:%4x", &vendor, &product) != 2) return s;
    // The ones that move with gears or a belt are weak. The others are left low: some can hurt a hand.
    if (vendor == 0x046D || vendor == 0x044F) s.force = product == 0xC268 || product == 0xC269 || product == 0xC272 ? 20 : 50;
    const bool play = vendor == 0x046D && (product == 0xC24F || product == 0xC266), xbox = vendor == 0x046D && (product == 0xC262 || product == 0xC26E);
    if (!play && !xbox) return s;
    s.turn = {d.id, 0, -1, 0.5f, 1.0f};
    // Released, its pedals are at the end of the axis.
    s.gas = {d.id, 1, -1, 0.98f, 0.02f};
    s.brake = {d.id, 5, -1, 0.98f, 0.02f};
    s.clutch = {d.id, 6, -1, 0.95f, 0.05f};
    static constexpr uint32_t sony[] = {kA, kX, kB, kY, kR1, kL1, 0, 0, kView, kMenu, kR3, kL3}, microsoft[] = {kA, kB, kX, kY, kR1, kL1, kMenu, kView, kR3, kL3};
    const auto add = [&](const uint32_t* all, int n) { for (int i = 0; i < n; ++i) if (all[i] != 0) s.buttons.push_back({d.id, i, all[i]}); };
    if (play) add(sony, 12); else add(microsoft, 10);
    return s;
}

// ---- The file.

inline std::string Text(const std::vector<Setup>& all) {
    std::string out = "# Steering wheels of Scarlett. F1 > Settings writes it.\n";
    char line[160];
    for (const Setup& s : all) {
        out += "[" + s.wheel + "]\nname=" + s.name + "\n";
        const auto source = [&](const char* name, const Source& x) {
            if (!x.Set()) return;
            if (x.axis >= 0) std::snprintf(line, sizeof(line), "%s=%s axis %d %.3f %.3f\n", name, x.device.c_str(), x.axis, x.rest, x.full);
            else std::snprintf(line, sizeof(line), "%s=%s button %d\n", name, x.device.c_str(), x.button);
            out += line;
        };
        source("turn", s.turn);
        source("gas", s.gas);
        source("brake", s.brake);
        source("clutch", s.clutch);
        source("hand", s.hand);
        for (const Range& r : kRanges) out += std::string(r.name) + "=" + std::to_string(s.*r.value) + "\n";
        for (const Button& b : s.buttons) { std::snprintf(line, sizeof(line), "button=%s %d %u\n", b.device.c_str(), b.number, b.pad); out += line; }
    }
    return out;
}

/// A line that is not understood is left out: somebody may have written in it by hand.
inline std::vector<Setup> FromText(const std::string& text) {
    std::vector<Setup> all;
    for (size_t at = 0; at < text.size() && all.size() <= 32;) {
        size_t end = text.find('\n', at);
        if (end == std::string::npos) end = text.size();
        std::string line = text.substr(at, end - at);
        at = end + 1;
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
        if (line.size() > 2 && line.size() < 40 && line.front() == '[' && line.back() == ']') {
            all.emplace_back();
            all.back().wheel = line.substr(1, line.size() - 2);
            continue;
        }
        const size_t cut = line.find('=');
        if (all.empty() || cut == std::string::npos || line.size() > 200) continue;
        Setup& s = all.back();
        const std::string name = line.substr(0, cut), value = line.substr(cut + 1);
        if (name == "name") { s.name = value.substr(0, 64); continue; }
        char device[40]{}, kind[8]{};
        int number = -1;
        float rest = 0, full = 1;
        unsigned pad = 0;
        if (name == "button") {
            if (sscanf_s(value.c_str(), "%39s %d %u", device, unsigned(sizeof(device)), &number, &pad) == 3 && number >= 0 && number < kAllButtons && pad <= 0xFFFF && s.buttons.size() < 64) s.buttons.push_back({device, number, pad});
            continue;
        }
        Source* source = name == "turn" ? &s.turn : name == "gas" ? &s.gas : name == "brake" ? &s.brake : name == "clutch" ? &s.clutch : name == "hand" ? &s.hand : nullptr;
        if (source == nullptr) { SetNumber(s, name, std::atoi(value.c_str())); continue; }
        const int got = sscanf_s(value.c_str(), "%39s %7s %d %f %f", device, unsigned(sizeof(device)), kind, unsigned(sizeof(kind)), &number, &rest, &full);
        if (got == 5 && std::strcmp(kind, "axis") == 0 && number >= 0 && number < kAxes && rest >= 0 && rest <= 1 && full >= 0 && full <= 1) *source = {device, number, -1, rest, full};
        else if (got == 3 && std::strcmp(kind, "button") == 0 && number >= 0 && number < kAllButtons) *source = {device, -1, number, 0, 1};
    }
    return all;
}

}  // namespace scarlett::wheel
