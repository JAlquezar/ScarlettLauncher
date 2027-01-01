// SPDX-License-Identifier: Apache-2.0
// Maps of objects that the resources bring: a file of text with things that the game already has, where they are and how, and lights.
// This is the reading of that file, which comes from a server that nobody knows: whatever it says, what comes out of here has a limit
// and is made of numbers. Nothing of it touches the game. The same rules are in MapFile.cs of ScarlettServer, with the same examples.
#pragma once

#include "ModelKey.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace scarlett::places {

inline constexpr size_t kMostBytes = 1u << 20, kMostLine = 400, kMostWords = 24, kMostObjects = 4096, kMostLights = 1024, kMostHides = 256, kMostParts = 64, kMostWrong = 20;
inline constexpr double kFarthest = 50000;  // metres from the middle of the world, in any direction
inline constexpr const char* kFirstLine = "scarlett-map 1";

struct Spot { float x = 0, y = 0, z = 0; };
inline bool operator==(const Spot& a, const Spot& b) { return a.x == b.x && a.y == b.y && a.z == b.z; }

struct Object {
    uint64_t model = 0;
    Spot at, turn;              // degrees, as the scripts give them
    float sight = 150;          // metres
    bool solid = true, chosen = false;  // chosen: its author said from how far it is seen
    int line = 0;
    bool Same(const Object& o) const { return model == o.model && at == o.at && turn == o.turn && sight == o.sight && solid == o.solid && chosen == o.chosen; }
};

struct Light {
    Spot at;
    uint8_t red = 255, green = 236, blue = 200;
    float range = 10, power = 5, sight = 100;
};

/// Pieces of the city with that model that touch the sphere, and that are not seen nor touched.
struct Hide {
    uint64_t model = 0;
    Spot at;
    float radius = 1;
    bool Same(const Hide& o) const { return model == o.model && at == o.at && radius == o.radius; }
};

/// A part of the city that the game has and keeps out of sight.
struct Part { uint64_t key = 0; int line = 0; };

struct Map {
    std::vector<Object> objects;
    std::vector<Light> lights;
    std::vector<Hide> hides;
    std::vector<Part> parts;
    bool Empty() const { return objects.empty() && lights.empty() && hides.empty() && parts.empty(); }
};

/// What is wrong in a line, in words for the person who wrote it.
struct Wrong { int line = 0; std::string why; };

namespace detail {

/// Like -12.5 and nothing else: not 1e9, nor inf, nor a comma.
inline bool Number(std::string_view t, double low, double high, double& out) {
    const bool minus = !t.empty() && t[0] == '-';
    if (minus) t.remove_prefix(1);
    double whole = 0, part = 0, unit = 1;
    size_t digits = 0, after = 0;
    bool dot = false;
    for (const char c : t) {
        if (c == '.' && !dot && digits != 0) { dot = true; continue; }
        if (c < '0' || c > '9') return false;
        if (!dot) { if (++digits > 9) return false; whole = whole * 10 + (c - '0'); }
        else { if (++after > 9) return false; unit /= 10; part += (c - '0') * unit; }
    }
    if (digits == 0 || (dot && after == 0)) return false;
    const double v = minus ? -(whole + part) : whole + part;
    if (v < low || v > high) return false;
    out = v;
    return true;
}

/// The name of a model, or its number of 64 bits as 0x and 16 digits.
inline bool Model(std::string_view t, uint64_t& out) {
    if (t.empty() || t.size() > 64) return false;
    if (t.size() == 18 && t[0] == '0' && (t[1] == 'x' || t[1] == 'X')) {
        uint64_t v = 0;
        for (const char c : t.substr(2)) {
            const int d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
            if (d < 0) return false;
            v = v << 4 | uint64_t(d);
        }
        out = v;
        return v > UINT32_MAX;
    }
    if (t[0] >= '0' && t[0] <= '9') return false;
    for (const char c : t) if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-')) return false;
    out = abi::MurmurHash3_x64_128_Lo(std::string(t).c_str());
    return true;
}

/// A line cut in words. Each thing that is read says what it wanted when it is not there.
class Words {
public:
    explicit Words(std::string_view line) {
        for (size_t i = 0; i < line.size() && words_.size() < kMostWords;) {
            while (i < line.size() && (line[i] == ' ' || line[i] == '\t')) ++i;
            if (i >= line.size() || line[i] == '#') break;
            const size_t from = i;
            while (i < line.size() && line[i] != ' ' && line[i] != '\t') ++i;
            words_.push_back(line.substr(from, i - from));
        }
    }
    bool More() const { return at_ < words_.size(); }
    std::string_view Next() { return More() ? words_[at_++] : std::string_view{}; }

