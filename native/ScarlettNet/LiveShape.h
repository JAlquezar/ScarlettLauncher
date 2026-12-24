// SPDX-License-Identifier: Apache-2.0
// How the body of a vehicle is bent, as it travels: the points in millimetres, the groups of the model they belong to and the
// parts that came off. It goes in pieces, because it does not fit in one packet. Same bytes as Snet2LiveWire.Shape.cs.
#pragma once

#include "LiveWire.h"

#include <algorithm>
#include <cmath>

namespace scarlett::live {

struct Shape {
    static constexpr size_t kPoints = 2048, kGroups = 256, kLoose = 64, kPartBytes = 900, kParts = 16, kHead = 10;
    static constexpr uint16_t kGroupNumbers = 4096;

    struct Point { int16_t x = 0, y = 0, z = 0; };
    std::vector<Point> points;
    std::vector<uint16_t> groups;
    std::vector<uint32_t> loose;

    /// As it left the factory.
    bool Whole() const { return points.empty() && loose.empty(); }

    /// Millimetres between the two at the point where they differ most. Infinite when they cannot be compared.
    static double Apart(const Shape& a, const Shape& b) {
        if (a.groups != b.groups || a.points.size() != b.points.size()) return HUGE_VAL;
        double most = 0;
        for (size_t i = 0; i < a.points.size(); ++i) {
            const double x = a.points[i].x - b.points[i].x, y = a.points[i].y - b.points[i].y, z = a.points[i].z - b.points[i].z;
            most = (std::max)(most, x * x + y * y + z * z);
        }
        return std::sqrt(most);
    }
    bool Lost(uint32_t part) const { return std::find(loose.begin(), loose.end(), part) != loose.end(); }
    /// Something came off `a` that is still on `b`.
    static bool MoreLost(const Shape& a, const Shape& b) { return std::any_of(a.loose.begin(), a.loose.end(), [&](uint32_t p) { return !b.Lost(p); }); }
    static bool SameLost(const Shape& a, const Shape& b) { return !MoreLost(a, b) && !MoreLost(b, a); }
};

inline Bytes Encode(const Shape& s) {
    detail::Writer w;
    w.U16(static_cast<uint16_t>(s.points.size())); w.U16(static_cast<uint16_t>(s.groups.size())); w.U16(static_cast<uint16_t>(s.loose.size()));
    for (const Shape::Point& p : s.points) { w.U16(static_cast<uint16_t>(p.x)); w.U16(static_cast<uint16_t>(p.y)); w.U16(static_cast<uint16_t>(p.z)); }
    for (uint16_t g : s.groups) w.U16(g);
    for (uint32_t p : s.loose) w.U32(p);
    return std::move(w.b);
}

inline bool Decode(const Bytes& b, Shape& s) {
    detail::Reader r(b.data(), b.size());
    const size_t points = r.U16(), groups = r.U16(), loose = r.U16();
    if (!r.Ok() || points > Shape::kPoints || groups > Shape::kGroups || loose > Shape::kLoose || (points == 0) != (groups == 0) ||
        b.size() != 6 + points * 6 + groups * 2 + loose * 4) return false;
    s = Shape{};
    s.points.resize(points);
    for (Shape::Point& p : s.points) { p.x = r.I16(); p.y = r.I16(); p.z = r.I16(); }
    int last = -1;
    for (size_t i = 0; i < groups; ++i) {
        const uint16_t g = r.U16();
        if (g <= last || g >= Shape::kGroupNumbers) return false;
        last = g;
        s.groups.push_back(g);
    }
    for (size_t i = 0; i < loose; ++i) s.loose.push_back(r.U32());
    return r.Ok();
}

struct ShapePart { uint32_t netId = 0, version = 0; uint8_t part = 0, parts = 1; Bytes bytes; };

inline Bytes Encode(const ShapePart& m) {
    detail::Writer w;
    w.U32(m.netId); w.U32(m.version); w.U8(m.part); w.U8(m.parts);
    w.b.insert(w.b.end(), m.bytes.begin(), m.bytes.end());
    return std::move(w.b);
}
inline bool Decode(const Bytes& b, ShapePart& m) {
    detail::Reader r(b.data(), b.size());
    m.netId = r.U32(); m.version = r.U32(); m.part = r.U8(); m.parts = r.U8();
    if (!r.Ok() || m.parts < 1 || m.parts > Shape::kParts || m.part >= m.parts || b.size() <= Shape::kHead || b.size() > Shape::kHead + Shape::kPartBytes) return false;
    m.bytes.assign(b.begin() + Shape::kHead, b.end());
    return true;
}

inline std::vector<ShapePart> Split(uint32_t netId, uint32_t version, const Shape& s) {
    const Bytes all = Encode(s);
    const size_t parts = (all.size() + Shape::kPartBytes - 1) / Shape::kPartBytes;
    std::vector<ShapePart> out;
    for (size_t i = 0; i < parts; ++i) {
        ShapePart p{netId, version, static_cast<uint8_t>(i), static_cast<uint8_t>(parts), {}};
        p.bytes.assign(all.begin() + static_cast<std::ptrdiff_t>(i * Shape::kPartBytes), all.begin() + static_cast<std::ptrdiff_t>((std::min)(all.size(), (i + 1) * Shape::kPartBytes)));
        out.push_back(std::move(p));
    }
    return out;
}

/// Joins the pieces of the newest version, whatever their order.
class ShapeJoin {
public:
    /// True when this was the last piece that was missing.
    bool Add(const ShapePart& p, Shape& out) {
        if (parts_.size() != p.parts || version_ != p.version) { parts_.assign(p.parts, Bytes{}); version_ = p.version; }
        parts_[p.part] = p.bytes;
        Bytes all;
        for (const Bytes& b : parts_) { if (b.empty()) return false; all.insert(all.end(), b.begin(), b.end()); }
        parts_.clear();
        return Decode(all, out);
    }

private:
    uint32_t version_ = 0;
    std::vector<Bytes> parts_;
};

}  // namespace scarlett::live
