// SPDX-License-Identifier: Apache-2.0
// Functions of the game for the scripts. Each one says how its arguments go into the 64-bit cells that the game reads.
// The table is generated: tools/natives checks every row against the executable of build 1.0.2.1 before writing it.
#pragma once

#include "GameWeapons.h"
#include "ModelKey.h"
#include "MsgPack.h"

#include <map>

namespace scarlett::script {

constexpr const char* kNotAModel = "a model of this game is its name, or a number of 64 bits like 0xE35F4C932B2E9C3F: GetHashKey does not work here";

/// Arguments, one word each, in the order of the game:
///   e entity (2 cells)          v place, x|y and z (2 cells)    r turn: like v, in degrees here and in radians in the game
///   f number                    d heading, also in degrees      i whole number      b yes or no
///   h hash of 32 bits, or name  w whole number or name: the game reads 32 bits and nobody has said which
///   m model of 64 bits          p player and q its character: always those of this computer
///   E, J  pointer to an entity or to a whole number of the script
///   F V O H I  pointer to where the game writes a number, a place, an entity, a hash or a whole number
///   _  the script gives it, the game does not have it            x  a cell that the game does not read
///   z  a cell that the game does not read either, but the script gives it
/// "=x" gives what is used when the script does not say it. "#x" is always x and the script does not see it. "V#" is
/// written by the game and not given to the script.
/// Result: 0 nothing, or e v r f i b h m as above, d heading from 0 to 360, g degrees with sign, n number without decimals.
/// What the game writes through pointers comes after the result, in order, as in FiveM.
///
/// All of that is for the resources that speak as in FiveM. The ones that speak as GTA VI itself get what the game has: radians, 0 to 1,
/// the arguments of "#x" in their place and those of "_" nowhere, and a character where "q" is.
struct Native {
    const char* name;
    uint64_t hash;
    uint32_t rva;
    uint16_t mark;  // where the function carries its own hash: it is looked at before the first call
    const char* args;
    char result;
    bool sure = true;  // false: only one public source gives this name
};

/// The server decides it for each resource and writes it in its package.
enum class Dialect : uint8_t { FiveM, Gta6 };

/// The two people of GTA Online, with whom every resource of FiveM begins, are the two of this game: by the hash of 32 bits, with sign or
/// without it, and by the name. Any other number stays as it is.
inline uint64_t PlayerModelOf(uint64_t m) {
    constexpr uint64_t kJason = 0xFBF1DAE41545B75Dull, kLucia = 0xCBBE9E407F67D2CCull;  // the ones of AmbientSync.h
    static const uint64_t him = abi::ModelFromText("mp_m_freemode_01"), her = abi::ModelFromText("mp_f_freemode_01");
    if (m == him || m == 0x705E61F2ull || m == 0xFFFFFFFF705E61F2ull) return kJason;
    if (m == her || m == 0x9C9EFFD8ull || m == 0xFFFFFFFF9C9EFFD8ull) return kLucia;
    return m;
}

namespace detail {

inline uint32_t Joaat(const std::string& s) {
    uint32_t h = 0;
    for (char c : s) {
        if (c >= 'A' && c <= 'Z') c = char(c + 32);
        h += uint8_t(c); h += h << 10; h ^= h >> 6;
    }
    h += h << 3; h ^= h >> 11; h += h << 15;
    return h;
}

/// What the script gave, with the vectors taken apart: it can write a vector3 or its three numbers.
struct Given {
    enum Type : uint8_t { Nil, Bool, Int, Num, Text } type = Nil;
    int64_t i = 0;
    double d = 0;
    std::string s;

    /// In FiveM a nil is a zero, which is nothing: a resource takes away a mark that it has not made yet, and goes on.
    static inline thread_local bool nilIsZero = false;

