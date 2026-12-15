#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace scarlett::syncb64 {

inline const char* Alphabet() {
    return "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
}

inline std::string EncodeBytes(const uint8_t* data, size_t len) {
    if (!data || len == 0) return {};
    const char* a = Alphabet();
    std::string out;
    out.reserve(((len + 2) / 3) * 4);
    size_t i = 0;
    while (i + 3 <= len) {
        uint32_t v = (static_cast<uint32_t>(data[i]) << 16) |
                     (static_cast<uint32_t>(data[i + 1]) << 8) |
                     static_cast<uint32_t>(data[i + 2]);
        out.push_back(a[(v >> 18) & 63]);
        out.push_back(a[(v >> 12) & 63]);
        out.push_back(a[(v >> 6) & 63]);
        out.push_back(a[v & 63]);
        i += 3;
    }
    if (i < len) {
        uint32_t v = static_cast<uint32_t>(data[i]) << 16;
        if (i + 1 < len) v |= static_cast<uint32_t>(data[i + 1]) << 8;
        out.push_back(a[(v >> 18) & 63]);
        out.push_back(a[(v >> 12) & 63]);
        out.push_back((i + 1 < len) ? a[(v >> 6) & 63] : '=');
        out.push_back('=');
    }
    return out;
}

inline int DecodeChar(char c) {
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '+') return 62;
    if (c == '/') return 63;
    return -1;
}

inline bool DecodeBytes(const std::string& text, std::vector<uint8_t>& out) {
    out.clear();
    if (text.empty()) return true;
    out.reserve((text.size() / 4) * 3);
    uint32_t acc = 0;
    int bits = 0;
    for (char c : text) {
        if (c == '=' || c == '\r' || c == '\n' || c == ' ' || c == '\t') continue;
        int d = DecodeChar(c);
        if (d < 0) return false;
        acc = (acc << 6) | static_cast<uint32_t>(d);
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            out.push_back(static_cast<uint8_t>((acc >> bits) & 0xFF));
        }
    }
    return true;
}

inline std::string EncodeU32(const std::vector<uint32_t>& values) {
    std::vector<uint8_t> bytes;
    bytes.reserve(values.size() * 4);
    for (uint32_t v : values) {
        bytes.push_back(static_cast<uint8_t>(v & 0xFF));
        bytes.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
        bytes.push_back(static_cast<uint8_t>((v >> 16) & 0xFF));
        bytes.push_back(static_cast<uint8_t>((v >> 24) & 0xFF));
    }
    return EncodeBytes(bytes.data(), bytes.size());
}

inline bool DecodeU32(const std::string& text, std::vector<uint32_t>& out, size_t maxCount = 200) {
    std::vector<uint8_t> bytes;
    if (!DecodeBytes(text, bytes)) return false;
    if (bytes.size() % 4 != 0) return false;
    size_t n = bytes.size() / 4;
    if (n > maxCount) n = maxCount;
    out.clear();
    out.reserve(n);
    for (size_t i = 0; i < n; ++i) {
        size_t o = i * 4;
        uint32_t v = static_cast<uint32_t>(bytes[o]) |
                     (static_cast<uint32_t>(bytes[o + 1]) << 8) |
                     (static_cast<uint32_t>(bytes[o + 2]) << 16) |
                     (static_cast<uint32_t>(bytes[o + 3]) << 24);
        out.push_back(v);
    }
    return true;
}

inline std::string EncodeU64Pairs(const std::vector<uint64_t>& values) {
    std::vector<uint8_t> bytes;
    bytes.reserve(values.size() * 8);
    for (uint64_t v : values) {
        for (int i = 0; i < 8; ++i) bytes.push_back(static_cast<uint8_t>((v >> (8 * i)) & 0xFF));
    }
    return EncodeBytes(bytes.data(), bytes.size());
}

inline bool DecodeU64Pairs(const std::string& text, std::vector<uint64_t>& out, size_t maxCount = 64) {
    std::vector<uint8_t> bytes;
    if (!DecodeBytes(text, bytes)) return false;
    if (bytes.size() % 8 != 0) return false;
    size_t n = bytes.size() / 8;
    if (n > maxCount) n = maxCount;
    out.clear();
    out.reserve(n);
    for (size_t i = 0; i < n; ++i) {
        uint64_t v = 0;
        for (int b = 0; b < 8; ++b) {
            v |= static_cast<uint64_t>(bytes[i * 8 + b]) << (8 * b);
        }
        out.push_back(v);
    }
    return true;
}

}  // namespace scarlett::syncb64
