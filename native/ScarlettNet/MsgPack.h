// SPDX-License-Identifier: Apache-2.0
// MessagePack for the scripts: a writer, and a reader that never trusts what it reads.
// Same encoding as MpReader.cs in ScarlettServer and as the engine.
#pragma once

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace scarlett::mp {

using Bytes = std::vector<uint8_t>;
constexpr uint8_t kNil = 0xC0;
constexpr uint8_t kExtVec3 = 11, kExtVec4 = 12;

/// What arrived does not fit. In a call of a script it becomes an error of that script.
struct Error : std::runtime_error { using std::runtime_error::runtime_error; };

struct Vec { double x = 0, y = 0, z = 0; };

class Writer {
public:
    Writer& Array(size_t n) {
        if (n <= 15) return Put(uint8_t(0x90 | n));
        return n <= 0xFFFF ? Put(0xDC).Big(n, 2) : Put(0xDD).Big(n, 4);
    }
    Writer& Map(size_t n) {
        if (n <= 15) return Put(uint8_t(0x80 | n));
        return n <= 0xFFFF ? Put(0xDE).Big(n, 2) : Put(0xDF).Big(n, 4);
    }
    Writer& Nil() { return Put(kNil); }
    Writer& Bool(bool v) { return Put(v ? 0xC3 : 0xC2); }
    Writer& Number(double v) { uint64_t bits = 0; std::memcpy(&bits, &v, 8); return Put(0xCB).Big(bits, 8); }
    Writer& Int(int64_t v) {
        if (v >= -32 && v <= 127) return Put(uint8_t(v));
        if (v >= INT8_MIN && v <= INT8_MAX) return Put(0xD0).Big(uint64_t(v), 1);
        if (v >= INT16_MIN && v <= INT16_MAX) return Put(0xD1).Big(uint64_t(v), 2);
        return v >= INT32_MIN && v <= INT32_MAX ? Put(0xD2).Big(uint64_t(v), 4) : Put(0xD3).Big(uint64_t(v), 8);
    }
    Writer& Text(std::string_view v) {
        if (v.size() <= 31) Put(uint8_t(0xA0 | v.size()));
        else if (v.size() <= 0xFF) Put(0xD9).Big(v.size(), 1);
        else if (v.size() <= 0xFFFF) Put(0xDA).Big(v.size(), 2);
        else Put(0xDB).Big(v.size(), 4);
        return Raw(reinterpret_cast<const uint8_t*>(v.data()), v.size());
    }
    Writer& Text(const Bytes& v) { return Text(std::string_view(reinterpret_cast<const char*>(v.data()), v.size())); }
    Writer& Vector(const Vec& v) {
        Put(0xC7).Put(12).Put(kExtVec3);
        for (double d : {v.x, v.y, v.z}) {
            const float f = static_cast<float>(d);
            uint8_t b[4];
            std::memcpy(b, &f, 4);
            Raw(b, 4);
        }
        return *this;
    }
    Writer& Raw(const uint8_t* p, size_t n) { if (n != 0) b_.insert(b_.end(), p, p + n); return *this; }
    Writer& Raw(const Bytes& v) { return Raw(v.data(), v.size()); }

    const Bytes& Data() const { return b_; }
    Bytes Take() { return std::move(b_); }

private:
    Writer& Put(uint8_t v) { b_.push_back(v); return *this; }
    Writer& Big(uint64_t v, int bytes) { for (int i = bytes - 1; i >= 0; --i) b_.push_back(uint8_t(v >> (8 * i))); return *this; }
    Bytes b_;
};

class Reader {
public:
    Reader(const uint8_t* data, size_t size) : d_(data), n_(size) {}
    explicit Reader(const Bytes& b) : Reader(b.data(), b.size()) {}
    explicit Reader(const Bytes&&) = delete;  // it only looks at them: they have to be somewhere else for as long as it does

    bool End() const { return at_ >= n_; }
    bool NextIsNil() const { return End() || d_[at_] == kNil; }
    bool NextIsText() const { return !End() && ((d_[at_] & 0xE0) == 0xA0 || (d_[at_] >= 0xD9 && d_[at_] <= 0xDB)); }
    bool NextIsList() const { return !End() && ((d_[at_] & 0xF0) == 0x90 || d_[at_] == 0xDC || d_[at_] == 0xDD); }
    bool NextIsMap() const { return !End() && ((d_[at_] & 0xF0) == 0x80 || d_[at_] == 0xDE || d_[at_] == 0xDF); }
    bool NextIsVector() const { return !End() && (d_[at_] == 0xC7 || d_[at_] == 0xD8); }

    /// The whole value as it came. Nil when there is nothing left.
    Bytes Raw() {
        if (End()) return Bytes{kNil};
        const size_t from = at_;
        Skip(0);
        return Bytes(d_ + from, d_ + at_);
    }

    size_t Array() {
        const uint8_t b = Byte();
        const uint64_t n = (b & 0xF0) == 0x90 ? b & 0x0F : b == 0xDC ? Big(2) : b == 0xDD ? Big(4) : throw Error("expected a list");
        if (n > n_ - at_) throw Error("expected a list");
        return size_t(n);
    }
    size_t Map() {
        const uint8_t b = Byte();
        const uint64_t n = (b & 0xF0) == 0x80 ? b & 0x0F : b == 0xDE ? Big(2) : b == 0xDF ? Big(4) : throw Error("expected a table");
        if (n * 2 > n_ - at_) throw Error("expected a table");
        return size_t(n);
    }
    std::string Text() {
        const uint8_t b = Byte();
        uint64_t n = 0;
        if ((b & 0xE0) == 0xA0) n = b & 0x1F;
        else switch (b) {
            case 0xD9: case 0xC4: n = Big(1); break;
            case 0xDA: case 0xC5: n = Big(2); break;
            case 0xDB: case 0xC6: n = Big(4); break;
            default: {
                // A number is good as a text, as in FiveM: a key is '1' or 1.
                if (b != 0xCA && b != 0xCB && !(b <= 0x7F || b >= 0xE0 || (b >= 0xCC && b <= 0xD3))) throw Error("expected a text");
                --at_;
                if (b != 0xCA && b != 0xCB) return std::to_string(Int());
                char text[40];
                std::snprintf(text, sizeof(text), "%.14g", Number());
                return std::strpbrk(text, ".einf") != nullptr ? text : std::string(text) + ".0";
            }
        }
        const uint8_t* p = Take(n);
        return std::string(reinterpret_cast<const char*>(p), size_t(n));
    }
    int64_t Int() {
        const uint8_t b = Byte();
        if (b <= 0x7F) return b;
        if (b >= 0xE0) return int8_t(b);
        switch (b) {
            case 0xCC: return int64_t(Big(1));
            case 0xCD: return int64_t(Big(2));
            case 0xCE: return int64_t(Big(4));
            case 0xCF: case 0xD3: return int64_t(Big(8));
            case 0xD0: return int8_t(Big(1));
            case 0xD1: return int16_t(Big(2));
            case 0xD2: return int32_t(Big(4));
            case 0xCA: case 0xCB: {
                --at_;
                const double d = Number();
                if (!(d >= -9.2233720368547758e18 && d < 9.2233720368547758e18) || std::floor(d) != d) throw Error("expected a whole number");
                return int64_t(d);
            }
            default: throw Error("expected a whole number");
        }
    }
    double Number() {
        if (!End() && d_[at_] == 0xCA) { ++at_; const uint32_t v = uint32_t(Big(4)); float f = 0; std::memcpy(&f, &v, 4); return f; }
        if (!End() && d_[at_] == 0xCB) { ++at_; const uint64_t v = Big(8); double d = 0; std::memcpy(&d, &v, 8); return d; }
        return double(Int());
    }
    /// As in Lua: only nil and false are false.
    bool Truth() {
        if (End()) return false;
        const uint8_t b = d_[at_];
        Skip(0);
        return b != kNil && b != 0xC2;
    }
    Vec Vector() {
        const Bytes raw = Raw();
        size_t at = 0;
        if (raw.size() == 15 && raw[0] == 0xC7 && raw[2] == kExtVec3) at = 3;
        else if (raw.size() == 18 && raw[0] == 0xD8 && raw[1] == kExtVec4) at = 2;
        else throw Error("expected a vector3");
        float f[3];
        std::memcpy(f, raw.data() + at, 12);
        return Vec{f[0], f[1], f[2]};
    }
    void Skip() { Skip(0); }

private:
    static constexpr int kMaxDepth = 32;

    void Skip(int depth) {
        if (depth > kMaxDepth) throw Error("expected a simpler value");
        const uint8_t b = Byte();
        if (b <= 0x7F || b >= 0xE0) return;
        if ((b & 0xE0) == 0xA0) { Take(b & 0x1F); return; }
        if ((b & 0xF0) == 0x90) return Many(b & 0x0F, depth);
        if ((b & 0xF0) == 0x80) return Many((b & 0x0F) * 2, depth);
        switch (b) {
            case 0xC0: case 0xC2: case 0xC3: return;
            case 0xC4: case 0xD9: Take(Big(1)); return;
            case 0xC5: case 0xDA: Take(Big(2)); return;
            case 0xC6: case 0xDB: Take(Big(4)); return;
            case 0xC7: Take(Big(1) + 1); return;
            case 0xC8: Take(Big(2) + 1); return;
            case 0xC9: Take(Big(4) + 1); return;
            case 0xCC: case 0xD0: Take(1); return;
            case 0xCD: case 0xD1: Take(2); return;
            case 0xCA: case 0xCE: case 0xD2: Take(4); return;
            case 0xCB: case 0xCF: case 0xD3: Take(8); return;
            case 0xD4: case 0xD5: case 0xD6: case 0xD7: case 0xD8: Take((1ull << (b - 0xD4)) + 1); return;
            case 0xDC: return Many(Big(2), depth);
            case 0xDD: return Many(Big(4), depth);
            case 0xDE: return Many(Big(2) * 2, depth);
            case 0xDF: return Many(Big(4) * 2, depth);
            default: throw Error("expected a known value");
        }
    }
    void Many(uint64_t n, int depth) {
        if (n > n_ - at_) throw Error("expected all its values");
        for (uint64_t i = 0; i < n; ++i) Skip(depth + 1);
    }
    uint8_t Byte() { return *Take(1); }
    const uint8_t* Take(uint64_t n) {
        if (n > n_ - at_) throw Error("expected more data");
        const uint8_t* p = d_ + at_;
        at_ += size_t(n);
        return p;
    }
    uint64_t Big(int bytes) {
        const uint8_t* p = Take(uint64_t(bytes));
        uint64_t v = 0;
        for (int i = 0; i < bytes; ++i) v = v << 8 | p[i];
        return v;
    }

    const uint8_t* d_;
    size_t n_, at_ = 0;
};

/// Whether those bytes are one value and nothing else.
inline bool IsOneValue(const Bytes& b) {
    try { Reader r(b); if (r.End()) return false; r.Skip(); return r.End(); }
    catch (const Error&) { return false; }
}
inline bool IsList(const Bytes& b) {
    try { Reader r(b); r.Array(); return IsOneValue(b); }
    catch (const Error&) { return false; }
}

}  // namespace scarlett::mp