    bool Number(const char* of, double low, double high, float& out) {
        const std::string_view t = Next();
        double v = 0;
        if (detail::Number(t, low, high, v)) { out = float(v); return true; }
        return No(std::string("'") + of + "' needs a number from " + Said(low) + " to " + Said(high) + (t.empty() ? "" : ", and it has '" + std::string(t) + "'"));
    }
    bool Place(Spot& out) { return Number("x", -kFarthest, kFarthest, out.x) && Number("y", -kFarthest, kFarthest, out.y) && Number("z", -kFarthest, kFarthest, out.z); }
    bool Model(uint64_t& out) {
        const std::string_view t = Next();
        return detail::Model(t, out) || No(t.empty() ? "the name of the model is missing" : "'" + std::string(t) + "' is not the name of a model: it has letters, numbers and _, or it is 0x and 16 digits");
    }
    bool YesNo(const char* of, bool& out) {
        const std::string_view t = Next();
        if (t == "yes" || t == "no") { out = t == "yes"; return true; }
        return No(std::string("'") + of + "' is yes or no" + (t.empty() ? "" : ", and it has '" + std::string(t) + "'"));
    }
    bool Colour(uint8_t& out) { float v = 0; if (!Number("color", 0, 255, v)) return false; out = uint8_t(v); return true; }
    bool No(std::string why) { why_ = std::move(why); return false; }
    const std::string& Why() const { return why_; }

private:
    static std::string Said(double v) { char t[32]; std::snprintf(t, sizeof(t), "%g", v); return t; }
    std::vector<std::string_view> words_;
    size_t at_ = 0;
    std::string why_;
};

inline bool ReadObject(Words& w, Object& o) {
    if (!w.Model(o.model) || !w.Place(o.at)) return false;
    while (w.More()) {
        const std::string_view what = w.Next();
        bool ok = false;
        if (what == "heading") ok = w.Number("heading", -360, 360, o.turn.z);
        else if (what == "turn") ok = w.Number("turn", -360, 360, o.turn.x) && w.Number("turn", -360, 360, o.turn.y) && w.Number("turn", -360, 360, o.turn.z);
        else if (what == "solid") ok = w.YesNo("solid", o.solid);
        else if (what == "distance") ok = o.chosen = w.Number("distance", 5, 300, o.sight);
        else w.No("an object does not have '" + std::string(what) + "': it has heading, turn, solid and distance");
        if (!ok) return false;
    }
    return true;
}

inline bool ReadLight(Words& w, Light& l) {
    if (!w.Place(l.at)) return false;
    while (w.More()) {
        const std::string_view what = w.Next();
        bool ok = false;
        if (what == "color") ok = w.Colour(l.red) && w.Colour(l.green) && w.Colour(l.blue);
        else if (what == "range") ok = w.Number("range", 0.5, 50, l.range);
        else if (what == "power") ok = w.Number("power", 0.1, 20, l.power);
        else if (what == "distance") ok = w.Number("distance", 5, 200, l.sight);
        else w.No("a light does not have '" + std::string(what) + "': it has color, range, power and distance");
        if (!ok) return false;
    }
    return true;
}

inline bool ReadHide(Words& w, Hide& h) {
    if (!w.Model(h.model) || !w.Place(h.at)) return false;
    while (w.More()) {
        const std::string_view what = w.Next();
        if (what != "radius") return w.No("what is hidden does not have '" + std::string(what) + "': it has radius");
        if (!w.Number("radius", 0.1, 25, h.radius)) return false;
    }
    return true;
}

inline bool ReadPart(Words& w, Part& p) {
    const std::string_view name = w.Next();
    if (!Model(name, p.key)) return w.No(name.empty() ? "the name of the part is missing" : "'" + std::string(name) + "' is not the name of a part: it has letters, numbers and _, or it is 0x and 16 digits");
    return !w.More() || w.No("a part only has its name, and there is '" + std::string(w.Next()) + "'");
}

template <class T>
bool Keep(std::vector<T>& all, size_t most, T&& one, const char* what, Words& w) {
    if (all.size() >= most) return w.No("a map has up to " + std::to_string(most) + " " + what + ": this one and the next ones are left out");
    all.push_back(std::move(one));
    return true;
}

}  // namespace detail

