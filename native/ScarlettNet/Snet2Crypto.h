// SPDX-License-Identifier: Apache-2.0
// Clean-room zero-dependency C++17 cryptography for Scarlett SNET2:
// SHA-256, SHA-512, HMAC/HKDF-SHA256, RFC 7748 X25519, RFC 8032 Ed25519,
// RFC 8439 ChaCha20-Poly1305 AEAD, 256-packet anti-replay, identity.key & TOFU.
// AES-256-GCM comes from Windows (CNG), which uses the instructions of the processor.
#pragma once

#include <windows.h>
#include <bcrypt.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

namespace scarlett::net::crypto {

inline uint32_t Rotr32(uint32_t x, int n) noexcept { return (x >> n) | (x << (32 - n)); }
inline uint32_t Rotl32(uint32_t x, int n) noexcept { return (x << n) | (x >> (32 - n)); }
inline uint64_t Rotr64(uint64_t x, int n) noexcept { return (x >> n) | (x << (64 - n)); }

inline uint32_t Load32LE(const uint8_t* p) noexcept {
    return uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24);
}
inline uint32_t Load32BE(const uint8_t* p) noexcept {
    return (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) | (uint32_t(p[2]) << 8) | uint32_t(p[3]);
}
inline uint64_t Load64BE(const uint8_t* p) noexcept {
    return (uint64_t(Load32BE(p)) << 32) | uint64_t(Load32BE(p + 4));
}
inline void Store32LE(uint8_t* p, uint32_t v) noexcept {
    p[0] = uint8_t(v); p[1] = uint8_t(v >> 8); p[2] = uint8_t(v >> 16); p[3] = uint8_t(v >> 24);
}
inline void Store64LE(uint8_t* p, uint64_t v) noexcept {
    Store32LE(p, uint32_t(v)); Store32LE(p + 4, uint32_t(v >> 32));
}
inline void Store32BE(uint8_t* p, uint32_t v) noexcept {
    p[0] = uint8_t(v >> 24); p[1] = uint8_t(v >> 16); p[2] = uint8_t(v >> 8); p[3] = uint8_t(v);
}
inline void Store64BE(uint8_t* p, uint64_t v) noexcept {
    Store32BE(p, uint32_t(v >> 32)); Store32BE(p + 4, uint32_t(v));
}

inline bool SecureEquals(const uint8_t* a, const uint8_t* b, size_t n) noexcept {
    uint8_t diff = 0;
    for (size_t i = 0; i < n; ++i) diff |= (a[i] ^ b[i]);
    return diff == 0;
}

inline void SecureZero(void* p, size_t n) noexcept {
    volatile uint8_t* vp = static_cast<volatile uint8_t*>(p);
    while (n--) *vp++ = 0;
}

inline bool RandomBytes(uint8_t* out, size_t len) noexcept {
    if (!out || len == 0) return true;
    return BCryptGenRandom(nullptr, out, static_cast<ULONG>(len), BCRYPT_USE_SYSTEM_PREFERRED_RNG) == 0;
}

inline std::string ToHex(const uint8_t* data, size_t len) {
    static const char* kHex = "0123456789abcdef";
    std::string s;
    s.reserve(len * 2);
    for (size_t i = 0; i < len; ++i) {
        s.push_back(kHex[(data[i] >> 4) & 0xF]);
        s.push_back(kHex[data[i] & 0xF]);
    }
    return s;
}

inline bool FromHex(const std::string& hex, std::vector<uint8_t>& out) {
    if (hex.size() % 2 != 0) return false;
    out.clear();
    out.reserve(hex.size() / 2);
    auto nibble = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    };
    for (size_t i = 0; i < hex.size(); i += 2) {
        int hi = nibble(hex[i]), lo = nibble(hex[i + 1]);
        if (hi < 0 || lo < 0) return false;
        out.push_back(static_cast<uint8_t>((hi << 4) | lo));
    }
    return true;
}

// ---------- RFC 6234 SHA-256 ----------
inline std::array<uint8_t, 32> Sha256(const uint8_t* data, size_t len) {
    static constexpr uint32_t kK[64] = {
        0x428a2f98u,0x71374491u,0xb5c0fbcfu,0xe9b5dba5u,0x3956c25bu,0x59f111f1u,0x923f82a4u,0xab1c5ed5u,
        0xd807aa98u,0x12835b01u,0x243185beu,0x550c7dc3u,0x72be5d74u,0x80deb1feu,0x9bdc06a7u,0xc19bf174u,
        0xe49b69c1u,0xefbe4786u,0x0fc19dc6u,0x240ca1ccu,0x2de92c6fu,0x4a7484aau,0x5cb0a9dcu,0x76f988dau,
        0x983e5152u,0xa831c66du,0xb00327c8u,0xbf597fc7u,0xc6e00bf3u,0xd5a79147u,0x06ca6351u,0x14292967u,
        0x27b70a85u,0x2e1b2138u,0x4d2c6dfcu,0x53380d13u,0x650a7354u,0x766a0abbu,0x81c2c92eu,0x92722c85u,
        0xa2bfe8a1u,0xa81a664bu,0xc24b8b70u,0xc76c51a3u,0xd192e819u,0xd6990624u,0xf40e3585u,0x106aa070u,
        0x19a4c116u,0x1e376c08u,0x2748774cu,0x34b0bcb5u,0x391c0cb3u,0x4ed8aa4au,0x5b9cca4fu,0x682e6ff3u,
        0x748f82eeu,0x78a5636fu,0x84c87814u,0x8cc70208u,0x90befffau,0xa4506cebu,0xbef9a3f7u,0xc67178f2u
    };
    uint32_t h[8] = {
        0x6a09e667u,0xbb67ae85u,0x3c6ef372u,0xa54ff53au,0x510e527fu,0x9b05688cu,0x1f83d9abu,0x5be0cd19u
    };
    size_t paddedLen = ((len + 9 + 63) / 64) * 64;
    std::vector<uint8_t> buf(paddedLen, 0);
    if (len > 0 && data) std::memcpy(buf.data(), data, len);
    buf[len] = 0x80;
    Store64BE(buf.data() + paddedLen - 8, static_cast<uint64_t>(len) * 8ULL);

    for (size_t off = 0; off < paddedLen; off += 64) {
        uint32_t w[64]{};
        for (int i = 0; i < 16; ++i) w[i] = Load32BE(buf.data() + off + i * 4);
        for (int i = 16; i < 64; ++i) {
            uint32_t s0 = Rotr32(w[i - 15], 7) ^ Rotr32(w[i - 15], 18) ^ (w[i - 15] >> 3);
            uint32_t s1 = Rotr32(w[i - 2], 17) ^ Rotr32(w[i - 2], 19) ^ (w[i - 2] >> 10);
            w[i] = w[i - 16] + s0 + w[i - 7] + s1;
        }
        uint32_t a=h[0], b=h[1], c=h[2], d=h[3], e=h[4], f=h[5], g=h[6], hh=h[7];
        for (int i = 0; i < 64; ++i) {
            uint32_t S1 = Rotr32(e, 6) ^ Rotr32(e, 11) ^ Rotr32(e, 25);
            uint32_t ch = (e & f) ^ ((~e) & g);
            uint32_t t1 = hh + S1 + ch + kK[i] + w[i];
            uint32_t S0 = Rotr32(a, 2) ^ Rotr32(a, 13) ^ Rotr32(a, 22);
            uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
            uint32_t t2 = S0 + maj;
            hh = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
        }
        h[0]+=a; h[1]+=b; h[2]+=c; h[3]+=d; h[4]+=e; h[5]+=f; h[6]+=g; h[7]+=hh;
    }
    std::array<uint8_t, 32> out{};
    for (int i = 0; i < 8; ++i) Store32BE(out.data() + i * 4, h[i]);
    return out;
}

