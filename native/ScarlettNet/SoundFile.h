// SPDX-License-Identifier: Apache-2.0
// A sound that a resource brings: a WAV of 16 bits or an Opus in its .ogg, and nothing else. Everything in the file is somebody else's, so
// each number is looked at before it is used, and there is a limit for all of them. The server has the same rules in SoundFile.cs, and it
// says the same about the same files.
//
// Nothing is decoded here: an Opus stays packed, and the mix opens it while it sounds. That way a song of five minutes takes what its file takes.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

namespace scarlett::sound {

constexpr size_t kMostFileBytes = 8u << 20;
constexpr uint32_t kMostSeconds = 15 * 60;
constexpr int kRate = 48000;
constexpr int kMostPacketFrames = 5760;   // 120 ms: what Opus lets in one packet
constexpr size_t kMostPacketBytes = 61440;

struct Packet { uint32_t at = 0; uint16_t size = 0, frames = 0; };

struct Clip {
    bool opus = false;
    int rate = kRate, channels = 1;
    uint32_t frames = 0;             // how many there are to hear, at its own rate
    uint32_t skip = 0;               // of Opus: the ones of the beginning that are not for hearing
    float gain = 1.0f;
    std::vector<uint8_t> data;       // the samples as they are, or the packets one after the other
    std::vector<Packet> packets;

