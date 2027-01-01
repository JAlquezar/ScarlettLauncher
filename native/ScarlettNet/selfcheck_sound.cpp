// SPDX-License-Identifier: Apache-2.0
// The sounds of the resources: what is a sound and what is not, files made to do harm, and how they are heard from each place. No game.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include "SoundMix.h"
#include "SoundShelf.h"

#include <cstdio>
#include <random>
#include <string>
#include <vector>

using namespace scarlett::sound;
using Bytes = std::vector<uint8_t>;

static int g_failed = 0;
static void Check(bool ok, const std::string& what) { std::printf("%s %s\n", ok ? "OK  " : "FAIL", what.c_str()); if (!ok) ++g_failed; }

static void Put(Bytes& b, uint64_t v, int n) { for (int i = 0; i < n; ++i) b.push_back(uint8_t(v >> (8 * i))); }
static void Word(Bytes& b, const char* w) { while (*w) b.push_back(uint8_t(*w++)); }

static Bytes Wav(int rate, int channels, const std::vector<int16_t>& s, int bits = 16, int kind = 1) {
    Bytes b;
    Word(b, "RIFF"); Put(b, 36 + s.size() * 2, 4); Word(b, "WAVE");
    Word(b, "LIST"); Put(b, 3, 4); Word(b, "abc"); Put(b, 0, 1);  // something else, of an odd size
    Word(b, "fmt "); Put(b, 16, 4); Put(b, kind, 2); Put(b, channels, 2); Put(b, rate, 4); Put(b, rate * channels * 2, 4); Put(b, channels * 2, 2); Put(b, bits, 2);
    Word(b, "data"); Put(b, s.size() * 2, 4);
    for (int16_t v : s) Put(b, uint16_t(v), 2);
    return b;
}
static std::vector<int16_t> Flat(size_t n, int16_t v) { return std::vector<int16_t>(n, v); }

/// Packets in pages, as a program of sound writes them. `cut` is how many pieces go in each page.
static Bytes OggOf(const std::vector<Bytes>& packets, uint64_t last, size_t cut = 255, uint32_t stream = 7) {
    Bytes b;
    std::vector<std::pair<Bytes, bool>> pieces;  // of 255 or less, and whether it goes on from the one before
    for (const Bytes& p : packets) {
        size_t at = 0;
        do { const size_t n = (std::min)(size_t(255), p.size() - at); pieces.push_back({Bytes(p.begin() + ptrdiff_t(at), p.begin() + ptrdiff_t(at + n)), at > 0}); at += n; if (n < 255) break; if (at == p.size()) { pieces.push_back({{}, true}); break; } } while (true);
    }
    uint32_t page = 0;
    for (size_t i = 0; i < pieces.size(); ++page) {
        const size_t n = (std::min)(cut, pieces.size() - i);
        const bool end = i + n == pieces.size();
        Word(b, "OggS"); b.push_back(0); b.push_back(uint8_t((pieces[i].second ? 1 : 0) | (page == 0 ? 2 : 0) | (end ? 4 : 0)));
        Put(b, end ? last : 0, 8); Put(b, stream, 4); Put(b, page, 4); Put(b, 0, 4); b.push_back(uint8_t(n));
        for (size_t k = 0; k < n; ++k) b.push_back(uint8_t(pieces[i + k].first.size()));
        for (size_t k = 0; k < n; ++k) b.insert(b.end(), pieces[i + k].first.begin(), pieces[i + k].first.end());
        i += n;
    }
    return b;
}
static Bytes Head(int channels, int skip, int gain = 0) { Bytes h; Word(h, "OpusHead"); h.push_back(1); h.push_back(uint8_t(channels)); Put(h, uint64_t(skip), 2); Put(h, 48000, 4); Put(h, uint16_t(gain), 2); h.push_back(0); return h; }
static Bytes Tags(size_t n = 20) { Bytes t; Word(t, "OpusTags"); t.resize(8 + n, 'x'); return t; }
/// A packet of 20 ms whose sound, for the invented decoder, is one level.
static Bytes Level(uint8_t v, size_t size = 40) { Bytes p(size, 0); p[0] = 0xF8; p[1] = v; return p; }