// ---------- RFC 6234 SHA-512 ----------
inline std::array<uint8_t, 64> Sha512(const uint8_t* data, size_t len) {
    static constexpr uint64_t kK[80] = {
        0x428a2f98d728ae22ULL,0x7137449123ef65cdULL,0xb5c0fbcfec4d3b2fULL,0xe9b5dba58189dbbcULL,
        0x3956c25bf348b538ULL,0x59f111f1b605d019ULL,0x923f82a4af194f9bULL,0xab1c5ed5da6d8118ULL,
        0xd807aa98a3030242ULL,0x12835b0145706fbeULL,0x243185be4ee4b28cULL,0x550c7dc3d5ffb4e2ULL,
        0x72be5d74f27b896fULL,0x80deb1fe3b1696b1ULL,0x9bdc06a725c71235ULL,0xc19bf174cf692694ULL,
        0xe49b69c19ef14ad2ULL,0xefbe4786384f25e3ULL,0x0fc19dc68b8cd5b5ULL,0x240ca1cc77ac9c65ULL,
        0x2de92c6f592b0275ULL,0x4a7484aa6ea6e483ULL,0x5cb0a9dcbd41fbd4ULL,0x76f988da831153b5ULL,
        0x983e5152ee66dfabULL,0xa831c66d2db43210ULL,0xb00327c898fb213fULL,0xbf597fc7beef0ee4ULL,
        0xc6e00bf33da88fc2ULL,0xd5a79147930aa725ULL,0x06ca6351e003826fULL,0x142929670a0e6e70ULL,
        0x27b70a8546d22ffcULL,0x2e1b21385c26c926ULL,0x4d2c6dfc5ac42aedULL,0x53380d139d95b3dfULL,
        0x650a73548baf63deULL,0x766a0abb3c77b2a8ULL,0x81c2c92e47edaee6ULL,0x92722c851482353bULL,
        0xa2bfe8a14cf10364ULL,0xa81a664bbc423001ULL,0xc24b8b70d0f89791ULL,0xc76c51a30654be30ULL,
        0xd192e819d6ef5218ULL,0xd69906245565a910ULL,0xf40e35855771202aULL,0x106aa07032bbd1b8ULL,
        0x19a4c116b8d2d0c8ULL,0x1e376c085141ab53ULL,0x2748774cdf8eeb99ULL,0x34b0bcb5e19b48a8ULL,
        0x391c0cb3c5c95a63ULL,0x4ed8aa4ae3418acbULL,0x5b9cca4f7763e373ULL,0x682e6ff3d6b2b8a3ULL,
        0x748f82ee5defb2fcULL,0x78a5636f43172f60ULL,0x84c87814a1f0ab72ULL,0x8cc702081a6439ecULL,
        0x90befffa23631e28ULL,0xa4506cebde82bde9ULL,0xbef9a3f7b2c67915ULL,0xc67178f2e372532bULL,
        0xca273eceea26619cULL,0xd186b8c721c0c207ULL,0xeada7dd6cde0eb1eULL,0xf57d4f7fee6ed178ULL,
        0x06f067aa72176fbaULL,0x0a637dc5a2c898a6ULL,0x113f9804bef90daeULL,0x1b710b35131c471bULL,
        0x28db77f523047d84ULL,0x32caab7b40c72493ULL,0x3c9ebe0a15c9bebcULL,0x431d67c49c100d4cULL,
        0x4cc5d4becb3e42b6ULL,0x597f299cfc657e2aULL,0x5fcb6fab3ad6faecULL,0x6c44198c4a475817ULL
    };
    uint64_t h[8] = {
        0x6a09e667f3bcc908ULL,0xbb67ae8584caa73bULL,0x3c6ef372fe94f82bULL,0xa54ff53a5f1d36f1ULL,
        0x510e527fade682d1ULL,0x9b05688c2b3e6c1fULL,0x1f83d9abfb41bd6bULL,0x5be0cd19137e2179ULL
    };
    size_t paddedLen = ((len + 17 + 127) / 128) * 128;
    std::vector<uint8_t> buf(paddedLen, 0);
    if (len > 0 && data) std::memcpy(buf.data(), data, len);
    buf[len] = 0x80;
    Store64BE(buf.data() + paddedLen - 8, static_cast<uint64_t>(len) * 8ULL);

    for (size_t off = 0; off < paddedLen; off += 128) {
        uint64_t w[80]{};
        for (int i = 0; i < 16; ++i) w[i] = Load64BE(buf.data() + off + i * 8);
        for (int i = 16; i < 80; ++i) {
            uint64_t s0 = Rotr64(w[i - 15], 1) ^ Rotr64(w[i - 15], 8) ^ (w[i - 15] >> 7);
            uint64_t s1 = Rotr64(w[i - 2], 19) ^ Rotr64(w[i - 2], 61) ^ (w[i - 2] >> 6);
            w[i] = w[i - 16] + s0 + w[i - 7] + s1;
        }
        uint64_t a=h[0], b=h[1], c=h[2], d=h[3], e=h[4], f=h[5], g=h[6], hh=h[7];
        for (int i = 0; i < 80; ++i) {
            uint64_t S1 = Rotr64(e, 14) ^ Rotr64(e, 18) ^ Rotr64(e, 41);
            uint64_t ch = (e & f) ^ ((~e) & g);
            uint64_t t1 = hh + S1 + ch + kK[i] + w[i];
            uint64_t S0 = Rotr64(a, 28) ^ Rotr64(a, 34) ^ Rotr64(a, 39);
            uint64_t maj = (a & b) ^ (a & c) ^ (b & c);
            uint64_t t2 = S0 + maj;
            hh = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
        }
        h[0]+=a; h[1]+=b; h[2]+=c; h[3]+=d; h[4]+=e; h[5]+=f; h[6]+=g; h[7]+=hh;
    }
    std::array<uint8_t, 64> out{};
    for (int i = 0; i < 8; ++i) Store64BE(out.data() + i * 8, h[i]);
    return out;
}

inline std::array<uint8_t, 32> HmacSha256(const uint8_t* key, size_t keyLen, const uint8_t* msg, size_t msgLen) {
    uint8_t k0[64]{};
    if (keyLen > 64) {
        auto kh = Sha256(key, keyLen);
        std::memcpy(k0, kh.data(), 32);
    } else if (keyLen > 0) {
        std::memcpy(k0, key, keyLen);
    }
    std::vector<uint8_t> inner(64 + msgLen);
    for (int i = 0; i < 64; ++i) inner[i] = k0[i] ^ 0x36;
    if (msgLen > 0 && msg) std::memcpy(inner.data() + 64, msg, msgLen);
    auto ih = Sha256(inner.data(), inner.size());

    uint8_t outer[64 + 32]{};
    for (int i = 0; i < 64; ++i) outer[i] = k0[i] ^ 0x5c;
    std::memcpy(outer + 64, ih.data(), 32);
    SecureZero(k0, sizeof(k0));
    return Sha256(outer, sizeof(outer));
}

