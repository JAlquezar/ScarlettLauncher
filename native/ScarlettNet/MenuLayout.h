// SPDX-License-Identifier: Apache-2.0
// The layout of a menu of the game: named elements inside one another, in the binary form that its files use. Here it is
// read as a plain list of marks, and pieces of that list are copied, changed and put somewhere else.
// Kept free of the game so that selfcheck_menu.cpp can run it.
#pragma once

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace scarlett::menu {

/// One mark of the document. An element goes from its Open to its Close, with everything that it holds in between.
struct Mark {
    enum class Kind : uint8_t { Open, Value, Text, Close };
    Kind kind = Kind::Close;
    uint8_t type = 0;            // of a value
    std::string name;            // of an element or a value
    std::vector<uint8_t> bytes;  // an element's three counts, a value's bytes, or the text with its final zero
};

using Piece = std::vector<Mark>;

namespace detail {

constexpr uint8_t kStart[4] = {'R', 'B', 'F', '0'}, kWide[4] = {0xFB, 0xFF, 0x01, 0x00};
constexpr uint8_t kCloseMark = 0xFF, kTextMark = 0xFD;
constexpr size_t kMostNames = 0xFD, kDeepest = 200;

/// Reads past the end give nothing and leave ok in false.
struct Reader {
    const uint8_t* data;
    size_t size, at = 0;
    bool ok = true;
    bool Take(void* out, size_t n) {
        if (!ok || size - at < n) return ok = false;
        std::memcpy(out, data + at, n);
        at += n;
        return true;
    }
    uint8_t Byte() { uint8_t v = 0; Take(&v, 1); return v; }
    int16_t Short() { int16_t v = 0; Take(&v, 2); return v; }
    int32_t Long() { int32_t v = 0; Take(&v, 4); return v; }
    std::vector<uint8_t> Bytes(int64_t n) {
        if (!ok || n < 0 || static_cast<uint64_t>(n) > size - at) { ok = false; return {}; }
        std::vector<uint8_t> v(data + at, data + at + n);
        at += static_cast<size_t>(n);
        return v;
    }
};

/// How many bytes a value of each type has, or -1 for a type that we do not know. A string brings its own length.
inline int SizeOf(uint8_t type) {
    switch (type) {
        case 0x10: case 0x40: return 8;
        case 0x20: case 0x30: return 0;
        case 0x50: return 12;
        default: return -1;
    }
}

}  // namespace detail

/// @returns false when it is not a whole document in the form of this game
inline bool Read(const uint8_t* data, size_t size, Piece& out) {
    using namespace detail;
    out.clear();
    if (data == nullptr || size < 8 || std::memcmp(data, kStart, 4) != 0 || std::memcmp(data + 4, kWide, 4) != 0) return false;
    Reader in{data, size, 8};
    std::vector<std::string> names;
    size_t depth = 0;
    while (in.ok) {
        Mark m;
        const uint8_t first = in.Byte(), second = in.Byte();
        if (!in.ok) return false;
        if (first == kCloseMark || first == kTextMark) {
            if (second != kCloseMark || depth == 0) return false;
            if (first == kTextMark) { m.kind = Mark::Kind::Text; m.bytes = in.Bytes(in.Long()); }
            else --depth;
            out.push_back(std::move(m));
            if (depth == 0) return in.ok && in.at == size;
            continue;
        }
        if (first > names.size()) return false;
        if (first == names.size()) {
            const std::vector<uint8_t> text = in.Bytes(in.Short());
            names.emplace_back(text.begin(), text.end());
        }
        m.name = names[first];
        m.type = second;
        if (second == 0) {
            if (++depth > kDeepest) return false;
            m.kind = Mark::Kind::Open;
            m.bytes = in.Bytes(6);
        } else {
            if (depth == 0) return false;
            m.kind = Mark::Kind::Value;
            const int fixed = SizeOf(second);
            if (second != 0x60 && fixed < 0) return false;
            m.bytes = in.Bytes(second == 0x60 ? in.Short() : fixed);
        }
        out.push_back(std::move(m));
    }
    return false;
}

/// The names are numbered again in the order in which they are used, so any change is allowed.
inline bool Write(const Piece& doc, std::vector<uint8_t>& out) {
    using namespace detail;
    out.assign(kStart, kStart + 4);
    out.insert(out.end(), kWide, kWide + 4);
    std::unordered_map<std::string, uint8_t> numbers;
    const auto put = [&out](const void* p, size_t n) { const auto* b = static_cast<const uint8_t*>(p); out.insert(out.end(), b, b + n); };
    for (const Mark& m : doc) {
        if (m.kind == Mark::Kind::Close || m.kind == Mark::Kind::Text) {
            out.push_back(m.kind == Mark::Kind::Close ? kCloseMark : kTextMark);
            out.push_back(kCloseMark);
            if (m.kind == Mark::Kind::Text) { const auto n = static_cast<int32_t>(m.bytes.size()); put(&n, 4); }
        } else {
            const auto known = numbers.find(m.name);
            if (known == numbers.end() && numbers.size() >= kMostNames) return false;
            const uint8_t number = known != numbers.end() ? known->second : static_cast<uint8_t>(numbers.size());
            out.push_back(number);
            out.push_back(m.kind == Mark::Kind::Open ? uint8_t{0} : m.type);
            if (known == numbers.end()) {
                numbers.emplace(m.name, number);
                const auto n = static_cast<int16_t>(m.name.size());
                put(&n, 2);
                put(m.name.data(), m.name.size());
            }
            if (m.kind == Mark::Kind::Value && m.type == 0x60) { const auto n = static_cast<int16_t>(m.bytes.size()); put(&n, 2); }
        }
        put(m.bytes.data(), m.bytes.size());
    }
    return true;
}

// ---- Looking for elements. A place is the position of its Open, or -1.

inline bool IsOpen(const Piece& p, int at) { return at >= 0 && at < static_cast<int>(p.size()) && p[at].kind == Mark::Kind::Open; }

/// The position after its Close.
inline int After(const Piece& p, int at) {
    int depth = 0;
    for (int i = at; i < static_cast<int>(p.size()); ++i) {
        if (p[i].kind == Mark::Kind::Open) ++depth;
        else if (p[i].kind == Mark::Kind::Close && --depth == 0) return i + 1;
    }
    return static_cast<int>(p.size());
}

inline int Child(const Piece& p, int at, const char* name) {
    if (!IsOpen(p, at)) return -1;
    for (int i = at + 1; i < static_cast<int>(p.size()) && p[i].kind != Mark::Kind::Close;) {
        if (p[i].kind != Mark::Kind::Open) { ++i; continue; }
        if (p[i].name == name) return i;
        i = After(p, i);
    }
    return -1;
}

inline int Parent(const Piece& p, int at) {
    int depth = 0;
    for (int i = at - 1; i >= 0; --i) {
        if (p[i].kind == Mark::Kind::Close) ++depth;
        else if (p[i].kind == Mark::Kind::Open && depth-- == 0) return i;
    }
    return -1;
}

inline std::string TextOf(const Piece& p, int at) {
    if (!IsOpen(p, at)) return {};
    for (int i = at + 1; i < static_cast<int>(p.size()) && p[i].kind != Mark::Kind::Close;) {
        if (p[i].kind == Mark::Kind::Text) return std::string(p[i].bytes.begin(), std::find(p[i].bytes.begin(), p[i].bytes.end(), uint8_t{0}));
        i = p[i].kind == Mark::Kind::Open ? After(p, i) : i + 1;
    }
    return {};
}

/// The first element, from a place on and inside it, whose <Name> is this one.
inline int Named(const Piece& p, const char* name, int from = 0) {
    if (from < 0) return -1;
    const int end = from == 0 ? static_cast<int>(p.size()) : After(p, from);
    for (int i = from; i < end; ++i)
        if (p[i].kind == Mark::Kind::Open && p[i].name == "Name" && TextOf(p, i) == name) return Parent(p, i);
    return -1;
}

// ---- Changing them

inline Piece Copy(const Piece& p, int at) { return Piece(p.begin() + at, p.begin() + After(p, at)); }
inline void Erase(Piece& p, int at) { p.erase(p.begin() + at, p.begin() + After(p, at)); }
inline void Insert(Piece& p, int at, const Piece& what) { p.insert(p.begin() + at, what.begin(), what.end()); }
inline void Append(Piece& p, int at, const Piece& what) { Insert(p, After(p, at) - 1, what); }

inline Mark TextMark(const std::string& text) {
    Mark m;
    m.kind = Mark::Kind::Text;
    m.bytes.assign(text.begin(), text.end());
    m.bytes.push_back(0);
    return m;
}

inline bool SetText(Piece& p, int at, const std::string& text) {
    if (!IsOpen(p, at)) return false;
    for (int i = at + 1; i < static_cast<int>(p.size()) && p[i].kind != Mark::Kind::Close; i = p[i].kind == Mark::Kind::Open ? After(p, i) : i + 1)
        if (p[i].kind == Mark::Kind::Text) { p[i] = TextMark(text); return true; }
    p.insert(p.begin() + at + 1, TextMark(text));
    return true;
}

/// An element with a text, or with other elements inside.
inline Piece Element(const char* name, const std::string& text) {
    Mark open;
    open.kind = Mark::Kind::Open;
    open.name = name;
    open.bytes.assign(6, 0);
    return Piece{open, TextMark(text), Mark{}};
}
inline Piece Element(const char* name, const std::vector<Piece>& inside) {
    Piece p = Element(name, std::string());
    p.erase(p.begin() + 1);
    for (const Piece& one : inside) Append(p, 0, one);
    return p;
}

}  // namespace scarlett::menu
