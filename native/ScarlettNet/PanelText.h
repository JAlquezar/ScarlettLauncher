// SPDX-License-Identifier: Apache-2.0
// The little JSON that the panel of the game needs: its page reads what is written here, and the launcher answers with it.
#pragma once

#include <cstdint>
#include <cstdio>
#include <map>
#include <string>

namespace scarlett::panel {

using Values = std::map<std::string, std::string>;

/// Between quotes. What is not UTF-8 would spoil the whole message, so it becomes a question mark.
inline std::string Quote(const std::string& s) {
    std::string out = "\"";
    for (size_t i = 0; i < s.size();) {
        const uint8_t c = uint8_t(s[i]);
        if (c < 0x80) {
            if (c == '"' || c == '\\') { out += '\\'; out += char(c); }
            else if (c < 0x20 || c == 0x7F) { char code[8]; std::snprintf(code, sizeof(code), "\\u%04x", c); out += code; }
            else out += char(c);
            ++i;
            continue;
        }
        const size_t n = c >= 0xC2 && c < 0xE0 ? 2 : c >= 0xE0 && c < 0xF0 ? 3 : c >= 0xF0 && c < 0xF5 ? 4 : 0;
        bool good = n != 0 && i + n <= s.size();
        for (size_t k = 1; good && k < n; ++k) good = (uint8_t(s[i + k]) & 0xC0) == 0x80;
        if (good) { out.append(s, i, n); i += n; } else { out += '?'; ++i; }
    }
    return out + "\"";
}

inline std::string Object(const Values& values) {
    std::string out = "{";
    for (const auto& kv : values) out += (out.size() > 1 ? "," : "") + Quote(kv.first) + ":" + Quote(kv.second);
    return out + "}";
}

/// From a quote to the one that closes it. What is beyond Latin letters is not in the values that are read here.
inline bool ReadText(const std::string& json, size_t& at, std::string& out) {
    out.clear();
    if (at >= json.size() || json[at] != '"') return false;
    for (++at; at < json.size(); ++at) {
        char c = json[at];
        if (c == '"') { ++at; return true; }
        if (c != '\\') { out += c; continue; }
        if (++at >= json.size()) return false;
        c = json[at];
        if (c == 'u') {
            if (at + 4 >= json.size()) return false;
            const unsigned long code = std::strtoul(json.substr(at + 1, 4).c_str(), nullptr, 16);
            out += code < 0x80 ? char(code) : '?';
            at += 4;
        } else out += c == 'n' ? '\n' : c == 't' ? '\t' : c == 'r' ? '\r' : c;
    }
    return false;
}

/// The texts of an object, or of a list with the same text on both sides. Inside of a text a quote has a bar before it, so nobody
/// can write a name that looks like this.
inline Values ReadValues(const std::string& json, const std::string& name) {
    Values out;
    const std::string head = "\"" + name + "\":";
    size_t at = json.find(head);
    if (at == std::string::npos) return out;
    at += head.size();
    if (at >= json.size() || (json[at] != '{' && json[at] != '[')) return out;
    const bool pairs = json[at] == '{';
    std::string key, value;
    while (++at < json.size() && json[at] == '"') {
        if (!ReadText(json, at, key)) break;
        value = key;
        if (pairs && (at >= json.size() || json[at] != ':' || !ReadText(json, ++at, value))) break;
        out[key] = value;
        if (at >= json.size() || json[at] != ',') break;
    }
    return out;
}

inline std::string ReadOne(const std::string& json, const std::string& name) {
    const std::string head = "\"" + name + "\":";
    size_t at = json.find(head);
    std::string out;
    if (at == std::string::npos) return out;
    at = json.find_first_not_of(' ', at + head.size());
    if (at < json.size() && json[at] == '"') { ReadText(json, at, out); return out; }
    while (at < json.size() && json[at] != ',' && json[at] != '}' && uint8_t(json[at]) > 32) out += json[at++];
    return out;
}

}  // namespace scarlett::panel
