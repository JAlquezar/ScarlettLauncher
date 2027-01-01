// SPDX-License-Identifier: Apache-2.0
// What stops somebody who touches a model face by face, and not by boxes: the shape as the game keeps it, built here from the faces of a file.
// Each face says who is at the other side of each of its edges and how much the surface turns there, as the game says it of its own shapes:
// that is how a wheel goes over the joints of a flat floor without feeling them. Nothing of this file touches the game: ModelSeat.h does.
#pragma once

#include <cstring>
#include <map>

#include "ModelFile.h"

namespace scarlett::ownmodel::solid {

inline constexpr float kSkin = 0.04f;      // what the game adds around every shape, in metres
inline constexpr size_t kBody = 0x150;     // what the game takes for one
inline constexpr uint16_t kNobody = 0xFFFF;
inline constexpr uint8_t kOpen = 0xFF;     // an edge with nobody at the other side
inline constexpr float kStep = 81.169f, kHalfStep = 40.5845f;  // 255 steps in half a turn

/// The blocks that the game reads, all in one: the corners (six bytes each), the faces (sixteen), what each material is, and the material of each face.
struct Mesh {
    std::vector<uint8_t> block;
    size_t corners = 0, faces = 0, atFaces = 0, atMaterials = 0, atWhich = 0;
    Vec low, high, middle, step;
    float radius = 0;
    bool closed = false;  // every edge has somebody at the other side
};

namespace detail {

using ownmodel::detail::Of;
template <class T> void Put(uint8_t* to, size_t at, T v) { std::memcpy(to + at, &v, sizeof(v)); }
struct Triangle { uint16_t corner[3]; uint16_t next[3] = {kNobody, kNobody, kNobody}; uint8_t turn[3] = {kOpen, kOpen, kOpen}; Vec normal; };

inline Vec Cross(const Vec& a, const Vec& b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
inline Vec Less(const Vec& a, const Vec& b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline float Dot(const Vec& a, const Vec& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

/// How much the surface turns from one face to the one at the other side of `edge`, in steps. Nothing where it goes in: there a thing touches both.
inline uint8_t Turn(const Vec& here, const Vec& there, const Vec& edge) {
    const float same = Dot(Cross(there, edge), here) > 0 ? (std::min)((std::max)(Dot(here, there), -1.f), 1.f) : 1.f;
    const float angle = std::acos(same), steps = angle * kStep, down = std::floor(steps);
    const float whole = angle * kHalfStep > steps - down ? down : std::ceil(steps);
    return uint8_t((std::min)((std::max)(whole, 0.f), 254.f));
}

}  // namespace detail

/// Nothing when none of its faces has a surface.
inline Mesh Build(const Shape& shape) {
    using namespace detail;
    Mesh m;
    if (shape.solidFaces.empty()) return m;
    m.low = m.high = shape.solidCorners[shape.solidFaces[0][0]];
    for (const auto& f : shape.solidFaces) for (const uint32_t i : f) for (int a = 0; a < 3; ++a) {
        Of(m.low, a) = (std::min)(Of(m.low, a), Of(shape.solidCorners[i], a));
        Of(m.high, a) = (std::max)(Of(m.high, a), Of(shape.solidCorners[i], a));
    }
    for (int a = 0; a < 3; ++a) {
        Of(m.low, a) -= kSkin;
        Of(m.high, a) += kSkin;
        Of(m.middle, a) = (Of(m.low, a) + Of(m.high, a)) * 0.5f;
        Of(m.step, a) = (Of(m.high, a) - Of(m.middle, a)) / 32767.f;
    }
    const Vec half = Less(m.high, m.middle);
    m.radius = std::sqrt(Dot(half, half));

    // Two corners in the same step are one: only so do two faces know that they touch.
    std::map<std::array<int16_t, 3>, uint16_t> known;
    std::vector<std::array<int16_t, 3>> steps;
    std::vector<Triangle> faces;
    for (const auto& f : shape.solidFaces) {
        Triangle t;
        std::array<int16_t, 3> q[3];
        for (int k = 0; k < 3; ++k) for (int a = 0; a < 3; ++a)
            q[k][size_t(a)] = int16_t((std::min)((std::max)(std::lround((Of(shape.solidCorners[f[size_t(k)]], a) - Of(m.middle, a)) / Of(m.step, a)), -32767l), 32767l));
        // Without a surface it has no side to push to, and the game would divide by nothing.
        int64_t u[3], v[3];
        for (size_t a = 0; a < 3; ++a) { u[a] = int64_t(q[1][a]) - q[0][a]; v[a] = int64_t(q[2][a]) - q[0][a]; }
        if (u[1] * v[2] == u[2] * v[1] && u[2] * v[0] == u[0] * v[2] && u[0] * v[1] == u[1] * v[0]) continue;
        for (int k = 0; k < 3; ++k) {
            const auto at = known.emplace(q[k], uint16_t(steps.size()));
            if (at.second) steps.push_back(q[k]);
            t.corner[k] = at.first->second;
        }
        faces.push_back(t);
    }
    if (faces.empty()) return m;
    const auto place = [&](uint16_t i) {
        Vec p;
        for (int a = 0; a < 3; ++a) Of(p, a) = float(double(steps[i][size_t(a)]) * double(Of(m.step, a)) + double(Of(m.middle, a)));
        return p;
    };
    for (Triangle& t : faces) {
        const Vec b = place(t.corner[1]), n = Cross(Less(place(t.corner[2]), b), Less(place(t.corner[0]), b));
        const float size = std::sqrt(Dot(n, n));
        t.normal = size > 0 ? Vec{n.x / size, n.y / size, n.z / size} : Vec{};
    }

    // Who goes along the same edge the other way. With more than two in one edge, the first that are free.
    std::multimap<std::pair<uint16_t, uint16_t>, std::pair<uint16_t, uint8_t>> edges;
    for (size_t i = 0; i < faces.size(); ++i) for (int k = 0; k < 3; ++k) {
        Triangle& t = faces[i];
        const uint16_t from = t.corner[k], to = t.corner[(k + 1) % 3];
        if (const auto other = edges.find({to, from}); other != edges.end()) {
            t.next[k] = other->second.first;
            faces[other->second.first].next[other->second.second] = uint16_t(i);
            edges.erase(other);
        } else edges.insert({{from, to}, {uint16_t(i), uint8_t(k)}});
    }
    m.closed = edges.empty();
    for (Triangle& t : faces) for (int k = 0; k < 3; ++k)
        if (t.next[k] != kNobody) t.turn[k] = Turn(t.normal, faces[t.next[k]].normal, Less(place(t.corner[(k + 1) % 3]), place(t.corner[k])));
    // Both sides of an edge say the same. In a sheet folded on itself the last decimal decides which one sees it stand out: then it does for both.
    for (size_t i = 0; i < faces.size(); ++i) for (int k = 0; k < 3; ++k) {
        Triangle& t = faces[i];
        if (t.next[k] == kNobody) continue;
        Triangle& o = faces[t.next[k]];
        for (int j = 0; j < 3; ++j) if (o.next[j] == i && o.corner[j] == t.corner[(k + 1) % 3]) t.turn[k] = o.turn[j] = (std::max)(t.turn[k], o.turn[j]);
    }

    const auto round16 = [](size_t n) { return (n + 15) & ~size_t(15); };
    m.corners = steps.size();
    m.faces = faces.size();
    m.atFaces = round16(6 * m.corners);
    m.atMaterials = m.atFaces + 16 * m.faces;
    m.atWhich = m.atMaterials + 16;
    m.block.assign(m.atWhich + round16(m.faces), 0);  // one material, the plain one, and every face has it
    for (size_t i = 0; i < steps.size(); ++i) std::memcpy(&m.block[6 * i], steps[i].data(), 6);
    for (size_t i = 0; i < faces.size(); ++i) {
        uint8_t* const to = &m.block[m.atFaces + 16 * i];
        std::memcpy(to, faces[i].turn, 3);  // and the fourth is what it is: 0, three corners
        std::memcpy(to + 4, faces[i].corner, 6);
        std::memcpy(to + 10, faces[i].next, 6);
    }
    return m;
}

/// Writes in one that the game has just made, still empty, where everything is. `at` is where the block was put, and stays.
inline void Fill(uint8_t* body, const Mesh& m, uintptr_t at, uint32_t held) {
    using namespace detail;
    for (int a = 0; a < 3; ++a) {
        const size_t i = size_t(a) * 4;
        Put(body, 0x20 + i, Of(m.high, a));
        Put(body, 0x30 + i, Of(m.low, a));
        Put(body, 0x40 + i, Of(m.middle, a));
        Put(body, 0x50 + i, Of(m.middle, a));
        Put(body, 0x90 + i, Of(m.step, a));
        Put(body, 0xA0 + i, Of(m.middle, a));
    }
    Put(body, 0x9C, 0.f);  // what the game does not clean when it makes one
    Put(body, 0xAC, 0.f);
    body[0x11] |= 0x40;  // its edges say how much they turn
    Put(body, 0x14, m.radius);
    Put(body, 0x2C, kSkin);
    Put(body, 0x3C, held);
    Put(body, 0x84, uint16_t(m.corners));  // the same as the one of 32 bits: the game writes both
    Put(body, 0x88, uint64_t(at + m.atFaces));
    Put(body, 0xB0, uint64_t(at));
    Put(body, 0xD0, uint32_t(m.corners));
    Put(body, 0xD4, uint32_t(m.faces));
    body[0xD8] = 1;      // the blocks are not of the game: it never gives them back
    body[0xD9] = m.closed ? 1 : 0;
    Put(body, 0xF0, uint64_t(at + m.atMaterials));
    body[0x110] = 1;
    Put(body, 0x118, uint64_t(at + m.atWhich));
    body[0x120] = 1;     // how many materials
}

}  // namespace scarlett::ownmodel::solid