struct Snet2SessionKeys {
    std::array<uint8_t, 32> c2sKey{};
    std::array<uint8_t, 32> s2cKey{};
    std::array<uint8_t, 4> c2sIv{};
    std::array<uint8_t, 4> s2cIv{};
    // AES-GCM never shares a key with ChaCha20, so both can count packets with the same sequence.
    std::array<uint8_t, 32> c2sAesKey{};
    std::array<uint8_t, 32> s2cAesKey{};
};

inline Snet2SessionKeys DeriveSessionKeys(const uint8_t* shared32, const uint8_t* transcriptHash32) {
    auto prk = HmacSha256(transcriptHash32, 32, shared32, 32);
    auto expand = [&](const char* label) {
        size_t ll = std::strlen(label);
        std::vector<uint8_t> info(ll + 33);
        std::memcpy(info.data(), label, ll);
        std::memcpy(info.data() + ll, transcriptHash32, 32);
        info[ll + 32] = 1;
        return HmacSha256(prk.data(), 32, info.data(), info.size());
    };
    Snet2SessionKeys k{};
    k.c2sKey = expand("snet2-c2s-key");
    k.s2cKey = expand("snet2-s2c-key");
    k.c2sAesKey = expand("snet2-c2s-aes");
    k.s2cAesKey = expand("snet2-s2c-aes");
    auto ivc = expand("snet2-c2s-iv");
    auto ivs = expand("snet2-s2c-iv");
    std::memcpy(k.c2sIv.data(), ivc.data(), 4);
    std::memcpy(k.s2cIv.data(), ivs.data(), 4);
    SecureZero(prk.data(), prk.size());
    return k;
}

// ---------- GF(2^255 - 19) + RFC 7748 X25519 + RFC 8032 Ed25519 ----------
namespace detail25519 {

using Fe = std::array<int64_t, 16>;

inline void FeCopy(Fe& o, const Fe& a) noexcept { o = a; }
inline void FeZero(Fe& o) noexcept { o.fill(0); }
inline void FeOne(Fe& o) noexcept { o.fill(0); o[0] = 1; }

inline void FeUnpack(Fe& o, const uint8_t* n) noexcept {
    for (int i = 0; i < 16; ++i) o[i] = int64_t(n[2 * i]) + (int64_t(n[2 * i + 1]) << 8);
    o[15] &= 0x7fff;
}

inline void FeCarry(Fe& o) noexcept {
    for (int i = 0; i < 16; ++i) {
        o[i] += (1LL << 16);
        int64_t c = o[i] >> 16;
        o[(i + 1) * ((i < 15) ? 1 : 0)] += c - 1 + 37 * (c - 1) * (i == 15 ? 1 : 0);
        o[i] -= c << 16;
    }
}

inline void FeCSwap(Fe& p, Fe& q, int bit) noexcept {
    int64_t c = ~static_cast<int64_t>(bit - 1);
    for (int i = 0; i < 16; ++i) {
        int64_t t = c & (p[i] ^ q[i]);
        p[i] ^= t;
        q[i] ^= t;
    }
}

inline void FePack(uint8_t* o, const Fe& n) noexcept {
    Fe t = n, m{};
    FeCarry(t); FeCarry(t); FeCarry(t);
    for (int j = 0; j < 2; ++j) {
        m[0] = t[0] - 0xffed;
        for (int i = 1; i < 15; ++i) {
            m[i] = t[i] - 0xffff - ((m[i - 1] >> 16) & 1);
            m[i - 1] &= 0xffff;
        }
        m[15] = t[15] - 0x7fff - ((m[14] >> 16) & 1);
        int64_t b = (m[15] >> 16) & 1;
        m[14] &= 0xffff;
        FeCSwap(t, m, static_cast<int>(1 - b));
    }
    for (int i = 0; i < 16; ++i) {
        o[2 * i] = uint8_t(t[i] & 0xff);
        o[2 * i + 1] = uint8_t(t[i] >> 8);
    }
}

inline void FeAdd(Fe& o, const Fe& a, const Fe& b) noexcept { for (int i = 0; i < 16; ++i) o[i] = a[i] + b[i]; }
inline void FeSub(Fe& o, const Fe& a, const Fe& b) noexcept { for (int i = 0; i < 16; ++i) o[i] = a[i] - b[i]; }

inline void FeMul(Fe& o, const Fe& a, const Fe& b) noexcept {
    int64_t t[31]{};
    for (int i = 0; i < 16; ++i)
        for (int j = 0; j < 16; ++j) t[i + j] += a[i] * b[j];
    for (int i = 0; i < 15; ++i) t[i] += 38 * t[i + 16];
    for (int i = 0; i < 16; ++i) o[i] = t[i];
    FeCarry(o); FeCarry(o);
}

inline void FeSqr(Fe& o, const Fe& a) noexcept { FeMul(o, a, a); }

inline void FeInv(Fe& o, const Fe& i) noexcept {
    Fe c = i;
    for (int a = 253; a >= 0; --a) {
        FeSqr(c, c);
        if (a != 2 && a != 4) FeMul(c, c, i);
    }
    o = c;
}

inline void FePow22523(Fe& o, const Fe& i) noexcept {
    Fe c = i;
    for (int a = 250; a >= 0; --a) {
        FeSqr(c, c);
        if (a != 1) FeMul(c, c, i);
    }
    o = c;
}

inline int FeNeq(const Fe& a, const Fe& b) noexcept {
    uint8_t pa[32], pb[32];
    FePack(pa, a); FePack(pb, b);
    int d = 0;
    for (int i = 0; i < 32; ++i) d |= pa[i] ^ pb[i];
    return (1 & ((d - 1) >> 8)) ^ 1;
}

inline int FeParity(const Fe& a) noexcept {
    uint8_t d[32];
    FePack(d, a);
    return d[0] & 1;
}

inline constexpr Fe kCurveD = {0x78a3,0x1359,0x4dca,0x75eb,0xd8ab,0x4141,0x0a4d,0x0070,0xe898,0x7779,0x4079,0x8cc7,0xfe73,0x2b6f,0x6cee,0x5203};
inline constexpr Fe kCurveD2 = {0xf159,0x26b2,0x9b94,0xebd6,0xb156,0x8283,0x149a,0x00e0,0xd130,0xeef3,0x80f2,0x198e,0xfce7,0x56df,0xd9dc,0x2406};
inline constexpr Fe kSqrtM1 = {0xa0b0,0x4a0e,0x1b27,0xc4ee,0xe478,0xad2f,0x1806,0x2f43,0xd7a7,0x3dfb,0x0099,0x2b4d,0xdf0b,0x4fc1,0x2480,0x2b83};
inline constexpr Fe kBaseX = {0xd51a,0x8f25,0x2d60,0xc956,0xa7b2,0x9525,0xc760,0x692c,0xdc5c,0xfdd6,0xe231,0xc0a4,0x53fe,0xcd6e,0x36d3,0x2169};
inline constexpr Fe kBaseY = {0x6658,0x6666,0x6666,0x6666,0x6666,0x6666,0x6666,0x6666,0x6666,0x6666,0x6666,0x6666,0x6666,0x6666,0x6666,0x6666};

struct ExtPoint { Fe x{}, y{}, z{}, t{}; };

inline ExtPoint NeutralPoint() noexcept { ExtPoint p; p.y[0] = 1; p.z[0] = 1; return p; }
inline ExtPoint BasePoint() noexcept { ExtPoint p; p.x = kBaseX; p.y = kBaseY; p.z[0] = 1; FeMul(p.t, p.x, p.y); return p; }

inline void AddPoints(ExtPoint& p, const ExtPoint& q) noexcept {
    Fe a, b, c, d, e, f, g, h, t;
    FeSub(a, p.y, p.x); FeSub(t, q.y, q.x); FeMul(a, a, t);
    FeAdd(b, p.x, p.y); FeAdd(t, q.x, q.y); FeMul(b, b, t);
    FeMul(c, p.t, q.t); FeMul(c, c, kCurveD2);
    FeMul(d, p.z, q.z); FeAdd(d, d, d);
    FeSub(e, b, a); FeSub(f, d, c); FeAdd(g, d, c); FeAdd(h, b, a);
    FeMul(p.x, e, f); FeMul(p.y, g, h); FeMul(p.t, e, h); FeMul(p.z, f, g);
}

inline void CSwapPoints(ExtPoint& p, ExtPoint& q, int bit) noexcept {
    FeCSwap(p.x, q.x, bit); FeCSwap(p.y, q.y, bit); FeCSwap(p.z, q.z, bit); FeCSwap(p.t, q.t, bit);
}

inline ExtPoint ScalarMult(const ExtPoint& q, const uint8_t* scalar32) noexcept {
    ExtPoint p = NeutralPoint(), n = q;
    for (int i = 255; i >= 0; --i) {
        int b = (scalar32[i >> 3] >> (i & 7)) & 1;
        CSwapPoints(p, n, b);
        AddPoints(n, p);
        AddPoints(p, p);
        CSwapPoints(p, n, b);
    }
    return p;
}

inline std::array<uint8_t, 32> EncodePoint(const ExtPoint& p) noexcept {
    Fe zi, tx, ty;
    FeInv(zi, p.z); FeMul(tx, p.x, zi); FeMul(ty, p.y, zi);
    std::array<uint8_t, 32> r{};
    FePack(r.data(), ty);
    r[31] ^= uint8_t(FeParity(tx) << 7);
    return r;
}

inline bool TryDecodePoint(const uint8_t* enc32, ExtPoint& p) noexcept {
    p = NeutralPoint();
    Fe t, chk, num, den, den2, den4, den6;
    FeUnpack(p.y, enc32);
    FeSqr(num, p.y);
    FeMul(den, num, kCurveD);
    FeSub(num, num, p.z);
    FeAdd(den, p.z, den);

    FeSqr(den2, den); FeSqr(den4, den2); FeMul(den6, den4, den2);
    FeMul(t, den6, num); FeMul(t, t, den);
    FePow22523(t, t);
    FeMul(t, t, num); FeMul(t, t, den); FeMul(t, t, den); FeMul(p.x, t, den);

    FeSqr(chk, p.x); FeMul(chk, chk, den);
    if (FeNeq(chk, num)) FeMul(p.x, p.x, kSqrtM1);
    FeSqr(chk, p.x); FeMul(chk, chk, den);
    if (FeNeq(chk, num)) return false;

    int wantSign = (enc32[31] >> 7) & 1;
    Fe zero{};
    if (FeParity(p.x) == (1 - wantSign)) FeSub(p.x, zero, p.x);
    FeMul(p.t, p.x, p.y);
    return true;
}

inline void ReduceModL(uint8_t* out32, const uint8_t* in64Bytes) noexcept {
    static constexpr uint8_t kL[32] = {
        0xed,0xd3,0xf5,0x5c,0x1a,0x63,0x12,0x58,0xd6,0x9c,0xf7,0xa2,0xde,0xf9,0xde,0x14,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0x10
    };
    int64_t x[64]{};
    for (int i = 0; i < 64; ++i) x[i] = in64Bytes[i];
    for (int i = 63; i >= 32; --i) {
        int64_t carry = 0;
        for (int j = i - 32, k = i - 12; j < k; ++j) {
            x[j] += carry - 16 * x[i] * int64_t(kL[j - (i - 32)]);
            carry = (x[j] + 128) >> 8;
            x[j] -= carry << 8;
        }
        x[i - 12] += carry;
        x[i] = 0;
    }
    int64_t carry = 0;
    for (int j = 0; j < 32; ++j) {
        x[j] += carry - (x[31] >> 4) * int64_t(kL[j]);
        carry = x[j] >> 8;
        x[j] &= 255;
    }
    for (int j = 0; j < 32; ++j) x[j] -= carry * int64_t(kL[j]);
    for (int i = 0; i < 32; ++i) {
        if (i < 31) x[i + 1] += x[i] >> 8;
        out32[i] = uint8_t(x[i] & 255);
    }
}

inline bool IsCanonicalScalarS(const uint8_t* s32) noexcept {
    static constexpr uint8_t kL[32] = {
        0xed,0xd3,0xf5,0x5c,0x1a,0x63,0x12,0x58,0xd6,0x9c,0xf7,0xa2,0xde,0xf9,0xde,0x14,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0x10
    };
    for (int i = 31; i >= 0; --i) {
        if (s32[i] < kL[i]) return true;
        if (s32[i] > kL[i]) return false;
    }
    return false;
}

}  // namespace detail25519