    double AsNumber() const { return type == Int ? double(i) : type == Num ? d : type == Bool || (type == Nil && nilIsZero) ? double(i) : throw mp::Error("a number was expected"); }
    int64_t AsInt() const {
        if (type == Int || type == Bool || (type == Nil && nilIsZero)) return i;
        if (type == Num && std::fabs(d) < 9.0e18) return int64_t(d);
        throw mp::Error("a number was expected");
    }
};

inline std::vector<Given> Flatten(mp::Reader& a) {
    std::vector<Given> out;
    while (!a.End()) {
        Given g;
        if (a.NextIsVector()) {
            const mp::Vec v = a.Vector();
            for (double d : {v.x, v.y, v.z}) { g.type = Given::Num; g.d = d; out.push_back(g); }
            continue;
        }
        const mp::Bytes raw = a.Raw();
        mp::Reader one(raw);
        const uint8_t b = raw[0];
        if (b == mp::kNil) g.type = Given::Nil;
        else if (b == 0xC2 || b == 0xC3) { g.type = Given::Bool; g.i = b == 0xC3; }
        else if (one.NextIsText()) { g.type = Given::Text; g.s = one.Text(); }
        else if (b == 0xCA || b == 0xCB) { g.type = Given::Num; g.d = one.Number(); }
        else { g.type = Given::Int; g.i = one.Int(); }
        out.push_back(std::move(g));
    }
    return out;
}

inline uint64_t FloatCell(double v) {
    if (!std::isfinite(v)) throw mp::Error("a number is infinite or not a number");
    const float f = float(v);
    uint32_t bits = 0;
    std::memcpy(&bits, &f, 4);
    return bits;
}
inline float CellFloat(uint64_t v) { const uint32_t bits = uint32_t(v); float f = 0; std::memcpy(&f, &bits, 4); return f; }

}  // namespace detail

constexpr double kDegrees = 57.295779513082320876;
constexpr int kMaxCells = 32, kMaxPointers = 5;
constexpr int64_t kOwnPed = -1;  // for `entity`: the character of this player

struct Cells {
    uint64_t at[kMaxCells]{};
    alignas(16) uint64_t memory[kMaxPointers][2]{};  // the game writes places with instructions that want 16 bytes aligned
    char kinds[kMaxPointers]{};                      // what each one is for the script, 0 when it is not given
    int count = 0, pointers = 0;