static int g_open = 0;
static void* FakeCreate(int32_t, int32_t channels) { ++g_open; return new int32_t(channels); }
static void FakeDestroy(void* d) { --g_open; delete static_cast<int32_t*>(d); }
static int32_t FakeDecode(void* d, const uint8_t* p, int32_t n, int16_t* out, int32_t, int32_t) {
    if (n < 2 || p[1] == 255) return -4;
    const int ch = *static_cast<int32_t*>(d);
    for (int i = 0; i < 960 * ch; ++i) out[i] = int16_t(p[1] * 100);
    return 960;
}
static const Opener kFake{FakeCreate, FakeDestroy, FakeDecode};

static std::string Why(const Bytes& f) { Clip c; return Read(f, c); }
static std::shared_ptr<const Clip> Of(const Bytes& f) { auto c = std::make_shared<Clip>(); const std::string why = Read(f, *c); if (!why.empty()) std::printf("  | %s\n", why.c_str()); return c; }

struct Ears { double l = 0, r = 0; bool any = false; };
/// How loud each ear is in the last of so many pieces of ten milliseconds.
static Ears Hear(Mix& m, int pieces = 12) {
    Ears e;
    for (int k = 0; k < pieces; ++k) {
        int32_t l[480]{}, r[480]{};
        e = {};
        e.any = m.Pull(l, r, 480);
        for (int i = 0; i < 480; ++i) { e.l = (std::max)(e.l, std::fabs(double(l[i]))); e.r = (std::max)(e.r, std::fabs(double(r[i]))); }
    }
    return e;
}

static void Files() {
    Clip c;
    Check(Read(Wav(24000, 2, Flat(48000, 5)), c).empty() && !c.opus && c.channels == 2 && c.frames == 24000 && std::fabs(c.Seconds() - 1) < 1e-9, "a WAV, with something else before its sound");
    Bytes live = Wav(8000, 1, Flat(800, 1));
    for (int i = 0; i < 4; ++i) live[live.size() - 1600 - 4 + size_t(i)] = 0xFF;
    Check(Read(live, c).empty() && c.frames == 800, "one that says more than it has is heard until its end");
    Check(Why(Wav(44100, 1, Flat(100, 1), 24)).find("16 bits") != std::string::npos && Why(Wav(44100, 3, Flat(99, 1))).find("channels") != std::string::npos && Why(Wav(96000, 1, Flat(9, 1))).find("rate") != std::string::npos && Why(Wav(8000, 1, {})) == "it is empty", "what a WAV may not be, in plain words");

    std::vector<Bytes> song{Head(2, 312, -256), Tags(70000)};
    for (int i = 0; i < 50; ++i) song.push_back(Level(uint8_t(i), i % 2 ? 300 : 510));
    const Bytes whole = OggOf(song, 312 + 47000, 17);
    Check(Read(whole, c).empty() && c.opus && c.channels == 2 && c.packets.size() == 50 && c.frames == 47000 && std::fabs(c.gain - 0.891f) < 0.001f, "an Opus in many pages, with a cover, cut where its end says");
    Check(c.packets[2].size == 510 && c.data[c.packets[3].at + 1] == 3, "its packets are whole, also the ones that take two pages");
    Bytes vorbis; vorbis.push_back(1); Word(vorbis, "vorbis"); vorbis.resize(30);
    Check(Why(OggOf({vorbis}, 0)).find("it is Vorbis, and only Opus is heard. Make it again with ffmpeg") == 0, "a Vorbis says how to change it");
    Check(Why({'I', 'D', '3', 4, 0, 0, 0, 0, 0, 0, 0, 0, 0}).find("neither a WAV nor an Opus") != std::string::npos && Why({}).find("neither") != std::string::npos, "and a mp3 too");
    Bytes cut = whole; cut.resize(whole.size() - 6000);
    Check(Read(cut, c).empty() && c.frames > 0 && c.packets.size() < 50, "one that is cut is heard until there");
    Check(Why(Bytes(kMostFileBytes + 1, 0)).find("bigger than 8 MB") != std::string::npos, "too big");
    // Very little in the file, very long to hear.
    std::vector<Bytes> longer{Head(1, 0), Tags()};
    for (int i = 0; i < 8000; ++i) longer.push_back({0x1B, 2});
    Check(Why(OggOf(longer, 0)).find("longer than 15 minutes") != std::string::npos, "too long, although it takes little");
    Check(Why(OggOf({Head(1, 0), Tags(), {0x1B, 63}}, 0)) == "one of its packets is broken" && Why(OggOf({Head(1, 0), Tags(), Bytes(62000, 0xF8)}, 0)) == "one of its packets is broken", "packets that cannot be");
    Check(Why(OggOf({Head(6, 0), Tags(), Level(1)}, 0)).find("channels") != std::string::npos, "six channels");
    Bytes two = OggOf({Head(1, 0), Tags(), Level(9)}, 960);
    const Bytes other = OggOf({Head(1, 0), Tags(), Level(8)}, 960, 255, 99);
    two.erase(two.begin() + 5); two.insert(two.begin() + 5, 2);  // its only page does not say that it ends
    two.insert(two.end(), other.begin(), other.end());
    Check(Read(two, c).empty() && c.packets.size() == 1, "of two songs in one file, the first");
}