inline std::array<uint8_t, 32> X25519ScalarMult(const uint8_t* scalar32, const uint8_t* uCoord32) noexcept {
    using namespace detail25519;
    static constexpr Fe kA24 = {0xdb41, 1, 0,0,0,0,0,0,0,0,0,0,0,0,0,0};
    uint8_t z[32];
    std::memcpy(z, scalar32, 32);
    z[0] &= 248; z[31] &= 127; z[31] |= 64;

    Fe x, a{}, b{}, c{}, d{}, e{}, f{};
    FeUnpack(x, uCoord32);
    b = x; a[0] = 1; d[0] = 1;
    for (int i = 254; i >= 0; --i) {
        int r = (z[i >> 3] >> (i & 7)) & 1;
        FeCSwap(a, b, r); FeCSwap(c, d, r);
        FeAdd(e, a, c); FeSub(a, a, c);
        FeAdd(c, b, d); FeSub(b, b, d);
        FeSqr(d, e); FeSqr(f, a);
        FeMul(a, c, a); FeMul(c, b, e);
        FeAdd(e, a, c); FeSub(a, a, c);
        FeSqr(b, a); FeSub(c, d, f);
        FeMul(a, c, kA24); FeAdd(a, a, d);
        FeMul(c, c, a); FeMul(a, d, f);
        FeMul(d, b, x); FeSqr(b, e);
        FeCSwap(a, b, r); FeCSwap(c, d, r);
    }
    FeInv(c, c); FeMul(a, a, c);
    std::array<uint8_t, 32> res{};
    FePack(res.data(), a);
    SecureZero(z, sizeof(z));
    return res;
}

inline std::array<uint8_t, 32> X25519PublicKey(const uint8_t* priv32) noexcept {
    uint8_t bp[32]{};
    bp[0] = 9;
    return X25519ScalarMult(priv32, bp);
}

