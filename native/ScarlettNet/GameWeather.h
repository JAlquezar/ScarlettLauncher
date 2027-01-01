// SPDX-License-Identifier: Apache-2.0
// The names of the weather. The game looks for one by the hash of its name in two lists that come in its own files: the short names
// ("rain"), each of which stands for one of its own ("am_rain"), and then its own ones. With a name that is in neither it does nothing,
// and says nothing. FOGGY and EXTRASUNNY, of GTA V, are in neither.
#pragma once

#include <cstdint>
#include <string>

namespace scarlett::weather {

/// What the server and the scripts say, how the game calls it inside, and the one of GTA V that looks most like it.
struct Name { const char* said; const char* own; const char* gtav; };
inline constexpr Name kNames[] = {
    {"clear", "am_clear", "CLEAR"}, {"sunny", "am_sunny", "EXTRASUNNY"}, {"clouds", "am_clouds", "CLOUDS"}, {"overcast", "am_overcast", "OVERCAST"}, {"fog", "am_fog", "FOGGY"},
    {"drizzle", "am_drizzle", "CLEARING"}, {"rain", "am_rain", "RAIN"}, {"thunder", "am_thunder", "THUNDER"}, {"hurricane", "am_hurricane", "BLIZZARD"},
};
/// The rest of GTA V, and "sunset", which the server has had since the beginning. There is no snow in this game.
struct Other { const char* said; const char* is; };
inline constexpr Other kOthers[] = {
    {"sunset", "sunny"}, {"neutral", "clear"}, {"smog", "overcast"}, {"halloween", "fog"}, {"snow", "overcast"}, {"snowlight", "overcast"}, {"xmas", "overcast"},
};

/// The same as the game: capital letters do not count.
inline uint32_t HashOf(const char* s) {
    uint32_t h = 0;
    for (; *s; ++s) {
        h += static_cast<unsigned char>(*s >= 'A' && *s <= 'Z' ? *s + 32 : *s);
        h += h << 10;
        h ^= h >> 6;
    }
    h += h << 3;
    h ^= h >> 11;
    return h + (h << 15);
}

/// The one of this game for any of those names, or nothing if nobody knows it.
inline const char* Of(uint32_t hash) {
    for (const Name& n : kNames) if (hash == HashOf(n.said) || hash == HashOf(n.own) || hash == HashOf(n.gtav)) return n.said;
    for (const Other& o : kOthers) if (hash == HashOf(o.said)) return o.is;
    return nullptr;
}
inline const char* Of(const std::string& name) { return name.empty() ? nullptr : Of(HashOf(name.c_str())); }

/// What a script of GTA V expects to read when this game has that weather. One that has no equal there comes back as it is.
inline uint32_t ForGtaV(uint32_t hash) {
    for (const Name& n : kNames) if (hash == HashOf(n.said) || hash == HashOf(n.own)) return HashOf(n.gtav);
    return hash;
}

/// The two lists, as they are in the memory of the game.
struct Short { uint32_t said, own; };
constexpr uint32_t kTypeBytes = 0x38, kMostTypes = 256;

/// Where that name is in the list of the game, by the same steps as the game. -1: it does not know it.
/// @param typeAt the hash of the type with that number.
template <class TypeAt> int PlaceOf(uint32_t hash, const Short* shorts, uint32_t shortCount, uint32_t typeCount, TypeAt typeAt) {
    for (uint32_t i = 0; i < shortCount; ++i) if (shorts[i].said == hash) hash = shorts[i].own;
    for (uint32_t i = 0; i < typeCount; ++i) if (typeAt(i) == hash) return static_cast<int>(i);
    return -1;
}

}  // namespace scarlett::weather