static void Harm(const Opener& real) {
    std::mt19937 rng(11);
    std::vector<Bytes> song{Head(2, 312), Tags(300)};
    for (int i = 0; i < 30; ++i) { Bytes p(60 + rng() % 200); for (uint8_t& b : p) b = uint8_t(rng()); p[0] = uint8_t(0xF8 | (rng() & 4)); song.push_back(p); }
    const Bytes seeds[2] = {OggOf(song, 28000, 9), Wav(22050, 2, Flat(4000, 900))};
    int good = 0, most = 0;
    for (int turn = 0; turn < 30000; ++turn) {
        Bytes f = seeds[turn & 1];
        for (int n = 1 + int(rng() % 12); n > 0; --n) { const size_t near_ = rng() % 3 == 0 ? f.size() : (std::min)(f.size(), size_t(400)); f[rng() % near_] = rng() % 4 == 0 ? uint8_t(255) : uint8_t(rng()); }
        if (rng() % 5 == 0) f.resize(rng() % f.size());
        auto c = std::make_shared<Clip>();
        if (!Read(f, *c).empty()) continue;
        ++good;
        most = (std::max)(most, int(c->Bytes() / 1024));
        for (const Packet& p : c->packets) if (size_t(p.at) + p.size > c->data.size() || p.frames > kMostPacketFrames) { Check(false, "a packet out of its file"); return; }
        if (turn % 16 > 1) continue;
        Reel reel(c, double(rng() % 100) / 50, rng() % 2 == 0);
        float out[960];
        for (int k = 0; k < 120; ++k) { if (rng() % 9 == 0) reel.Skip(480); if (rng() % 17 == 0) reel.Seek(double(rng() % 200) / 100); reel.Pull(turn % 32 > 15 && real.There() ? real : kFake, out, 480); }
    }
    Check(good > 1000 && most < 200, "30000 files made to do harm: none gets out, and " + std::to_string(good) + " were still a sound");
    Check(g_open == 0, "no decoder is left open");
}