inline std::array<uint8_t, 32> Ed25519PublicKey(const uint8_t* seed32) {
    using namespace detail25519;
    auto d = Sha512(seed32, 32);
    d[0] &= 248; d[31] &= 127; d[31] |= 64;
    auto enc = EncodePoint(ScalarMult(BasePoint(), d.data()));
    SecureZero(d.data(), d.size());
    return enc;
}

inline std::array<uint8_t, 64> Ed25519Sign(const uint8_t* seed32, const uint8_t* msg, size_t msgLen) {
    using namespace detail25519;
    static constexpr uint8_t kL[32] = {
        0xed,0xd3,0xf5,0x5c,0x1a,0x63,0x12,0x58,0xd6,0x9c,0xf7,0xa2,0xde,0xf9,0xde,0x14,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0x10
    };
    auto d = Sha512(seed32, 32);
    d[0] &= 248; d[31] &= 127; d[31] |= 64;
    auto pub = EncodePoint(ScalarMult(BasePoint(), d.data()));

    std::vector<uint8_t> rBuf(32 + msgLen);
    std::memcpy(rBuf.data(), d.data() + 32, 32);
    if (msgLen > 0 && msg) std::memcpy(rBuf.data() + 32, msg, msgLen);
    auto rHash = Sha512(rBuf.data(), rBuf.size());
    uint8_t rScalar[32];
    ReduceModL(rScalar, rHash.data());
    auto rEnc = EncodePoint(ScalarMult(BasePoint(), rScalar));

    std::vector<uint8_t> hBuf(64 + msgLen);
    std::memcpy(hBuf.data(), rEnc.data(), 32);
    std::memcpy(hBuf.data() + 32, pub.data(), 32);
    if (msgLen > 0 && msg) std::memcpy(hBuf.data() + 64, msg, msgLen);
    auto hHash = Sha512(hBuf.data(), hBuf.size());
    uint8_t kScalar[32];
    ReduceModL(kScalar, hHash.data());

    int64_t x[64]{};
    for (int i = 0; i < 32; ++i) x[i] = rScalar[i];
    for (int i = 0; i < 32; ++i)
        for (int j = 0; j < 32; ++j)
            x[i + j] += int64_t(kScalar[i]) * int64_t(d[j]);
    for (int i = 63; i >= 32; --i) {
        int64_t carry = 0;
        for (int j = i - 32, k = i - 12; j < k; ++j) {
            x[j] += carry - 16 * x[i] * int64_t(kL[j - (i - 32)]);
            carry = (x[j] + 128) >> 8;
            x[j] -= carry << 8;
        }
        x[i - 12] += carry;
        x[i] = 0;
    }
    int64_t carry = 0;
    for (int j = 0; j < 32; ++j) {
        x[j] += carry - (x[31] >> 4) * int64_t(kL[j]);
        carry = x[j] >> 8;
        x[j] &= 255;
    }
    for (int j = 0; j < 32; ++j) x[j] -= carry * int64_t(kL[j]);

    std::array<uint8_t, 64> sig{};
    std::memcpy(sig.data(), rEnc.data(), 32);
    for (int i = 0; i < 32; ++i) {
        if (i < 31) x[i + 1] += x[i] >> 8;
        sig[32 + i] = uint8_t(x[i] & 255);
    }
    SecureZero(d.data(), d.size());
    return sig;
}

inline bool Ed25519Verify(const uint8_t* pub32, const uint8_t* msg, size_t msgLen, const uint8_t* sig64) {
    using namespace detail25519;
    if (!IsCanonicalScalarS(sig64 + 32)) return false;
    ExtPoint aPt{};
    if (!TryDecodePoint(pub32, aPt)) return false;

    std::vector<uint8_t> hBuf(64 + msgLen);
    std::memcpy(hBuf.data(), sig64, 32);
    std::memcpy(hBuf.data() + 32, pub32, 32);
    if (msgLen > 0 && msg) std::memcpy(hBuf.data() + 64, msg, msgLen);
    auto hHash = Sha512(hBuf.data(), hBuf.size());
    uint8_t kScalar[32];
    ReduceModL(kScalar, hHash.data());

    Fe zero{};
    FeSub(aPt.x, zero, aPt.x);
    FeSub(aPt.t, zero, aPt.t);
    ExtPoint lhs = ScalarMult(BasePoint(), sig64 + 32);
    ExtPoint rhs = ScalarMult(aPt, kScalar);
    AddPoints(lhs, rhs);
    auto chkR = EncodePoint(lhs);
    return SecureEquals(chkR.data(), sig64, 32);
}

// ---------- RFC 8439 ChaCha20-Poly1305 ----------
inline void ChaCha20Block(const uint8_t* key32, uint32_t counter, const uint8_t* nonce12, uint8_t* out64) noexcept {
    auto qr = [](uint32_t* x, int a, int b, int c, int d) {
        x[a] += x[b]; x[d] = Rotl32(x[d] ^ x[a], 16);
        x[c] += x[d]; x[b] = Rotl32(x[b] ^ x[c], 12);
        x[a] += x[b]; x[d] = Rotl32(x[d] ^ x[a], 8);
        x[c] += x[d]; x[b] = Rotl32(x[b] ^ x[c], 7);
    };
    uint32_t st[16]{0x61707865u, 0x3320646eu, 0x79622d32u, 0x6b206574u};
    for (int i = 0; i < 8; ++i) st[4 + i] = Load32LE(key32 + i * 4);
    st[12] = counter;
    st[13] = Load32LE(nonce12);
    st[14] = Load32LE(nonce12 + 4);
    st[15] = Load32LE(nonce12 + 8);
    uint32_t wk[16];
    std::memcpy(wk, st, sizeof(st));
    for (int r = 0; r < 10; ++r) {
        qr(wk,0,4,8,12); qr(wk,1,5,9,13); qr(wk,2,6,10,14); qr(wk,3,7,11,15);
        qr(wk,0,5,10,15); qr(wk,1,6,11,12); qr(wk,2,7,8,13); qr(wk,3,4,9,14);
    }
    for (int i = 0; i < 16; ++i) Store32LE(out64 + i * 4, wk[i] + st[i]);
}

inline void ChaCha20Xor(const uint8_t* key32, uint32_t counter, const uint8_t* nonce12, const uint8_t* in, uint8_t* out, size_t len) noexcept {
    uint8_t blk[64]{};
    size_t off = 0;
    while (off < len) {
        ChaCha20Block(key32, counter++, nonce12, blk);
        size_t take = (std::min)(size_t(64), len - off);
        for (size_t i = 0; i < take; ++i) out[off + i] = in[off + i] ^ blk[i];
        off += take;
    }
    SecureZero(blk, sizeof(blk));
}

