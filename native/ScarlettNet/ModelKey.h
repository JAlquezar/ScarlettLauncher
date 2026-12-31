// SPDX-License-Identifier: Apache-2.0
// The number of 64 bits by which this game knows a model, from its name. It needs nothing from the game.
#pragma once

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string>

namespace scarlett::abi {

/// People of the street that are in every copy of the game, for who has no body of their own.
constexpr uint64_t kPeopleOfTheStreet[3] = {0x3D4B2FC9141785F8ULL, 0xAC9A0A25B567AAB7ULL, 0x3B629271B16A085EULL};

inline uint64_t Rotl64(uint64_t x, int r) {
    return (x << r) | (x >> (64 - r));
}
inline uint64_t Fmix64(uint64_t k) {
    k ^= (k >> 33);
    k *= 0xFF51AFD7ED558CCDULL;
    k ^= (k >> 33);
    k *= 0xC4CEB9FE1A85EC53ULL;
    k ^= (k >> 33);
    return k;
}

// Build 1.0.2.1 case-insensitive MurmurHash3_x64_128 (seed 0, A-Z->a-z, \->/, low 64 bits).
inline uint64_t MurmurHash3_x64_128_Lo(const char* s) {
    if (!s || !*s) return 0;
    size_t len = std::strlen(s);
    uint8_t stackBuf[256];
    if (len > sizeof(stackBuf)) len = sizeof(stackBuf);
    for (size_t i = 0; i < len; ++i) {
        char c = s[i];
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + ('a' - 'A'));
        else if (c == '\\') c = '/';
        stackBuf[i] = static_cast<uint8_t>(c);
    }

    const size_t nblocks = len / 16;
    uint64_t h1 = 0;
    uint64_t h2 = 0;
    constexpr uint64_t c1 = 0x87C37B91114253D5ULL;
    constexpr uint64_t c2 = 0x4CF5AD432745937FULL;

    for (size_t i = 0; i < nblocks; ++i) {
        uint64_t k1 = 0;
        uint64_t k2 = 0;
        std::memcpy(&k1, stackBuf + i * 16, 8);
        std::memcpy(&k2, stackBuf + i * 16 + 8, 8);

        k1 *= c1; k1 = Rotl64(k1, 31); k1 *= c2; h1 ^= k1;
        h1 = Rotl64(h1, 27); h1 += h2; h1 = h1 * 5ULL + 0x52DCE729ULL;

        k2 *= c2; k2 = Rotl64(k2, 33); k2 *= c1; h2 ^= k2;
        h2 = Rotl64(h2, 31); h2 += h1; h2 = h2 * 5ULL + 0x38495AB5ULL;
    }

    const uint8_t* tail = stackBuf + nblocks * 16;
    uint64_t k1 = 0;
    uint64_t k2 = 0;
    switch (len & 15) {
        case 15: k2 ^= static_cast<uint64_t>(tail[14]) << 48;
        case 14: k2 ^= static_cast<uint64_t>(tail[13]) << 40;
        case 13: k2 ^= static_cast<uint64_t>(tail[12]) << 32;
        case 12: k2 ^= static_cast<uint64_t>(tail[11]) << 24;
        case 11: k2 ^= static_cast<uint64_t>(tail[10]) << 16;
        case 10: k2 ^= static_cast<uint64_t>(tail[9]) << 8;
        case 9:  k2 ^= static_cast<uint64_t>(tail[8]);
                 k2 *= c2; k2 = Rotl64(k2, 33); k2 *= c1; h2 ^= k2;
        case 8:  k1 ^= static_cast<uint64_t>(tail[7]) << 56;
        case 7:  k1 ^= static_cast<uint64_t>(tail[6]) << 48;
        case 6:  k1 ^= static_cast<uint64_t>(tail[5]) << 40;
        case 5:  k1 ^= static_cast<uint64_t>(tail[4]) << 32;
        case 4:  k1 ^= static_cast<uint64_t>(tail[3]) << 24;
        case 3:  k1 ^= static_cast<uint64_t>(tail[2]) << 16;
        case 2:  k1 ^= static_cast<uint64_t>(tail[1]) << 8;
        case 1:  k1 ^= static_cast<uint64_t>(tail[0]);
                 k1 *= c1; k1 = Rotl64(k1, 31); k1 *= c2; h1 ^= k1;
        default: break;
    }

    h1 ^= static_cast<uint64_t>(len);
    h2 ^= static_cast<uint64_t>(len);
    h1 += h2;
    h2 += h1;
    h1 = Fmix64(h1);
    h2 = Fmix64(h2);
    h1 += h2;
    return h1;
}

/// What a script writes: "0xE35F4C932B2E9C3F", those 16 letters alone, or a name.
inline uint64_t ModelFromText(const std::string& text) {
    const bool marked = text.size() > 2 && text[0] == '0' && (text[1] == 'x' || text[1] == 'X');
    const std::string digits = marked ? text.substr(2) : text;
    if ((marked || digits.size() == 16) && digits.find_first_not_of("0123456789abcdefABCDEF") == std::string::npos) return std::strtoull(digits.c_str(), nullptr, 16);
    return MurmurHash3_x64_128_Lo(text.c_str());
}

}  // namespace scarlett::abi