static void Places() {
    const auto hum = Of(Wav(48000, 1, Flat(48000 * 3, 10000)));
    Mix m;
    m.Listen({0, 0, 0}, 0);
    How how;
    Check(m.Start(1, 1, hum, how, 0), "a sound without a place");
    Ears e = Hear(m);
    Check(std::fabs(e.l - 10000) < 2 && std::fabs(e.r - 10000) < 2, "is as loud as it is, in both ears");
    m.Choose(0.5f);
    Check(std::fabs(Hear(m).l - 5000) < 2, "the player lowers it");
    m.Choose(0);
    Check(!Hear(m).any, "down to nothing");
    m.Choose(1);
    m.Stop(1, 30);
    Hear(m, 6);
    Mix::State s;
    Check(!m.Now(1, s) && m.Count().sounds == 0, "it stops");

    how.placed = true; how.metres = 20; how.at = {10, 0, 0};
    m.Start(2, 1, hum, how, 0);
    e = Hear(m);
    Check(e.r > 1000 && e.r < 5000 && e.l < e.r * 0.5, "from the right, and softer for being far");
    m.Listen({0, 0, 0}, 3.14159265f);
    const Ears turned = Hear(m);
    Check(turned.l > 1000 && turned.r < turned.l * 0.5, "the player turns around, and it is on the left");
    m.Listen({-9, 0, 0}, 0);
    const double edge = Hear(m).r;
    m.Listen({8, 0, 0}, 0);
    Check(edge < 100 && Hear(m).r > 9000, "it grows when they come near");
    m.Listen({-20, 0, 0}, 0);
    Check(!Hear(m).any && m.Now(2, s) && !s.heard && s.seconds > 0.5, "too far it is not heard, and goes on");
    m.Listen({NAN, 0, 0}, 0);
    Check(!Hear(m).any, "a place that is not one is silence");
    m.Listen({8, 0, 0}, 0);
    how.paused = true; m.Change(2, how); Hear(m);
    m.Now(2, s); const double stood = s.seconds; Hear(m); m.Now(2, s);
    Check(s.paused && s.seconds == stood && !Hear(m).any, "paused it waits");
    how.paused = false; m.Change(2, how);
    Check(Hear(m).any, "and goes on");
    for (int k = 0; k < 320; ++k) Hear(m, 1);
    Check(!m.Now(2, s), "at its end it goes by itself");
    how.loop = true; m.Start(3, 1, hum, how, 7.5); m.Now(3, s);
    Check(std::fabs(s.seconds - 1.5) < 0.01, "one that turns, from where the others hear it");
    for (int k = 0; k < 320; ++k) Hear(m, 1);
    Check(m.Now(3, s), "and does not end");
    m.Forget(1); Hear(m);
    Check(m.Count().sounds == 0, "with its resource it goes");
}

static void Many() {
    const auto loud = Of(Wav(48000, 2, Flat(48000 * 8, 32000)));
    Mix m;
    How how; how.fadeMs = 0;
    size_t in = 0;
    for (int64_t i = 0; i < 100; ++i) in += m.Start(i, uint32_t(i % 2), loud, how, 0) ? 1 : 0;
    Check(in == kMostSounds, "no more than 64, and 32 of each resource");
    const Ears e = Hear(m, 3);
    Check(m.Count().heard == kMostAtOnce && e.l <= 24576 && e.l > 16384, "eight at once, and all of them together leave room for the voice: " + std::to_string(int(e.l)));
    m.Clear();

    // The place of a sound that comes and goes is the same as if it had always been heard.
    std::vector<Bytes> song{Head(1, 312), Tags()};
    for (int i = 0; i < 200; ++i) song.push_back(Level(uint8_t(i + 1 == 90 ? 255 : i + 1)));
    const auto steps = Of(OggOf(song, 0));
    m.Use(kFake);
    how.placed = true; how.metres = 10; how.at = {0, 0, 0};
    m.Start(1, 1, steps, how, 0);
    m.Listen({0, 0, 0}, 0);
    Hear(m, 50);
    m.Listen({500, 0, 0}, 0);
    Hear(m, 50);
    m.Listen({0, 0, 0}, 0);
    const double back = Hear(m, 20).l;
    Mix::State s; m.Now(1, s);
    Check(std::fabs(back - (std::floor((s.seconds * 48000 + 312) / 960) + 1) * 100) <= 100, "an Opus is heard in its place after being far: " + std::to_string(int(back)));
    Hear(m, 58);
    Check(!m.Count().heard || Hear(m, 1).l < 1, "a broken packet is a silence, and not a noise");
    Check(Hear(m, 10).l > 5000, "and the next ones sound");
    m.Use({});
    Check(Hear(m, 4).l == 0, "without the library nothing falls");
    m.Clear();
    Check(g_open == 0, "nothing is left open");
}