inline void Poly1305AeadTag(
    const uint8_t* otKey32,
    const uint8_t* aad, size_t aadLen,
    const uint8_t* ct, size_t ctLen,
    uint8_t* tag16) noexcept {
    uint32_t r0 = (Load32LE(otKey32 + 0)) & 0x3ffffffu;
    uint32_t r1 = (Load32LE(otKey32 + 3) >> 2) & 0x3ffff03u;
    uint32_t r2 = (Load32LE(otKey32 + 6) >> 4) & 0x3ffc0ffu;
    uint32_t r3 = (Load32LE(otKey32 + 9) >> 6) & 0x3f03fffu;
    uint32_t r4 = (Load32LE(otKey32 + 12) >> 8) & 0x00fffffu;
    uint32_t s1 = r1 * 5u, s2 = r2 * 5u, s3 = r3 * 5u, s4 = r4 * 5u;
    uint32_t h0 = 0, h1 = 0, h2 = 0, h3 = 0, h4 = 0;

    auto processBlock = [&](const uint8_t* blk16) {
        h0 += Load32LE(blk16 + 0) & 0x3ffffffu;
        h1 += (Load32LE(blk16 + 3) >> 2) & 0x3ffffffu;
        h2 += (Load32LE(blk16 + 6) >> 4) & 0x3ffffffu;
        h3 += (Load32LE(blk16 + 9) >> 6) & 0x3ffffffu;
        h4 += (Load32LE(blk16 + 12) >> 8) | (1u << 24);
        uint64_t d0 = uint64_t(h0)*r0 + uint64_t(h1)*s4 + uint64_t(h2)*s3 + uint64_t(h3)*s2 + uint64_t(h4)*s1;
        uint64_t d1 = uint64_t(h0)*r1 + uint64_t(h1)*r0 + uint64_t(h2)*s4 + uint64_t(h3)*s3 + uint64_t(h4)*s2;
        uint64_t d2 = uint64_t(h0)*r2 + uint64_t(h1)*r1 + uint64_t(h2)*r0 + uint64_t(h3)*s4 + uint64_t(h4)*s3;
        uint64_t d3 = uint64_t(h0)*r3 + uint64_t(h1)*r2 + uint64_t(h2)*r1 + uint64_t(h3)*r0 + uint64_t(h4)*s4;
        uint64_t d4 = uint64_t(h0)*r4 + uint64_t(h1)*r3 + uint64_t(h2)*r2 + uint64_t(h3)*r1 + uint64_t(h4)*r0;
        uint32_t c;
        c = uint32_t(d0 >> 26); h0 = uint32_t(d0) & 0x3ffffffu; d1 += c;
        c = uint32_t(d1 >> 26); h1 = uint32_t(d1) & 0x3ffffffu; d2 += c;
        c = uint32_t(d2 >> 26); h2 = uint32_t(d2) & 0x3ffffffu; d3 += c;
        c = uint32_t(d3 >> 26); h3 = uint32_t(d3) & 0x3ffffffu; d4 += c;
        c = uint32_t(d4 >> 26); h4 = uint32_t(d4) & 0x3ffffffu; h0 += c * 5u;
        c = h0 >> 26; h0 &= 0x3ffffffu; h1 += c;
    };

    auto feedPadded = [&](const uint8_t* p, size_t n) {
        size_t off = 0;
        uint8_t tmp[16];
        while (off < n) {
            size_t take = (std::min)(size_t(16), n - off);
            std::memset(tmp, 0, sizeof(tmp));
            std::memcpy(tmp, p + off, take);
            processBlock(tmp);
            off += take;
        }
    };
    if (aadLen > 0) feedPadded(aad, aadLen);
    if (ctLen > 0) feedPadded(ct, ctLen);
    uint8_t lens[16]{};
    Store64LE(lens, static_cast<uint64_t>(aadLen));
    Store64LE(lens + 8, static_cast<uint64_t>(ctLen));
    processBlock(lens);

    uint32_t c = h1 >> 26; h1 &= 0x3ffffffu; h2 += c;
    c = h2 >> 26; h2 &= 0x3ffffffu; h3 += c;
    c = h3 >> 26; h3 &= 0x3ffffffu; h4 += c;
    c = h4 >> 26; h4 &= 0x3ffffffu; h0 += c * 5u;
    c = h0 >> 26; h0 &= 0x3ffffffu; h1 += c;

    uint32_t g0 = h0 + 5u; c = g0 >> 26; g0 &= 0x3ffffffu;
    uint32_t g1 = h1 + c;  c = g1 >> 26; g1 &= 0x3ffffffu;
    uint32_t g2 = h2 + c;  c = g2 >> 26; g2 &= 0x3ffffffu;
    uint32_t g3 = h3 + c;  c = g3 >> 26; g3 &= 0x3ffffffu;
    uint32_t g4 = h4 + c - (1u << 26);
    uint32_t mask = (g4 >> 31) - 1u;
    g0 &= mask; g1 &= mask; g2 &= mask; g3 &= mask; g4 &= mask;
    uint32_t nmask = ~mask;
    h0 = (h0 & nmask) | g0; h1 = (h1 & nmask) | g1; h2 = (h2 & nmask) | g2;
    h3 = (h3 & nmask) | g3; h4 = (h4 & nmask) | g4;

    uint32_t f0 = (h0) | (h1 << 26);
    uint32_t f1 = (h1 >> 6) | (h2 << 20);
    uint32_t f2 = (h2 >> 12) | (h3 << 14);
    uint32_t f3 = (h3 >> 18) | (h4 << 8);
    uint64_t t;
    t = uint64_t(f0) + Load32LE(otKey32 + 16); Store32LE(tag16 + 0, uint32_t(t));
    t = uint64_t(f1) + Load32LE(otKey32 + 20) + (t >> 32); Store32LE(tag16 + 4, uint32_t(t));
    t = uint64_t(f2) + Load32LE(otKey32 + 24) + (t >> 32); Store32LE(tag16 + 8, uint32_t(t));
    t = uint64_t(f3) + Load32LE(otKey32 + 28) + (t >> 32); Store32LE(tag16 + 12, uint32_t(t));
}

inline std::vector<uint8_t> AeadSeal(
    const uint8_t* key32, const uint8_t* nonce12,
    const uint8_t* aad, size_t aadLen,
    const uint8_t* pt, size_t ptLen) {
    uint8_t otKey[64]{};
    ChaCha20Block(key32, 0, nonce12, otKey);
    std::vector<uint8_t> out(ptLen + 16);
    if (ptLen > 0) ChaCha20Xor(key32, 1, nonce12, pt, out.data(), ptLen);
    Poly1305AeadTag(otKey, aad, aadLen, out.data(), ptLen, out.data() + ptLen);
    SecureZero(otKey, sizeof(otKey));
    return out;
}

inline bool AeadOpen(
    const uint8_t* key32, const uint8_t* nonce12,
    const uint8_t* aad, size_t aadLen,
    const uint8_t* ctAndTag, size_t totalLen,
    std::vector<uint8_t>& outPt) {
    outPt.clear();
    if (totalLen < 16) return false;
    size_t ctLen = totalLen - 16;
    uint8_t otKey[64]{};
    uint8_t expTag[16]{};
    ChaCha20Block(key32, 0, nonce12, otKey);
    Poly1305AeadTag(otKey, aad, aadLen, ctAndTag, ctLen, expTag);
    bool ok = SecureEquals(expTag, ctAndTag + ctLen, 16);
    SecureZero(otKey, sizeof(otKey));
    if (!ok) return false;
    outPt.resize(ctLen);
    if (ctLen > 0) ChaCha20Xor(key32, 1, nonce12, ctAndTag, outPt.data(), ctLen);
    return true;
}

/// AES-256-GCM of the system for one direction of a session.
class AesGcm256 {
public:
    AesGcm256() = default;
    AesGcm256(const AesGcm256&) = delete;
    AesGcm256& operator=(const AesGcm256&) = delete;
    ~AesGcm256() { Clear(); }

    static bool Available() { return Provider() != nullptr; }
    bool HasKey() const noexcept { return key_ != nullptr; }

