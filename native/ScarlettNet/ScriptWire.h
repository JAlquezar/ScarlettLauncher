// SPDX-License-Identifier: Apache-2.0
// Messages of the script channel. The same bytes as Snet2ScriptWire.cs in ScarlettServer; both sides share test vectors.
#pragma once

#include "MsgPack.h"

#include <algorithm>
#include <optional>

namespace scarlett::script {

using mp::Bytes;

constexpr uint8_t kTagHello = 0x21, kTagPart = 0x22, kTagLoadScreen = 0x2B;
constexpr uint8_t kWireVersion = 1;
constexpr size_t kPartBytes = 1000, kDigestBytes = 32;
constexpr size_t kMaxMessageBytes = (1 << 20) + (4 << 10);  // the 1 MB of an event of the server and what goes around it

inline bool IsScriptTag(uint8_t tag) { return tag == kTagHello || tag == kTagPart || tag == kTagLoadScreen; }

/// Offer of the server to run client scripts, and the answer of the client.
struct Hello { bool on = false; uint32_t generation = 0; uint16_t player = 0; uint8_t version = kWireVersion; };

inline Bytes EncodeHello(const Hello& h) {
    Bytes b{h.version, uint8_t(h.on ? 1 : 0)};
    for (int i = 0; i < 4; ++i) b.push_back(uint8_t(h.generation >> (8 * i)));
    for (int i = 0; i < 2; ++i) b.push_back(uint8_t(h.player >> (8 * i)));
    return b;
}

inline bool DecodeHello(const Bytes& b, Hello& h) {
    if (b.size() < 8 || b[0] == 0) return false;
    h.version = b[0];
    h.on = b[1] == 1;
    h.generation = uint32_t(b[2]) | uint32_t(b[3]) << 8 | uint32_t(b[4]) << 16 | uint32_t(b[5]) << 24;
    h.player = uint16_t(b[6] | b[7] << 8);
    return true;
}

/// The loading screen of the server. It arrives as soon as the player connects, cut in the same parts as the messages.
struct LoadScreen {
    std::string resource, facts;  // facts: a JSON object with what its page may show
    Bytes digest;                 // the package of the resource
    bool manual = false, cursor = false;
};

inline Bytes EncodeLoadScreen(const LoadScreen& s) {
    Bytes b{1, uint8_t((s.manual ? 1 : 0) | (s.cursor ? 2 : 0))};
    b.insert(b.end(), s.digest.begin(), s.digest.end());
    b.push_back(uint8_t(s.resource.size()));
    b.insert(b.end(), s.resource.begin(), s.resource.end());
    b.insert(b.end(), s.facts.begin(), s.facts.end());
    return b;
}

inline bool DecodeLoadScreen(const Bytes& b, LoadScreen& s) {
    constexpr size_t head = 3 + kDigestBytes;
    if (b.size() < head || b[0] == 0 || b[head - 1] == 0 || b.size() < head + b[head - 1]) return false;
    const auto name = b.begin() + head, facts = name + b[head - 1];
    s.manual = (b[1] & 1) != 0;
    s.cursor = (b[1] & 2) != 0;
    s.digest.assign(b.begin() + 2, b.begin() + 2 + kDigestBytes);
    s.resource.assign(name, facts);
    s.facts.assign(facts, b.end());
    return true;
}

enum class MessageKind : uint8_t {
    Begin = 0,  // first message of each side: what came before it belongs to another generation
    ResourceStart = 1, ResourceStop = 2, Event = 3, BagSet = 4, BagDrop = 5, Convar = 6, PlayerIn = 7, PlayerOut = 8,
    ClientEvent = 33, ClientBagSet = 34, ClientCommand = 35, ResourceReport = 36,
};

/// Each kind uses only some of the fields.
struct Message {
    MessageKind kind = MessageKind::Begin;
    std::string name, key, text;
    uint32_t number = 0;
    Bytes data;  // MessagePack, or the digest of a package
};

namespace detail {
/// Shorter if needed, without breaking a letter of several bytes.
inline std::string Cut(const std::string& s, size_t max) {
    if (s.size() <= max) return s;
    size_t n = max;
    while (n > 0 && (uint8_t(s[n]) & 0xC0) == 0x80) --n;
    return s.substr(0, n);
}

struct Cursor {
    const Bytes& d;
    size_t at = 1;
    bool failed = false;

