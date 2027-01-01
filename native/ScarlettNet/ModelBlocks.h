// SPDX-License-Identifier: Apache-2.0
// The two blocks of numbers in which the game keeps the shape of a model: its corners, and its faces by pieces. One of its own models lends its
// place to each one of ours. Its blocks are read first, and each thing in them has to be where it is expected (the corners in its box, the
// faces looking where their corners do, each piece inside of its sphere): only then ours are written in the same way. Nothing here touches the game.
#pragma once

#include "ModelFile.h"

#include <cstring>

namespace scarlett::ownmodel {

/// What the model that lends its place has.
struct Lent {
    struct Look { Vec at, normal; uint32_t packed = 0, surface = 0; };
    std::vector<Look> corners;
    std::vector<uint8_t> head;  // the first bytes of its block of corners
    uint32_t axis = 0;          // the one that is kept with fewer bits
    uint32_t pieces = 0, faces = 0;
    bool withClock = false;     // its faces go with the clock when they are seen from outside
};
struct Blocks { std::vector<uint8_t> corners, faces; uint32_t pieceCount = 0, faceCount = 0, cornerCount = 0; };

namespace blocks {

inline constexpr size_t kHead = 128, kEach = 24;  // bytes before the corners, and of each corner in all its rows
// Where each row begins, in corners: place, normal, surface and the two places in a picture.
inline constexpr size_t kPlaces = 0, kNormals = 8, kSurfaces = 12, kPictures = 16, kPictures2 = 20;
inline constexpr struct { size_t row; uint32_t format; } kRows[] = {{kPlaces, 0x42}, {kSurfaces, 0x26}, {kNormals, 0x21}, {kPictures, 0x28}, {kPictures2, 0x28}};
inline constexpr size_t kLowAt = 0x60, kAxisAt = 0x6C, kStepAt = 0x70;
inline constexpr float kReach = 128;  // the centres of the pieces, in metres

template <class T> T Get(const uint8_t* at) { T v; std::memcpy(&v, at, sizeof(T)); return v; }
template <class T> void Set(uint8_t* at, T v) { std::memcpy(at, &v, sizeof(T)); }

/// A place has 24, 24 and 16 bits. This is which one each of x, y and z has.
inline int SlotOf(uint32_t axis, int of) { return axis == 0 ? 2 - of : axis == 1 ? (of == 0 ? 1 : of == 1 ? 2 : 0) : of; }
inline uint32_t MostOf(int slot) { return slot == 2 ? 0xFFFF : 0xFFFFFF; }
inline uint32_t Part(uint64_t u, int slot) { return slot == 0 ? uint32_t(u >> 8) & 0xFFFFFF : slot == 1 ? uint32_t(u >> 32 & 0xFFFF) << 8 | uint32_t(u & 0xFF) : uint32_t(u >> 48); }
inline uint64_t Join(const uint32_t (&q)[3]) { return uint64_t(q[0]) << 8 | uint64_t(q[1] >> 8) << 32 | (q[1] & 0xFF) | uint64_t(q[2]) << 48; }

/// A direction folded in a square: ten bits for each side.
inline uint32_t PackNormal(const Vec& n) {
    const float all = std::fabs(n.x) + std::fabs(n.y) + std::fabs(n.z);
    float x = n.x / all, y = n.y / all;
    if (n.z < 0) { const float a = (1 - std::fabs(y)) * (x < 0 ? -1.f : 1.f), b = (1 - std::fabs(x)) * (y < 0 ? -1.f : 1.f); x = a; y = b; }
    const auto bits = [](float v) { return uint32_t((std::min)(1023L, (std::max)(0L, std::lround((1 + v) * 512)))); };
    return bits(x) | bits(y) << 10;
}
inline Vec OpenNormal(uint32_t packed) {
    float x = float(packed & 1023) / 512 - 1, y = float(packed >> 10 & 1023) / 512 - 1;
    const float z = 1 - std::fabs(x) - std::fabs(y);
    if (z < 0) { const float a = (1 - std::fabs(y)) * (x < 0 ? -1.f : 1.f), b = (1 - std::fabs(x)) * (y < 0 ? -1.f : 1.f); x = a; y = b; }
    const float size = std::sqrt(x * x + y * y + z * z);
    return {x / size, y / size, z / size};
}
inline float Dot(const Vec& a, const Vec& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline Vec Less(const Vec& a, const Vec& b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline Vec Cross(const Vec& a, const Vec& b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
inline float Size(const Vec& v) { return std::sqrt(Dot(v, v)); }

/// In 16 bits, and never smaller than it was.
inline uint16_t HalfUp(float v) {
    uint32_t u = 0;
    std::memcpy(&u, &v, 4);
    const int e = int(u >> 23 & 0xFF) - 127 + 15;
    if (e <= 0) return 0x0400;
    if (e >= 31) return 0x7BFF;
    return uint16_t((uint32_t(e) << 10 | (u >> 13 & 0x3FF)) + ((u & 0x1FFF) != 0 ? 1 : 0));
}
inline float OpenHalf(uint16_t h) { const int e = h >> 10 & 31; return e == 0 ? 0.f : std::ldexp(1 + float(h & 0x3FF) / 1024, e - 15); }

inline Vec OpenCentre(const uint8_t* piece) {
    const uint32_t a = Get<uint32_t>(piece + 8), b = Get<uint32_t>(piece + 12);
    const float reach = std::ldexp(kReach, int(a >> 28));
    const auto open = [&](uint32_t v) { return reach * (float(v & 0xFFF) / 2047.5f - 1); };
    return {open(a), open(a >> 12), open(b)};
}

}  // namespace blocks

/// @param low,high the box that the game says that the model has @return why it is not what is known, or nothing
inline std::string ReadLentCorners(const uint8_t* at, size_t size, const Vec& low, const Vec& high, Lent& out) {
    using namespace blocks;
    out = {};
    if (size < kHead + 4 * kEach || (size - kHead) % kEach != 0) return "its block of corners has another size";
    const size_t n = (size - kHead) / kEach;
    for (size_t i = 0; i < 8; ++i)
        if (Get<uint32_t>(at + i * 4) != (i < std::size(kRows) ? uint32_t(kHead + kRows[i].row * n) << 7 | kRows[i].format : 0)) return "its rows of corners are others";
    out.axis = Get<uint32_t>(at + kAxisAt);
    if (out.axis > 2) return "its corners are kept in another way";
    Vec least, most;
    for (size_t i = 0; i < n; ++i) {
        Lent::Look c;
        const uint64_t place = Get<uint64_t>(at + kHead + i * 8);
        for (int a = 0; a < 3; ++a) {
            const int slot = SlotOf(out.axis, a);
            const float v = Get<float>(at + kLowAt + slot * 4) + float(Part(place, slot)) * Get<float>(at + kStepAt + slot * 4);
            detail::Of(c.at, a) = v;
            if (!(v > -1000 && v < 1000)) return "its corners are far away";
            detail::Of(least, a) = i == 0 ? v : (std::min)(detail::Of(least, a), v);
            detail::Of(most, a) = i == 0 ? v : (std::max)(detail::Of(most, a), v);
        }
        c.packed = Get<uint32_t>(at + kHead + kNormals * n + i * 4);
        c.surface = Get<uint32_t>(at + kHead + kSurfaces * n + i * 4);
        c.normal = OpenNormal(c.packed);
        out.corners.push_back(c);
    }
    for (int a = 0; a < 3; ++a) {
        const float slack = 0.02f + 0.02f * (detail::Of(high, a) - detail::Of(low, a));
        if (std::fabs(detail::Of(least, a) - detail::Of(low, a)) > slack || std::fabs(detail::Of(most, a) - detail::Of(high, a)) > slack) return "its corners do not fill its box";
    }
    out.head.assign(at, at + kHead);
    return {};
}

/// After the corners. @return why it is not what is known, or nothing
inline std::string ReadLentFaces(const uint8_t* at, size_t size, Lent& out) {
    using namespace blocks;
    const size_t n = out.corners.size();
    if (size < 12 || n == 0) return "its block of faces has another size";
    const uint32_t first = Get<uint32_t>(at), pieces = first & 0x7FFFFFFF, faces = Get<uint32_t>(at + 4);
    if ((first & 0x80000000) == 0 || pieces == 0 || pieces > 2048 || faces == 0 || faces > 65535 || Get<uint32_t>(at + 8) != n) return "its faces are kept in another way";
    if (size != 12 + 16 * size_t(pieces) + 4 * size_t(faces) + ((2 * n + 3) & ~size_t(3))) return "its block of faces has another size";
    const uint8_t* const words = at + 12 + 16 * size_t(pieces);
    uint32_t corner = 0, face = 0, with = 0, against = 0;
    for (uint32_t p = 0; p < pieces; ++p) {
        const uint8_t* const row = at + 12 + 16 * size_t(p);
        const uint32_t counts = Get<uint32_t>(row), starts = Get<uint32_t>(row + 4), corners = (counts & 127) + 1, count = (counts >> 7 & 511) + 1;
        if ((starts & 0xFFFF) != corner || starts >> 16 != face || corner + corners > n || face + count > faces) return "its pieces are kept in another way";
        const Vec centre = OpenCentre(row);
        const float radius = OpenHalf(uint16_t(counts >> 16));
        for (uint32_t i = 0; i < corners; ++i) if (Size(Less(out.corners[corner + i].at, centre)) > radius * 1.05f + 0.1f) return "its pieces are not in their spheres";
        for (uint32_t i = 0; i < count; ++i) {
            const uint32_t w = Get<uint32_t>(words + 4 * size_t(face + i)), a = w & 127, b = w >> 7 & 127, c = w >> 14 & 127;
            if (w >> 21 != p || a >= corners || b >= corners || c >= corners) return "its faces name other corners";
            const Lent::Look &x = out.corners[corner + a], &y = out.corners[corner + b], &z = out.corners[corner + c];
            const Vec looks = Cross(Less(y.at, x.at), Less(z.at, x.at)), says{x.normal.x + y.normal.x + z.normal.x, x.normal.y + y.normal.y + z.normal.y, x.normal.z + y.normal.z + z.normal.z};
            const float both = Size(looks) * Size(says);
            if (both < 1e-9f) continue;
            const float same = Dot(looks, says) / both;
            if (same > 0.5f) ++against;
            else if (same < -0.5f) ++with;
        }
        corner += corners;
        face += count;
    }
    if (corner != n || face != faces) return "its pieces are kept in another way";
    // Nearly all of them have to say the same.
    const uint32_t sure = (std::max)(with, against);
    if (sure * 10 < faces * 7 || (std::min)(with, against) * 10 > sure) return "its faces do not look where their corners do";
    out.withClock = with > against;
    out.pieces = pieces;
    out.faces = faces;
    return {};
}

/// The block of corners of a shape, as the one that was read. Never with fewer than that one had: what was made for its faces has to be right with ours.
inline void BuildCorners(const Shape& s, const Lent& l, Blocks& out) {
    using namespace blocks;
    std::vector<uint32_t> order;
    order.reserve(s.corners.size() + s.pieces.size() + l.corners.size());
    for (size_t p = 0; p < s.pieces.size(); ++p) {
        const Piece& piece = s.pieces[p];
        for (uint32_t i = 0; i < piece.corners; ++i) order.push_back(piece.firstCorner + i);
        size_t want = (std::max)(size_t(4), size_t(piece.corners + 1) & ~size_t(1));
        const size_t before = order.size() - piece.corners;
        if (p + 1 == s.pieces.size() && before + want < l.corners.size()) want = l.corners.size() - before;
        for (size_t i = piece.corners; i < want; ++i) order.push_back(piece.firstCorner + piece.corners - 1);
    }
    const size_t n = order.size();
    out.cornerCount = uint32_t(n);
    out.corners.assign(kHead + kEach * n, 0);
    uint8_t* const at = out.corners.data();
    std::memcpy(at, l.head.data(), kHead);
    for (size_t i = 0; i < std::size(kRows); ++i) Set(at + i * 4, uint32_t(kHead + kRows[i].row * n) << 7 | kRows[i].format);
    float low[3], step[3];
    for (int a = 0; a < 3; ++a) {
        const int slot = SlotOf(l.axis, a);
        low[slot] = detail::Of(s.low, a);
        step[slot] = (std::max)(1e-7f, (detail::Of(s.high, a) - low[slot]) / float(MostOf(slot)) * 1.0001f);
    }
    std::memcpy(at + kLowAt, low, 12);
    std::memcpy(at + kStepAt, step, 12);
    for (size_t i = 0; i < n; ++i) {
        const Corner& c = s.corners[order[i]];
        uint32_t q[3];
        for (int a = 0; a < 3; ++a) {
            const int slot = SlotOf(l.axis, a);
            q[slot] = uint32_t((std::min)((std::max)(0., std::round(double(detail::Of(c.at, a) - low[slot]) / step[slot])), double(MostOf(slot))));
        }
        // What a corner has besides its shape is taken from the one of the game that looks most to the same place.
        const Lent::Look* like = &l.corners[0];
        for (const Lent::Look& one : l.corners) if (Dot(one.normal, c.normal) > Dot(like->normal, c.normal)) like = &one;
        const auto turn = [](float v) { return uint32_t(uint16_t(int16_t(std::lround(v * 8192)))); };
        const uint32_t picture = turn(c.u) | turn(c.v) << 16;
        Set(at + kHead + i * 8, Join(q));
        Set(at + kHead + kNormals * n + i * 4, PackNormal(c.normal) | (like->packed & ~0xFFFFFu));
        Set(at + kHead + kSurfaces * n + i * 4, like->surface);
        Set(at + kHead + kPictures * n + i * 4, picture);
        Set(at + kHead + kPictures2 * n + i * 4, picture);
    }
}

/// The block of faces that goes with the one of corners. It needs all that was read.
inline void BuildFaces(const Shape& s, const Lent& l, Blocks& out) {
    using namespace blocks;
    const size_t pieces = s.pieces.size(), n = out.cornerCount, more = s.faces.size() < l.faces ? l.faces - s.faces.size() : 0, faces = s.faces.size() + more;
    out.pieceCount = uint32_t(pieces);
    out.faceCount = uint32_t(faces);
    out.faces.assign(12 + 16 * pieces + 4 * faces + ((2 * n + 3) & ~size_t(3)), 0);
    uint8_t* const at = out.faces.data();
    Set(at, 0x80000000u | uint32_t(pieces));
    Set(at + 4, uint32_t(faces));
    Set(at + 8, uint32_t(n));
    uint8_t* word = at + 12 + 16 * pieces;
    uint32_t corner = 0, face = 0;
    for (size_t p = 0; p < pieces; ++p) {
        const Piece& piece = s.pieces[p];
        const bool last = p + 1 == pieces;
        const uint32_t corners = last ? uint32_t(n) - corner : (std::max)(4u, (piece.corners + 1) & ~1u), count = piece.faces + (last ? uint32_t(more) : 0);
        uint8_t* const row = at + 12 + 16 * p;
        Vec low = s.corners[piece.firstCorner].at, high = low;
        for (uint32_t i = 0; i < piece.corners; ++i)
            for (int a = 0; a < 3; ++a) { const float v = detail::Of(s.corners[piece.firstCorner + i].at, a); detail::Of(low, a) = (std::min)(detail::Of(low, a), v); detail::Of(high, a) = (std::max)(detail::Of(high, a), v); }
        const auto close = [](float a, float b) { return uint32_t((std::min)(4095L, (std::max)(0L, std::lround(((a + b) / 2 / kReach + 1) * 2047.5f)))); };
        Set(row + 8, close(low.x, high.x) | close(low.y, high.y) << 12);
        Set(row + 12, close(low.z, high.z));
        const Vec centre = OpenCentre(row);
        float radius = 0;
        for (uint32_t i = 0; i < piece.corners; ++i) radius = (std::max)(radius, Size(Less(s.corners[piece.firstCorner + i].at, centre)));
        const float whole = Size(Less(s.high, s.low));
        Set(row, uint32_t(HalfUp(radius * 1.001f + whole / 16384 + 0.001f)) << 16 | (count - 1) << 7 | (corners - 1));
        Set(row + 4, corner | face << 16);
        for (uint32_t i = 0; i < count; ++i, word += 4) {
            const Face f = i < piece.faces ? s.faces[piece.firstFace + i] : Face{};  // the ones that are too many have no surface
            const uint32_t b = l.withClock ? f.c : f.b, c = l.withClock ? f.b : f.c;
            Set(word, uint32_t(p) << 21 | c << 14 | b << 7 | f.a);
        }
        corner += corners;
        face += count;
    }
    for (size_t i = 0; i < n; ++i, word += 2) Set(word, uint16_t(i));
}

}  // namespace scarlett::ownmodel