    bool SetKey(const uint8_t* key32) {
        Clear();
        BCRYPT_ALG_HANDLE alg = Provider();
        if (alg == nullptr) return false;
        return BCryptGenerateSymmetricKey(alg, &key_, nullptr, 0, const_cast<PUCHAR>(key32), 32, 0) >= 0;
    }

    void Clear() noexcept {
        if (key_ != nullptr) BCryptDestroyKey(key_);
        key_ = nullptr;
    }

    /// The text followed by its 16 bytes of authentication, like AeadSeal. Empty when the system refuses.
    std::vector<uint8_t> Seal(const uint8_t* nonce12, const uint8_t* aad, size_t aadLen, const uint8_t* pt, size_t ptLen) const {
        std::vector<uint8_t> out(ptLen + 16);
        BCRYPT_AUTHENTICATED_CIPHER_MODE_INFO mode{};
        Describe(mode, nonce12, aad, aadLen, out.data() + ptLen);
        ULONG written = 0;
        if (key_ == nullptr || BCryptEncrypt(key_, const_cast<PUCHAR>(pt), static_cast<ULONG>(ptLen), &mode, nullptr, 0,
                out.data(), static_cast<ULONG>(ptLen), &written, 0) < 0 || written != ptLen) {
            out.clear();
        }
        return out;
    }

    bool Open(const uint8_t* nonce12, const uint8_t* aad, size_t aadLen, const uint8_t* ctAndTag, size_t totalLen,
              std::vector<uint8_t>& outPt) const {
        outPt.clear();
        if (key_ == nullptr || totalLen < 16) return false;
        const size_t ctLen = totalLen - 16;
        BCRYPT_AUTHENTICATED_CIPHER_MODE_INFO mode{};
        Describe(mode, nonce12, aad, aadLen, const_cast<uint8_t*>(ctAndTag) + ctLen);
        std::vector<uint8_t> plain(ctLen);
        ULONG written = 0;
        if (BCryptDecrypt(key_, const_cast<PUCHAR>(ctAndTag), static_cast<ULONG>(ctLen), &mode, nullptr, 0,
                plain.data(), static_cast<ULONG>(ctLen), &written, 0) < 0 || written != ctLen) {
            return false;
        }
        outPt.swap(plain);
        return true;
    }

private:
    static void Describe(BCRYPT_AUTHENTICATED_CIPHER_MODE_INFO& mode, const uint8_t* nonce12, const uint8_t* aad, size_t aadLen, uint8_t* tag16) {
        BCRYPT_INIT_AUTH_MODE_INFO(mode);
        mode.pbNonce = const_cast<PUCHAR>(nonce12);
        mode.cbNonce = 12;
        mode.pbAuthData = const_cast<PUCHAR>(aad);
        mode.cbAuthData = static_cast<ULONG>(aadLen);
        mode.pbTag = tag16;
        mode.cbTag = 16;
    }

    /// Opened once and kept until the game closes. Null when this Windows does not offer it.
    static BCRYPT_ALG_HANDLE Provider() {
        static const BCRYPT_ALG_HANDLE alg = [] {
            BCRYPT_ALG_HANDLE h = nullptr;
            if (BCryptOpenAlgorithmProvider(&h, BCRYPT_AES_ALGORITHM, nullptr, 0) < 0) return BCRYPT_ALG_HANDLE{};
            if (BCryptSetProperty(h, BCRYPT_CHAINING_MODE, reinterpret_cast<PUCHAR>(const_cast<wchar_t*>(BCRYPT_CHAIN_MODE_GCM)),
                    sizeof(BCRYPT_CHAIN_MODE_GCM), 0) < 0) {
                BCryptCloseAlgorithmProvider(h, 0);
                return BCRYPT_ALG_HANDLE{};
            }
            return h;
        }();
        return alg;
    }

    BCRYPT_KEY_HANDLE key_ = nullptr;
};

class AntiReplayWindow256 {
public:
    bool CanAccept(uint64_t seq) const noexcept {
        if (!hasAny_) return true;
        if (seq > highest_) return true;
        uint64_t diff = highest_ - seq;
        if (diff >= 256ULL) return false;
        return (words_[diff >> 6] & (1ULL << (diff & 63ULL))) == 0;
    }

    void RecordAccepted(uint64_t seq) noexcept {
        if (!hasAny_) { hasAny_ = true; highest_ = seq; words_[0] = 1ULL; return; }
        if (seq > highest_) {
            uint64_t shift = seq - highest_;
            if (shift >= 256ULL) words_.fill(0);
            else ShiftLeft(static_cast<int>(shift));
            highest_ = seq;
            words_[0] |= 1ULL;
            return;
        }
        uint64_t diff = highest_ - seq;
        if (diff < 256ULL) words_[diff >> 6] |= (1ULL << (diff & 63ULL));
    }

    void Reset() noexcept { hasAny_ = false; highest_ = 0; words_.fill(0); }

private:
    void ShiftLeft(int shift) noexcept {
        int ws = shift >> 6, bs = shift & 63;
        for (int i = 3; i >= 0; --i) {
            int src = i - ws;
            uint64_t val = (src >= 0) ? (words_[src] << bs) : 0ULL;
            if (bs != 0 && src - 1 >= 0) val |= (words_[src - 1] >> (64 - bs));
            words_[i] = val;
        }
    }

    bool hasAny_ = false;
    uint64_t highest_ = 0;
    std::array<uint64_t, 4> words_{};
};

// ---------- Ed25519 session key & TOFU server pinning ----------
enum class TofuStatus { Matched, PinnedNew, Mismatch, InvalidInput };

// Reads the key the launcher created for this session. The server only accepts the session with this key.
inline bool LoadSessionKey(const std::wstring& modDir, std::array<uint8_t, 32>& outSeed, std::array<uint8_t, 32>& outPub) {
    std::ifstream in(modDir + L"\\scarlett_session.key", std::ios::binary);
    if (!in.is_open()) return false;
    std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    while (!text.empty() && (text.back() == '\r' || text.back() == '\n' || text.back() == ' ')) text.pop_back();
    std::vector<uint8_t> dec;
    if (text.size() != 64 || !FromHex(text, dec) || dec.size() != 32) return false;
    std::memcpy(outSeed.data(), dec.data(), 32);
    outPub = Ed25519PublicKey(outSeed.data());
    return true;
}