    void Add(uint64_t v) {
        if (count >= kMaxCells) throw mp::Error("too many arguments");
        at[count++] = v;
    }
    void Point(char kind, uint64_t a = 0, uint64_t b = 0) {
        if (pointers >= kMaxPointers) throw mp::Error("too many arguments");
        memory[pointers][0] = a;
        memory[pointers][1] = b;
        kinds[pointers] = kind;
        Add(reinterpret_cast<uint64_t>(memory[pointers++]));
    }
};

/// A hash of 32 bits, with sign or without it: it says nothing to this game.
inline bool IsShort(uint64_t m) { return m <= UINT32_MAX || m >= UINT64_MAX - UINT32_MAX; }

inline uint64_t ModelNumber(const detail::Given& g, bool none) {
    const uint64_t m = PlayerModelOf(g.type == detail::Given::Text ? abi::ModelFromText(g.s) : uint64_t(g.AsInt()));
    if (IsShort(m) && !(m == 0 && none)) throw mp::Error(kNotAModel);
    return m;
}

/// Puts the arguments in their cells. False when one of the entities does not exist: the game is not called.
/// `entity` turns the number that the script has into the two halves of the handle, and `model` what it says of a model into its number
/// (the second thing is whether it may say none). `out` cannot be moved afterwards.
template <class EntityOf, class ModelOf>
bool PackCellsWith(const Native& n, mp::Reader& a, EntityOf&& entity, ModelOf&& model, Cells& out, Dialect dialect) {
    const bool raw = dialect == Dialect::Gta6;
    const std::vector<detail::Given> given = detail::Flatten(a);
    size_t at = 0;
    bool there = true, place = false;
    const auto take = [&](const std::string& fallback, bool number) -> detail::Given {
        if (at < given.size() && given[at].type != detail::Given::Nil) return given[at++];
        const bool nil = at < given.size();
        ++at;
        // A nil that somebody gives is a zero in FiveM. In a place it would send things to the middle of the map, so there it is an error.
        if (fallback.empty() && nil && !raw && !place) { detail::Given zero; zero.type = number ? detail::Given::Num : detail::Given::Int; return zero; }
        if (fallback.empty()) throw mp::Error("argument " + std::to_string(at) + " is missing");
        detail::Given g;
        g.type = number ? detail::Given::Num : detail::Given::Int;
        if (number) g.d = std::strtod(fallback.c_str(), nullptr);
        else g.i = std::strtoll(fallback.c_str(), nullptr, 0);
        return g;
    };
    for (const char* p = n.args; *p;) {
        const char* end = p;
        while (*end && *end != ' ') ++end;
        const char letter = *p;
        const std::string rest(p + 1, end);
        p = *end ? end + 1 : end;
        const bool written = std::strchr("FVOHI", letter) != nullptr;
        const bool fixed = !rest.empty() && rest[0] == '#' && (!raw || written);
        if (raw && letter == '_') continue;
        const char kind = !raw ? letter : letter == 'r' ? 'v' : std::strchr("dsku", letter) ? 'f' : letter;
        const std::string value = rest.empty() ? "" : rest.substr(1);
        place = kind == 'v' || kind == 'r';
        const bool number = kind == 'f' || kind == 'd' || kind == 'v' || kind == 'r';
        const auto next = [&] {
            if (!fixed) return take(value, number);
            detail::Given g;
            g.type = number ? detail::Given::Num : detail::Given::Int;
            g.d = std::strtod(value.c_str(), nullptr);
            g.i = std::strtoll(value.c_str(), nullptr, 0);
            return g;
        };
        switch (kind) {
            case 'e':
            case 't':
            case 'E': {
                uint64_t half[2]{};
                // Scripts ask about what they do not have yet: nil is nobody, as in FiveM.
                if (!raw && !fixed && value.empty() && (at >= given.size() || given[at].type == detail::Given::Nil)) { ++at; there = false; if (kind == 'E') out.Point(0); else { out.Add(0); out.Add(0); } break; }
                const detail::Given g = next();
                if (g.AsInt() != 0 && !entity(g.AsInt(), half)) there = false;
                if (g.AsInt() == 0 && value.empty()) there = false;  // "e=0" accepts nobody
                if (kind == 'E') { out.Point(0, half[0], half[1]); break; }
                out.Add(half[0]);
                out.Add(half[1]);
                break;
            }
            case 'q': {
                uint64_t half[2]{};
                const int64_t who = take("0", false).AsInt();
                if (!entity(raw && who != 0 ? who : kOwnPed, half)) there = false;
                out.Add(half[0]);
                out.Add(half[1]);
                break;
            }
            case 'v':
            case 'r': {
                const double unit = kind == 'r' ? kDegrees : 1.0;
                const uint64_t x = detail::FloatCell(next().AsNumber() / unit), y = detail::FloatCell(next().AsNumber() / unit), z = detail::FloatCell(next().AsNumber() / unit);
                out.Add(x | y << 32);
                out.Add(z);
                break;
            }
            case 'f': out.Add(detail::FloatCell(next().AsNumber())); break;
            case 'd': out.Add(detail::FloatCell(next().AsNumber() / kDegrees)); break;
            case 's': out.Add(detail::FloatCell(std::clamp(next().AsNumber() / 1000.0, 0.0, 1.0))); break;
            case 'k': out.Add(detail::FloatCell(std::clamp((next().AsNumber() / 1000.0 - 0.2) / 0.8, 0.0, 1.0))); break;
            case 'u': out.Add(detail::FloatCell(std::clamp(next().AsNumber() / 15.0, 0.0, 1.0))); break;
            case 'i': out.Add(uint64_t(uint32_t(int32_t(next().AsInt())))); break;
            case 'b': { const detail::Given g = next(); out.Add(g.type == detail::Given::Text ? !g.s.empty() : g.AsNumber() != 0); break; }
            case 'w':
            case 'h': {
                const detail::Given g = next();
                const uint32_t hash = g.type == detail::Given::Text ? detail::Joaat(g.s) : uint32_t(g.AsInt());
                out.Add(kind == 'h' && weapons::IsAbout(n.name) ? weapons::Real(hash) : hash);
                break;
            }
            case 'm': {
                out.Add(model(next(), !value.empty()));
                break;
            }
            case 'p': take("0", false); out.Add(0); break;
            case 'J': out.Point(0, uint64_t(uint32_t(int32_t(next().AsInt())))); break;
            case 'F': case 'V': case 'O': case 'H': case 'I': out.Point(fixed ? 0 : kind); break;
            case '_': take("0", false); break;
            case 'z': next(); out.Add(0); break;
            case 'x': out.Add(0); break;
            default: throw mp::Error("the table of functions is wrong");
        }
    }
    return there;
}

template <class EntityOf>
bool PackCells(const Native& n, mp::Reader& a, EntityOf&& entity, Cells& out, Dialect dialect = Dialect::FiveM) {
    return PackCellsWith(n, a, entity, [](const detail::Given& g, bool none) { return ModelNumber(g, none); }, out, dialect);
}

/// `handle` turns the two halves of an entity into the number that the scripts use.
template <class HandleOf>
void UnpackResult(const Native& n, const uint64_t ret[4], const Cells& cells, HandleOf&& handle, mp::Writer& out, Dialect dialect = Dialect::FiveM) {
    const auto number = [](uint64_t cell) { const double d = detail::CellFloat(cell); return std::isfinite(d) ? d : 0.0; };
    const auto give = [&](char kind, const uint64_t* at) {
        if (dialect == Dialect::Gta6) kind = kind == 'r' ? 'v' : std::strchr("dsugn", kind) ? 'f' : kind;
        const double unit = kind == 'r' ? kDegrees : 1.0;
        switch (kind) {
            case 'e': case 'O': out.Int(handle(at[0], at[1])); break;
            case 'v': case 'V': case 'r': out.Vector(mp::Vec{number(at[0]) * unit, number(at[0] >> 32) * unit, number(at[1]) * unit}); break;
            case 'f': case 'F': out.Number(number(at[0])); break;
            case 'd': { const double d = std::fmod(number(at[0]) * kDegrees, 360.0); out.Number(d < 0 ? d + 360.0 : d); break; }
            case 's': out.Number(std::round(number(at[0]) * 10000.0) / 10.0); break;
            case 'u': out.Number(std::round(number(at[0]) * 1500.0) / 100.0); break;
            case 'g': out.Number(number(at[0]) * kDegrees); break;
            case 'n': out.Int(std::llround(std::clamp(number(at[0]), -2147483648.0, 2147483647.0))); break;
            case 'h': case 'H':
                if (dialect == Dialect::FiveM && weapons::Answers(n.name)) { out.Int(int32_t(weapons::Said(uint32_t(at[0])))); break; }
                [[fallthrough]];
            case 'i': case 'I': out.Int(int32_t(uint32_t(at[0]))); break;  // a hash with sign, as GetHashKey gives it
            case 'b': out.Bool(uint32_t(at[0]) != 0); break;
            case 'm': out.Int(int64_t(at[0])); break;
            default: out.Nil(); break;
        }
    };
    size_t count = n.result != '0';
    for (int i = 0; i < cells.pointers; ++i) count += cells.kinds[i] != 0;
    out.Array(count);
    if (n.result != '0') give(n.result, ret);
    for (int i = 0; i < cells.pointers; ++i) if (cells.kinds[i] != 0) give(cells.kinds[i], cells.memory[i]);
}

}  // namespace scarlett::script

#include "ScriptNatives.gen.h"