    double Seconds() const { return rate > 0 ? double(frames) / rate : 0.0; }
    size_t Bytes() const { return data.size() + packets.size() * sizeof(Packet); }
};

namespace detail {

inline uint32_t Le(const uint8_t* p, int n) { uint32_t v = 0; for (int i = n - 1; i >= 0; --i) v = v << 8 | p[i]; return v; }
inline bool Is(const uint8_t* p, const char* word, size_t n) { return std::memcmp(p, word, n) == 0; }

constexpr const char* kHowTo = "Make it again with ffmpeg: ffmpeg -i yours.mp3 -c:a libopus -b:a 96k sound.ogg";

/// How long a packet of Opus is, in frames of 48 kHz, as its first bytes say. Zero when they make no sense.
inline int PacketFrames(const uint8_t* p, size_t n) {
    if (n == 0) return 0;
    const int config = p[0] >> 3, count = p[0] & 3;
    static constexpr int kSilk[4] = {480, 960, 1920, 2880}, kCelt[4] = {120, 240, 480, 960};
    const int one = config < 12 ? kSilk[config & 3] : config < 16 ? kSilk[config & 1] : kCelt[config & 3];
    const int many = count == 0 ? 1 : count < 3 ? 2 : n > 1 ? p[1] & 63 : 0;
    const int all = one * many;
    return all <= kMostPacketFrames ? all : 0;
}

inline std::string Wave(const std::vector<uint8_t>& f, Clip& c) {
    bool told = false;
    for (size_t at = 12; at + 8 <= f.size();) {
        const size_t room = f.size() - at - 8, says = Le(f.data() + at + 4, 4);
        const uint8_t* const body = f.data() + at + 8;
        if (Is(f.data() + at, "fmt ", 4)) {
            if (says < 16 || says > room) return "its header is cut";
            uint32_t kind = Le(body, 2);
            if (kind == 0xFFFE && says >= 26) kind = Le(body + 24, 2);
            c.channels = int(Le(body + 2, 2));
            c.rate = int(Le(body + 4, 4) & 0x7FFFFFFF);
            if (kind != 1 || Le(body + 14, 2) != 16) return "a WAV has to be PCM of 16 bits";
            if (c.channels < 1 || c.channels > 2) return "it has to have one or two channels";
            if (c.rate < 8000 || c.rate > 48000) return "its rate has to be from 8000 to 48000";
            told = true;
        } else if (Is(f.data() + at, "data", 4)) {
            if (!told) return "its header is cut";
            // Whoever writes while recording leaves a length that is not true: what there is counts.
            const size_t whole = size_t(c.channels) * 2, bytes = (std::min)(says, room) / whole * whole;
            if (bytes == 0) return "it is empty";
            c.frames = uint32_t(bytes / whole);
            if (c.frames / uint32_t(c.rate) >= kMostSeconds) return "it is longer than 15 minutes";
            c.data.assign(body, body + bytes);
            return "";
        }
        if (says > room) break;
        at += 8 + says + (says & 1);
    }
    return "it has no sound inside";
}

inline std::string Ogg(const std::vector<uint8_t>& f, Clip& c) {
    std::vector<uint8_t> packet;     // the one that is being joined: it may come in several pages
    uint32_t stream = 0;
    int number = 0;
    uint64_t frames = 0, last = 0;
    bool whole = true, open = false;
    c.opus = true;

    const auto take = [&]() -> std::string {
        const size_t n = packet.size();
        if (number == 0) {
            if (n >= 7 && Is(packet.data() + 1, "vorbis", 6)) return std::string("it is Vorbis, and only Opus is heard. ") + kHowTo;
            if (n < 19 || !Is(packet.data(), "OpusHead", 8)) return std::string("it is not Opus. ") + kHowTo;
            if ((packet[8] & 0xF0) != 0) return "it is of a version of Opus that is not known";
            c.channels = packet[9];
            if (c.channels < 1 || c.channels > 2 || packet[18] != 0) return "it has to have one or two channels";
            c.skip = Le(packet.data() + 10, 2);
            c.gain = (std::min)(4.0f, std::pow(10.0f, float(int16_t(Le(packet.data() + 16, 2))) / (20.0f * 256.0f)));
        } else if (number > 1 && n != 0) {
            const int of = PacketFrames(packet.data(), n);
            if (of == 0) return "one of its packets is broken";
            frames += uint64_t(of);
            if (frames > uint64_t(kMostSeconds) * kRate) return "it is longer than 15 minutes";
            c.packets.push_back({uint32_t(c.data.size()), uint16_t(n), uint16_t(of)});
            c.data.insert(c.data.end(), packet.begin(), packet.end());
        }
        ++number;
        packet.clear();
        return "";
    };

    for (size_t at = 0; at + 27 <= f.size();) {
        const uint8_t* const p = f.data() + at;
        if (!Is(p, "OggS", 4) || p[4] != 0) { whole = false; break; }
        const size_t pieces = p[26], head = 27 + pieces;
        if (at + head > f.size()) { whole = false; break; }
        size_t body = 0;
        for (size_t i = 0; i < pieces; ++i) body += p[27 + i];
        if (at + head + body > f.size()) { whole = false; break; }
        const uint32_t who = Le(p + 14, 4);
        if (at == 0) stream = who;
        at += head + body;
        if (who != stream) continue;  // a picture or another song inside: only the first one is heard
        if ((p[5] & 1) == 0) { packet.clear(); open = false; }
        else if (!open) { whole = false; break; }
        const uint8_t* from = p + head;
        for (size_t i = 0; i < pieces; ++i) {
            const size_t n = p[27 + i];
            if (packet.size() + n > kMostPacketBytes && number != 1) return "one of its packets is broken";
            // The second one is its title and its cover: it is not kept.
            if (number != 1) packet.insert(packet.end(), from, from + n);
            from += n;
            open = n == 255;
            if (!open) if (std::string why = take(); !why.empty()) return why;
        }
        // Where its last page says that the song ends, which may be in the middle of a packet.
        if ((p[5] & 4) != 0) { last = uint64_t(Le(p + 6, 4)) | uint64_t(Le(p + 10, 4)) << 32; break; }
    }
    if (number == 0) return "it is cut";
    if (last > 0 && last < frames) frames = last;
    if (frames <= c.skip) return whole ? "it is empty" : "it is cut";
    c.frames = uint32_t(frames - c.skip);
    c.data.shrink_to_fit();
    c.packets.shrink_to_fit();
    return "";
}

}  // namespace detail

/// @returns empty, or why it is not a sound that can be heard here, in plain words
inline std::string Read(const std::vector<uint8_t>& file, Clip& out) {
    out = Clip{};
    if (file.size() > kMostFileBytes) return "it is bigger than " + std::to_string(kMostFileBytes >> 20) + " MB";
    std::string why;
    if (file.size() >= 12 && detail::Is(file.data(), "RIFF", 4) && detail::Is(file.data() + 8, "WAVE", 4)) why = detail::Wave(file, out);
    else if (file.size() >= 4 && detail::Is(file.data(), "OggS", 4)) why = detail::Ogg(file, out);
    else why = std::string("it is neither a WAV nor an Opus. ") + detail::kHowTo;
    if (!why.empty()) out = Clip{};
    return why;
}

}  // namespace scarlett::sound