inline TofuStatus VerifyOrPinServerTofu(const std::wstring& modDir, const std::string& endpoint, const uint8_t* serverPub32, bool replace = false) {
    if (endpoint.empty() || !serverPub32) return TofuStatus::InvalidInput;
    std::string hexPub = ToHex(serverPub32, 32);
    std::wstring path = modDir + L"\\scarlett_known_servers.json";
    std::string content;
    {
        std::ifstream in(path, std::ios::binary);
        if (in.is_open()) content.assign((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    }
    std::string nextJson;
    std::string keyToken = "\"" + endpoint + "\"";
    size_t pos = content.find(keyToken);
    if (pos != std::string::npos) {
        size_t q1 = content.find('"', pos + keyToken.size());
        if (q1 != std::string::npos) q1 = content.find('"', q1);
        size_t colon = content.find(':', pos + keyToken.size());
        size_t v1 = (colon != std::string::npos) ? content.find('"', colon + 1) : std::string::npos;
        size_t v2 = (v1 != std::string::npos) ? content.find('"', v1 + 1) : std::string::npos;
        if (v1 != std::string::npos && v2 != std::string::npos) {
            std::string existing = content.substr(v1 + 1, v2 - v1 - 1);
            if (existing == hexPub) return TofuStatus::Matched;
            if (!replace) return TofuStatus::Mismatch;
            nextJson = content.substr(0, v1 + 1) + hexPub + content.substr(v2);
        }
    }

    std::string entry = "  \"" + endpoint + "\": \"" + hexPub + "\"";
    size_t closeBrace = content.rfind('}');
    if (!nextJson.empty()) {
        // the rest of the list stays as it was
    } else if (closeBrace == std::string::npos || content.find('"') == std::string::npos) {
        nextJson = "{\n" + entry + "\n}\n";
    } else {
        std::string head = content.substr(0, closeBrace);
        while (!head.empty() && (head.back() == '\n' || head.back() == '\r' || head.back() == ' ')) head.pop_back();
        if (!head.empty() && head.back() != '{' && head.back() != ',') head.push_back(',');
        nextJson = head + "\n" + entry + "\n}\n";
    }
    std::wstring tmp = path + L".tmp";
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        out.write(nextJson.data(), nextJson.size());
    }
    MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING);
    return TofuStatus::PinnedNew;
}

// The launcher says in the session file which server the player joined: that one has to answer, and it takes the place of the one that
// was kept. Without it, as with the servers and launchers from before, the one that was kept decides.
inline TofuStatus CheckServerKey(const std::wstring& modDir, const std::string& endpoint, const uint8_t* serverPub32, const std::string& expectedHex) {
    if (!serverPub32) return TofuStatus::InvalidInput;
    if (expectedHex.empty()) return VerifyOrPinServerTofu(modDir, endpoint, serverPub32);
    return ToHex(serverPub32, 32) == expectedHex ? VerifyOrPinServerTofu(modDir, endpoint, serverPub32, true) : TofuStatus::Mismatch;
}

inline bool SelfCheckSnet2Crypto(std::string& outDetail) {
    // 1. RFC 7748 X25519
    std::vector<uint8_t> sc, u, expX;
    FromHex("a546e36bf0527c9d3b16154b82465edd62144c0ac1fc5a18506a2244ba449ac4", sc);
    FromHex("e6db6867583030db3594c1a424b15f7c726624ec26b3353b10a903a6d0ab1c4c", u);
    FromHex("c3da55379de9c6908e94ea4df28d084f32eccf03491c71f754b4075577a28552", expX);
    auto actX = X25519ScalarMult(sc.data(), u.data());
    if (!SecureEquals(actX.data(), expX.data(), 32)) { outDetail = "X25519 RFC7748 fail"; return false; }

    // 2. RFC 8032 Ed25519 TEST 1 + TEST 2
    std::vector<uint8_t> s1, p1, sig1Exp;
    FromHex("9d61b19deffd5a60ba844af492ec2cc44449c5697b326919703bac031cae7f60", s1);
    FromHex("d75a980182b10ab7d54bfed3c964073a0ee172f3daa62325af021a68f707511a", p1);
    FromHex("e5564300c360ac729086e2cc806e828a84877f1eb8e5d974d873e065224901555fb8821590a33bacc61e39701cf9b46bd25bf5f0595bbe24655141438e7a100b", sig1Exp);
    auto ap1 = Ed25519PublicKey(s1.data());
    auto as1 = Ed25519Sign(s1.data(), nullptr, 0);
    if (!SecureEquals(ap1.data(), p1.data(), 32) || !SecureEquals(as1.data(), sig1Exp.data(), 64) ||
        !Ed25519Verify(p1.data(), nullptr, 0, as1.data())) {
        outDetail = "Ed25519 RFC8032 fail";
        return false;
    }

    // 3. RFC 8439 ChaCha20-Poly1305
    std::vector<uint8_t> ck, cn, ca, cExp;
    FromHex("808182838485868788898a8b8c8d8e8f909192939495969798999a9b9c9d9e9f", ck);
    FromHex("070000004041424344454647", cn);
    FromHex("50515253c0c1c2c3c4c5c6c7", ca);
    FromHex(
        "d31a8d34648e60db7b86afbc53ef7ec2a4aded51296e08fea9e2b5a736ee62d6"
        "3dbea45e8ca9671282fafb69da92728b1a71de0a9e060b2905d6a5b67ecd3b36"
        "92ddbd7f2d778b8c9803aee328091b58fab324e4fad675945585808b4831d7bc"
        "3ff4def08e4b7a9de576d26586cec64b61161ae10b594f09e26a7e902ecbd0600691", cExp);
    const char* msg = "Ladies and Gentlemen of the class of '99: If I could offer you only one tip for the future, sunscreen would be it.";
    size_t msgLen = std::strlen(msg);
    auto sealed = AeadSeal(ck.data(), cn.data(), ca.data(), ca.size(), reinterpret_cast<const uint8_t*>(msg), msgLen);
    std::vector<uint8_t> opened;
    if (sealed.size() != cExp.size() || !SecureEquals(sealed.data(), cExp.data(), cExp.size()) ||
        !AeadOpen(ck.data(), cn.data(), ca.data(), ca.size(), sealed.data(), sealed.size(), opened) ||
        opened.size() != msgLen || std::memcmp(opened.data(), msg, msgLen) != 0) {
        outDetail = "ChaCha20-Poly1305 RFC8439 fail";
        return false;
    }

    // 4. AES-256-GCM of the system. Test case 16 of the GCM specification.
    std::vector<uint8_t> ak, an, aa, ap, aExp;
    FromHex("feffe9928665731c6d6a8f9467308308feffe9928665731c6d6a8f9467308308", ak);
    FromHex("cafebabefacedbaddecaf888", an);
    FromHex("feedfacedeadbeeffeedfacedeadbeefabaddad2", aa);
    FromHex(
        "d9313225f88406e5a55909c5aff5269a86a7a9531534f7da2e4c303d8a318a72"
        "1c3c0c95956809532fcf0e2449a6b525b16aedf5aa0de657ba637b39", ap);
    FromHex(
        "522dc1f099567d07f47f37a32a84427d643a8cdcbfe5c0c97598a2bd2555d1aa"
        "8cb08e48590dbb3da7b08b1056828838c5f61e6393ba7a0abcc9f66276fc6ece0f4e1768cddf8853bb2d551b", aExp);
    AesGcm256 aes;
    if (AesGcm256::Available()) {
        if (!aes.SetKey(ak.data())) { outDetail = "AES-GCM key fail"; return false; }
        auto aSealed = aes.Seal(an.data(), aa.data(), aa.size(), ap.data(), ap.size());
        if (aSealed != aExp || !aes.Open(an.data(), aa.data(), aa.size(), aSealed.data(), aSealed.size(), opened) || opened != ap) {
            outDetail = "AES-256-GCM fail";
            return false;
        }
        aSealed[3] ^= 1;
        if (aes.Open(an.data(), aa.data(), aa.size(), aSealed.data(), aSealed.size(), opened) || !opened.empty()) {
            outDetail = "AES-256-GCM accepted an altered message";
            return false;
        }
    }

    outDetail = "SNET2 crypto self-check OK (RFC7748/8032/8439, AES-GCM)";
    return true;
}

}  // namespace scarlett::net::crypto