/// With the real codec: a tone that goes and comes back.
static Opener Real() {
    wchar_t folder[MAX_PATH]{};
    if (!GetEnvironmentVariableW(L"SCARLETT_PLUGINS", folder, MAX_PATH)) return {};
    const HMODULE dll = LoadLibraryW((std::wstring(folder) + L"\\scarlett_opus.dll").c_str());
    if (!dll) { std::printf("--   scarlett_opus.dll is not there: the real codec is not checked\n"); return {}; }
    const auto make = reinterpret_cast<void* (*)(int32_t, int32_t, int32_t)>(GetProcAddress(dll, "scarlett_opus_encoder_create"));
    const auto end = reinterpret_cast<void (*)(void*)>(GetProcAddress(dll, "scarlett_opus_encoder_destroy"));
    const auto encode = reinterpret_cast<int32_t (*)(void*, const int16_t*, int32_t, uint8_t*, int32_t)>(GetProcAddress(dll, "scarlett_opus_encode"));
    Opener o;
    o.create = reinterpret_cast<decltype(o.create)>(GetProcAddress(dll, "scarlett_opus_decoder_create"));
    o.destroy = reinterpret_cast<decltype(o.destroy)>(GetProcAddress(dll, "scarlett_opus_decoder_destroy"));
    o.decode = reinterpret_cast<decltype(o.decode)>(GetProcAddress(dll, "scarlett_opus_decode"));
    void* const e = make(48000, 1, 64000);
    std::vector<Bytes> song{Head(1, 312), Tags()};
    for (int i = 0; i < 100; ++i) {
        int16_t pcm[960]; uint8_t packed[1500];
        for (int k = 0; k < 960; ++k) pcm[k] = int16_t(8000 * std::sin((i * 960 + k) * 6.283185307 * 440 / 48000));
        const int n = encode(e, pcm, 960, packed, sizeof(packed));
        song.push_back(Bytes(packed, packed + (n > 0 ? n : 0)));
    }
    end(e);
    Mix m; m.Use(o);
    How how; how.loop = true;
    m.Start(1, 1, Of(OggOf(song, 0)), how, 0);
    double power = 0; int crossed = 0; int32_t before = 0;
    for (int k = 0; k < 100; ++k) {
        int32_t l[480]{}, r[480]{};
        m.Pull(l, r, 480);
        if (k >= 20) for (int i = 0; i < 480; ++i) { power += double(l[i]) * l[i]; crossed += before < 0 && l[i] >= 0; before = l[i]; }
    }
    const double loud = std::sqrt(power / (80 * 480));
    Check(loud > 4500 && loud < 6500 && std::abs(crossed - 352) < 12, "the real codec: the tone is the same, " + std::to_string(int(loud)) + " and " + std::to_string(crossed) + " turns");
    return o;
}

static void Shelves() {
    Shelf shelf;
    std::atomic<int> opened{0};
    shelf.Use([&](const std::string& sha, uint64_t, Bytes& out) { ++opened; if (sha == "none") return false; out = sha == "bad" ? Bytes{'I', 'D', '3'} : Wav(48000, 2, Flat(3u << 20, 1)); return true; });
    std::vector<Shelf::Ready> got;
    const auto wait = [&](size_t n) { for (int i = 0; i < 2000 && got.size() < n; ++i) { for (auto& r : shelf.Take()) got.push_back(r); Sleep(2); } return got.size() >= n; };
    shelf.Want(1, "a", 100); shelf.Want(2, "a", 100); shelf.Want(3, "none", 100); shelf.Want(4, "bad", 100); shelf.Want(5, "big", 9u << 20);
    Check(wait(5) && got[0].clip && got[0].clip == got[1].clip && opened == 3, "the same file is open only once");
    Check(got[2].why == "it is not in this computer yet" && got[3].why.find("neither") != std::string::npos && got[4].why.find("bigger") != std::string::npos, "and what is wrong is told");
    std::vector<Shelf::Ready> held;
    held.swap(got);
    for (int i = 0; i < 12; ++i) shelf.Want(10 + i, "s" + std::to_string(i), 100);
    Check(wait(12) && std::count_if(got.begin(), got.end(), [](const auto& r) { return r.why.find("too many big sounds") != std::string::npos; }) == 3, "what is sounding has a limit of memory");
    got.clear(); held.clear();
    shelf.Want(40, "more", 100);
    Check(wait(1) && got[0].clip, "what nobody hears gives its place");
}

int main() {
    Files();
    const Opener real = Real();
    Harm(real);
    Places();
    Many();
    Shelves();
    std::printf(g_failed ? "%d FAILED\n" : "ALL OK\n", g_failed);
    return g_failed ? 1 : 0;
}