/// Reads a map. A line that is wrong is left out and told, and the others stay. False when it is not a map at all.
inline bool Read(std::string_view text, Map& out, std::vector<Wrong>& wrong) {
    out = {};
    if (text.size() > kMostBytes) { wrong.push_back({0, "it is over " + std::to_string(kMostBytes >> 10) + " KB"}); return false; }
    if (text.size() >= 3 && text.substr(0, 3) == "\xEF\xBB\xBF") text.remove_prefix(3);  // some editors on Windows write this mark
    bool begun = false, full[4]{};
    int line = 0;
    while (!text.empty()) {
        const size_t end = text.find('\n');
        std::string_view one = text.substr(0, end);
        text.remove_prefix(end == std::string_view::npos ? text.size() : end + 1);
        ++line;
        while (!one.empty() && (one.back() == '\r' || one.back() == ' ' || one.back() == '\t')) one.remove_suffix(1);
        if (!begun) {
            if (one.empty()) continue;
            if (one != kFirstLine) { wrong.push_back({line, std::string("a map begins with the line: ") + kFirstLine}); return false; }
            begun = true;
            continue;
        }
        const auto tell = [&](const std::string& why) { if (wrong.size() < kMostWrong) wrong.push_back({line, why}); };
        if (one.size() > kMostLine) { tell("it has more than " + std::to_string(kMostLine) + " letters"); continue; }
        detail::Words w(one);
        if (!w.More()) continue;
        const std::string_view kind = w.Next();
        bool ok = false;
        bool* fills = nullptr;
        if (kind == "object") {
            Object o;
            o.line = line;
            ok = detail::ReadObject(w, o);
            if (ok && !(ok = detail::Keep(out.objects, kMostObjects, std::move(o), "objects", w))) fills = &full[0];
        } else if (kind == "light") {
            Light l;
            ok = detail::ReadLight(w, l);
            if (ok && !(ok = detail::Keep(out.lights, kMostLights, std::move(l), "lights", w))) fills = &full[1];
        } else if (kind == "hide") {
            Hide h;
            ok = detail::ReadHide(w, h);
            if (ok && !(ok = detail::Keep(out.hides, kMostHides, std::move(h), "pieces hidden", w))) fills = &full[2];
        } else if (kind == "show") {
            Part p;
            p.line = line;
            ok = detail::ReadPart(w, p);
            if (ok && !(ok = detail::Keep(out.parts, kMostParts, std::move(p), "parts of the city", w))) fills = &full[3];
        } else w.No("'" + std::string(kind) + "' is not known: a line begins with object, light, hide or show");
        if (ok || (fills != nullptr && std::exchange(*fills, true))) continue;
        tell(w.Why());
    }
    if (!begun) { wrong.push_back({1, std::string("a map begins with the line: ") + kFirstLine}); return false; }
    return true;
}

}  // namespace scarlett::places
