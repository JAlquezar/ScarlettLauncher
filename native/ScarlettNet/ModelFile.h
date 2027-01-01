// SPDX-License-Identifier: Apache-2.0
// The models that the resources bring: a file of text with the corners, the faces and the boxes of collision of a shape, and nothing of the
// game. This is the reading of that file, which comes from a server that nobody knows: whatever it says, what comes out of here has a limit
// and each number is in its place. Nothing of it touches the game. The same rules are in ModelFile.cs of ScarlettServer, with the same examples.
#pragma once

#include <algorithm>
#include <cmath>
#include <utility>

#include "PlacedMap.h"

namespace scarlett::ownmodel {

using places::Wrong;

/// The game draws a model by pieces, and these are the corners and the faces that fit in each one.
inline constexpr size_t kMostCorners = 126, kMostFaces = 76, kMostPieces = 512;
inline constexpr size_t kMostBytes = 4u << 20, kMostBoxes = 64;
inline constexpr uint32_t kLeastPicture = 16;
inline constexpr double kFarthest = 64, kMostTurns = 3.99, kThinnest = 0.01;
inline constexpr double kSlack = 2e-5;  // what a float can be off by at that distance
inline constexpr const char* kFirstLine = "scarlett-model 1";

using Vec = places::Spot;
struct Corner { Vec at, normal; float u = 0, v = 0; };
struct Face { uint8_t a = 0, b = 0, c = 0; };  // corners of its piece, from zero, against the clock when they are seen from outside
struct Piece { uint32_t firstCorner = 0, corners = 0, firstFace = 0, faces = 0; };
struct Box { Vec low, high; };

struct Shape {
    std::vector<Corner> corners;
    std::vector<Face> faces;
    std::vector<Piece> pieces;
    std::vector<Box> boxes;
    Vec low, high;              // what it takes up
    uint8_t color[3] = {204, 204, 204};
    std::string picture;        // a file next to it, or nothing
};

namespace detail {

inline bool IsPicture(std::string_view t) {
    if (t.size() <= 4 || t.size() > 64) return false;
    const auto plain = [](char c) { return c >= 'A' && c <= 'Z' ? char(c + 32) : c; };
    for (size_t i = 0; i < 4; ++i) if (plain(t[t.size() - 4 + i]) != ".png"[i]) return false;
    for (const char c : t.substr(0, t.size() - 4)) if (!((plain(c) >= 'a' && plain(c) <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-')) return false;
    return true;
}
inline float Of(const Vec& v, int axis) { return axis == 0 ? v.x : axis == 1 ? v.y : v.z; }
inline float& Of(Vec& v, int axis) { return axis == 0 ? v.x : axis == 1 ? v.y : v.z; }

class Reading {
public:
    explicit Reading(Shape& out) : out_(out) {}

    bool Line(places::detail::Words& w) {
        const std::string_view kind = w.Next();
        bool ok = false;
        if (kind == "corner") ok = ReadCorner(w);
        else if (kind == "face") ok = ReadFace(w);
        else if (kind == "piece") ok = ReadPiece(w);
        else if (kind == "box") ok = ReadBox(w);
        else if (kind == "color") ok = ReadColor(w);
        else if (kind == "picture") ok = ReadPicture(w);
        else w.No("'" + std::string(kind) + "' is not known: a line begins with piece, corner, face, box, color or picture");
        return ok && (!w.More() || w.No("there is something left over: '" + std::string(w.Next()) + "'"));
    }
    /// Once all of it is read.
    std::string Missing() const {
        if (out_.pieces.empty()) return "it has no pieces";
        if (std::string last = Unfinished(); !last.empty()) return last;
        float most = 0;
        for (int a = 0; a < 3; ++a) most = (std::max)(most, Of(out_.high, a) - Of(out_.low, a));
        return most < kThinnest - kSlack ? "it is smaller than a centimetre" : "";
    }

private:
    using Words = places::detail::Words;

    std::string Unfinished() const { return !out_.pieces.empty() && out_.pieces.back().faces == 0 ? "piece " + std::to_string(out_.pieces.size()) + " has no faces" : ""; }
    static bool Place(Words& w, Vec& v) { return w.Number("x", -kFarthest, kFarthest, v.x) && w.Number("y", -kFarthest, kFarthest, v.y) && w.Number("z", -kFarthest, kFarthest, v.z); }

    bool ReadPiece(Words& w) {
        if (std::string before = Unfinished(); !before.empty()) return w.No(before);
        if (out_.pieces.size() == kMostPieces) return w.No("a model has up to " + std::to_string(kMostPieces) + " pieces");
        out_.pieces.push_back({uint32_t(out_.corners.size()), 0, uint32_t(out_.faces.size()), 0});
        return true;
    }
    bool ReadCorner(Words& w) {
        if (out_.pieces.empty()) return w.No("the first piece has not begun: it needs a line that says piece");
        Piece& p = out_.pieces.back();
        if (p.corners == kMostCorners) return w.No("a piece has up to " + std::to_string(kMostCorners) + " corners");
        Corner c;
        if (!Place(w, c.at)) return false;
        for (int a = 0; a < 3; ++a) if (!w.Number("the normal", -1, 1, Of(c.normal, a))) return false;
        if (!w.Number("u", -kMostTurns, kMostTurns, c.u) || !w.Number("v", -kMostTurns, kMostTurns, c.v)) return false;
        const float size = c.normal.x * c.normal.x + c.normal.y * c.normal.y + c.normal.z * c.normal.z;
        if (size < 0.25f) return w.No("its normal is too short: it says where the surface looks, and it measures 1");
        const float one = 1 / std::sqrt(size);
        c.normal = {c.normal.x * one, c.normal.y * one, c.normal.z * one};
        if (out_.corners.empty()) out_.low = out_.high = c.at;
        for (int a = 0; a < 3; ++a) { Of(out_.low, a) = (std::min)(Of(out_.low, a), Of(c.at, a)); Of(out_.high, a) = (std::max)(Of(out_.high, a), Of(c.at, a)); }
        out_.corners.push_back(c);
        ++p.corners;
        return true;
    }
    bool ReadFace(Words& w) {
        if (out_.pieces.empty() || out_.pieces.back().corners < 3) return w.No("a face comes after the corners of its piece, and there are not three yet");
        Piece& p = out_.pieces.back();
        if (p.faces == kMostFaces) return w.No("a piece has up to " + std::to_string(kMostFaces) + " faces");
        uint32_t of[3]{};
        for (uint32_t& one : of) {
            const std::string_view t = w.Next();
            bool number = !t.empty() && t.size() <= 3;
            for (const char c : t) { number = number && c >= '0' && c <= '9'; one = one * 10 + uint32_t(c - '0'); }
            if (!number || one < 1 || one > p.corners) return w.No("a face needs three corners of its piece, from 1 to " + std::to_string(p.corners) + (t.empty() ? "" : ", and it has '" + std::string(t) + "'"));
        }
        if (of[0] == of[1] || of[1] == of[2] || of[0] == of[2]) return w.No("the three corners of a face are different ones");
        out_.faces.push_back({uint8_t(of[0] - 1), uint8_t(of[1] - 1), uint8_t(of[2] - 1)});
        ++p.faces;
        return true;
    }
    bool ReadBox(Words& w) {
        if (out_.boxes.size() == kMostBoxes) return w.No("a model has up to " + std::to_string(kMostBoxes) + " boxes");
        Box b;
        if (!Place(w, b.low) || !Place(w, b.high)) return false;
        for (int a = 0; a < 3; ++a) if (Of(b.high, a) - Of(b.low, a) < kThinnest - kSlack) return w.No("a box goes from its lowest corner to its highest one, and each side has a centimetre at least");
        out_.boxes.push_back(b);
        return true;
    }
    bool ReadColor(Words& w) {
        if (colored_ || !out_.picture.empty()) return w.No("a model has one color or one picture");
        colored_ = w.Colour(out_.color[0]) && w.Colour(out_.color[1]) && w.Colour(out_.color[2]);
        return colored_;
    }
    bool ReadPicture(Words& w) {
        if (colored_ || !out_.picture.empty()) return w.No("a model has one color or one picture");
        const std::string_view t = w.Next();
        if (!IsPicture(t)) return w.No("the picture is a file .png that is next to the model, with letters, numbers, _ and -" + (t.empty() ? std::string() : ", and it has '" + std::string(t) + "'"));
        out_.picture = t;
        return true;
    }

    Shape& out_;
    bool colored_ = false;
};

}  // namespace detail

/// Reads a model. Half a shape is of no use, so with a single line that is wrong there is no model: false, and why.
inline bool Read(std::string_view text, Shape& out, std::vector<Wrong>& wrong) {
    out = {};
    wrong.clear();
    if (text.size() > kMostBytes) { wrong.push_back({0, "it is over " + std::to_string(kMostBytes >> 20) + " MB"}); return false; }
    if (text.size() >= 3 && text.substr(0, 3) == "\xEF\xBB\xBF") text.remove_prefix(3);
    detail::Reading reading(out);
    bool begun = false;
    int line = 0;
    while (!text.empty() && wrong.size() < places::kMostWrong) {
        const size_t end = text.find('\n');
        std::string_view one = text.substr(0, end);
        text.remove_prefix(end == std::string_view::npos ? text.size() : end + 1);
        ++line;
        while (!one.empty() && (one.back() == '\r' || one.back() == ' ' || one.back() == '\t')) one.remove_suffix(1);
        if (!begun) {
            if (one.empty()) continue;
            if (one != kFirstLine) { wrong.push_back({line, std::string("a model begins with the line: ") + kFirstLine}); return false; }
            begun = true;
            continue;
        }
        if (one.size() > places::kMostLine) { wrong.push_back({line, "it has more than " + std::to_string(places::kMostLine) + " letters"}); continue; }
        places::detail::Words w(one);
        if (w.More() && !reading.Line(w)) wrong.push_back({line, w.Why()});
    }
    if (!begun) { wrong.push_back({1, std::string("a model begins with the line: ") + kFirstLine}); return false; }
    if (wrong.empty()) if (std::string missing = reading.Missing(); !missing.empty()) wrong.push_back({0, std::move(missing)});
    if (wrong.empty()) return true;
    out = {};
    return false;
}

/// A model is called as its file, in small letters. Nothing when that is not a name.
inline std::string NameOf(std::string path) {
    for (char& c : path) c = c == '\\' ? '/' : c >= 'A' && c <= 'Z' ? char(c + 32) : c;
    const size_t folder = path.rfind('/');
    std::string name = folder == std::string::npos ? path : path.substr(folder + 1);
    if (const size_t dot = name.rfind('.'); dot != std::string::npos) name.resize(dot);
    uint64_t key = 0;
    return name.compare(0, 2, "0x") != 0 && places::detail::Model(name, key) ? name : std::string();
}
/// Where its picture is, from where it is.
inline std::string BesideOf(const std::string& path, const std::string& picture) {
    const size_t folder = path.find_last_of("/\\");
    return folder == std::string::npos ? picture : path.substr(0, folder + 1) + picture;
}
inline bool FitsPicture(uint32_t side) { return side >= kLeastPicture && (side & (side - 1)) == 0; }

}  // namespace scarlett::ownmodel