    const uint8_t* Take(size_t n) {
        if (failed || n > d.size() - at) { failed = true; return nullptr; }
        const uint8_t* p = d.data() + at;
        at += n;
        return p;
    }
    uint32_t Number(int bytes) {
        const uint8_t* p = Take(size_t(bytes));
        uint32_t v = 0;
        for (int i = 0; p && i < bytes; ++i) v |= uint32_t(p[i]) << (8 * i);
        return v;
    }
    std::string Text(int lengthBytes) {
        const size_t n = Number(lengthBytes);
        const uint8_t* p = Take(n);
        return p ? std::string(reinterpret_cast<const char*>(p), n) : std::string();
    }
    Bytes Rest(size_t n) { const uint8_t* p = Take(n); return p ? Bytes(p, p + n) : Bytes(); }
    Bytes Rest() { return failed ? Bytes() : Rest(d.size() - at); }
};
}  // namespace detail

inline Bytes Encode(const Message& m) {
    Bytes o{uint8_t(m.kind)};
    const auto number = [&](int bytes) { for (int i = 0; i < bytes; ++i) o.push_back(uint8_t(m.number >> (8 * i))); };
    const auto text = [&](const std::string& s, int lengthBytes) {
        const std::string u = detail::Cut(s, lengthBytes == 1 ? 0xFF : 0xFFFF);
        for (int i = 0; i < lengthBytes; ++i) o.push_back(uint8_t(u.size() >> (8 * i)));
        o.insert(o.end(), u.begin(), u.end());
    };
    const auto data = [&] { o.insert(o.end(), m.data.begin(), m.data.end()); };
    switch (m.kind) {
        case MessageKind::Begin: number(4); break;
        case MessageKind::ResourceStart: case MessageKind::Event: case MessageKind::ClientEvent: text(m.name, 1); data(); break;
        case MessageKind::ResourceStop: case MessageKind::BagDrop: text(m.name, 1); break;
        case MessageKind::BagSet: case MessageKind::ClientBagSet: text(m.name, 1); text(m.key, 1); data(); break;
        case MessageKind::Convar: text(m.name, 1); text(m.text, 2); break;
        case MessageKind::PlayerIn: number(2); text(m.key, 1); text(m.name, 1); break;
        case MessageKind::PlayerOut: number(2); break;
        case MessageKind::ClientCommand: text(m.text, 2); break;
        case MessageKind::ResourceReport: text(m.name, 1); number(1); text(m.text, 1); break;
    }
    return o;
}

inline bool Decode(const Bytes& b, Message& m) {
    m = Message{};
    if (b.empty()) return false;
    detail::Cursor r{b};
    m.kind = static_cast<MessageKind>(b[0]);
    switch (m.kind) {
        case MessageKind::Begin: m.number = r.Number(4); break;
        case MessageKind::ResourceStart: m.name = r.Text(1); m.data = r.Rest(kDigestBytes); break;
        case MessageKind::Event: case MessageKind::ClientEvent: m.name = r.Text(1); m.data = r.Rest(); break;
        case MessageKind::ResourceStop: case MessageKind::BagDrop: m.name = r.Text(1); break;
        case MessageKind::BagSet: case MessageKind::ClientBagSet: m.name = r.Text(1); m.key = r.Text(1); m.data = r.Rest(); break;
        case MessageKind::Convar: m.name = r.Text(1); m.text = r.Text(2); break;
        case MessageKind::PlayerIn: m.number = r.Number(2); m.key = r.Text(1); m.name = r.Text(1); break;
        case MessageKind::PlayerOut: m.number = r.Number(2); break;
        case MessageKind::ClientCommand: m.text = r.Text(2); break;
        case MessageKind::ResourceReport: m.name = r.Text(1); m.number = r.Number(1); m.text = r.Text(1); break;
        default: return false;
    }
    return !r.failed;
}

/// The parts of a message, for lane 1, which delivers them in the same order.
inline std::vector<Bytes> Split(const Bytes& message) {
    std::vector<Bytes> parts;
    size_t at = 0;
    do {
        const size_t n = (std::min)(kPartBytes, message.size() - at);
        Bytes part{uint8_t((at == 0 ? 1 : 0) | (at + n >= message.size() ? 2 : 0))};
        part.insert(part.end(), message.begin() + ptrdiff_t(at), message.begin() + ptrdiff_t(at + n));
        parts.push_back(std::move(part));
        at += n;
    } while (at < message.size());
    return parts;
}

/// Puts the parts together. One without its beginning, or a message over the limit, is thrown away whole.
class Assembler {
public:
    explicit Assembler(size_t maxBytes = kMaxMessageBytes) : max_(maxBytes) {}

    std::optional<Bytes> Add(const Bytes& part) {
        if (part.empty()) return std::nullopt;
        if (part[0] & 1) { held_.clear(); open_ = true; }
        if (!open_) return std::nullopt;
        if (held_.size() + part.size() - 1 > max_) { held_.clear(); open_ = false; return std::nullopt; }
        held_.insert(held_.end(), part.begin() + 1, part.end());
        if (!(part[0] & 2)) return std::nullopt;
        open_ = false;
        return std::exchange(held_, Bytes());
    }
    void Reset() { held_.clear(); open_ = false; }

private:
    Bytes held_;
    size_t max_;
    bool open_ = false;
};

}  // namespace scarlett::script
