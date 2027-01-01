// SPDX-License-Identifier: Apache-2.0
// The voice over a bad line: an invented speaker, the real codec, and packets that are lost, late or out of order. No game, no microphone.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <winsock2.h>
#include <windows.h>

#include "VoiceEngine.h"

#include <cstdio>
#include <functional>
#include <map>
#include <random>
#include <string>
#include <vector>

#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "user32.lib")

using namespace scarlett::voice;

static int g_failed = 0;
static void Check(bool ok, const std::string& what) { std::printf("%s %s\n", ok ? "OK  " : "FAIL", what.c_str()); if (!ok) ++g_failed; }
static std::string Num(double v, int d = 2) { char b[32]; std::snprintf(b, sizeof(b), "%.*f", d, v); return b; }

// Somebody talking: a throat that buzzes, a mouth that changes with each syllable, some breath, and pauses between words.
static std::vector<int16_t> Speech(double seconds, double loud, unsigned seed) {
    std::mt19937 rng(seed);
    auto R = [&](double a, double b) { return std::uniform_real_distribution<double>(a, b)(rng); };
    std::vector<int16_t> out(size_t(seconds * 48000));
    double f[3] = {500, 1500, 2500}, y1[3]{}, y2[3]{}, phase = 0, pitch = 120, env = 0, want = 0;
    bool breath = false;
    size_t until = 0;
    for (size_t i = 0; i < out.size(); ++i) {
        if (i >= until) {
            const bool pause = R(0, 1) < 0.18;
            until = i + size_t(48000 * (pause ? R(0.08, 0.3) : R(0.09, 0.24)));
            want = pause ? 0 : R(0.5, 1.0); breath = !pause && R(0, 1) < 0.25; pitch = R(95, 170);
            f[0] = R(280, 800); f[1] = R(900, 2200); f[2] = R(2300, 3200);
        }
        env += (want - env) * 0.0012;
        phase += pitch / 48000.0; if (phase >= 1) phase -= 1;
        const double in = breath ? R(-0.25, 0.25) : (phase < 0.06 ? 1.0 - phase / 0.06 : -0.064);
        double s = 0;
        for (int k = 0; k < 3; ++k) {
            const double w = 6.283185307 * f[k] / 48000, r = 1 - 3.14159 * (70 + 40 * k) / 48000;
            const double y = in * (1 - r) * 2 + 2 * r * std::cos(w) * y1[k] - r * r * y2[k];
            y2[k] = y1[k]; y1[k] = y; s += y / (k + 1);
        }
        out[i] = int16_t((std::max)(-32000.0, (std::min)(32000.0, s * env * loud)));
    }
    return out;
}
static double Rms(const std::vector<int16_t>& v, size_t from = 0, size_t n = ~size_t(0)) {
    double p = 0; size_t c = 0;
    for (size_t i = from; i < v.size() && c < n; ++i, ++c) p += double(v[i]) * v[i];
    return c ? std::sqrt(p / double(c)) : 0;
}
static std::vector<int16_t> AsLoudAs(std::vector<int16_t> v, double rms) { const double g = rms / Rms(v); for (int16_t& s : v) s = int16_t((std::max)(-32767.0, (std::min)(32767.0, s * g))); return v; }

// How much of it is understood, from 0 to 1: how the loudness of fifteen parts of the voice goes up and down, in pieces of 0.4 s, as in the
// usual measure for it (STOI, Taal and others, 2010). The piece may come a bit before or after, because the wait changes.
static std::vector<std::array<float, 15>> Bands(const std::vector<int16_t>& v) {
    constexpr int kWin = 1200, kHop = 600;
    std::vector<std::array<float, 15>> out;
    for (size_t at = 0; at + kWin <= v.size(); at += kHop) {
        std::array<float, 15> b{};
        for (int k = 0; k < 15; ++k) {
            double e = 0;
            for (int part = -1; part <= 1; ++part) {
                const double w = 6.283185307 * 150 * std::pow(2.0, (k + part / 3.0) / 3.0) / 48000, c = 2 * std::cos(w);
                double s1 = 0, s2 = 0;
                for (int i = 0; i < kWin; ++i) { const double s = v[at + size_t(i)] * (0.5 - 0.5 * std::cos(6.283185307 * i / kWin)) + c * s1 - s2; s2 = s1; s1 = s; }
                e += s1 * s1 + s2 * s2 - c * s1 * s2;
            }
            b[size_t(k)] = float(std::sqrt((std::max)(0.0, e)));
        }
        out.push_back(b);
    }
    return out;
}
static double Understood(const std::vector<int16_t>& said, const std::vector<int16_t>& heard) {
    const auto a = Bands(said), b = Bands(heard);
    constexpr int kPiece = 30, kShift = 32;
    double total = 0; int pieces = 0;
    for (int p = 0; p + kPiece <= int(a.size()); p += kPiece / 2) {
        double best = 0;
        for (int d = 0; d <= kShift; ++d) {
            if (p + d + kPiece > int(b.size())) break;
            double sum = 0;
            for (size_t k = 0; k < 15; ++k) {
                double ma = 0, mb = 0, ab = 0, aa = 0, bb = 0;
                for (int i = 0; i < kPiece; ++i) { ma += a[size_t(p + i)][k]; mb += b[size_t(p + d + i)][k]; }
                ma /= kPiece; mb /= kPiece;
                for (int i = 0; i < kPiece; ++i) { const double x = a[size_t(p + i)][k] - ma, y = b[size_t(p + d + i)][k] - mb; ab += x * y; aa += x * x; bb += y * y; }
                if (aa > 0 && bb > 0) sum += ab / std::sqrt(aa * bb);
            }
            best = (std::max)(best, sum / 15);
        }
        total += best; ++pieces;
    }
    return pieces ? total / pieces : 0;
}

struct Packet { uint32_t seq; std::vector<uint8_t> data; uint64_t at; };
static detail::OpusRuntime g_opus;

static std::vector<Packet> Send(const std::vector<int16_t>& pcm, uint32_t firstSeq = 1, uint64_t from = 1000) {
    void* enc = g_opus.encCreate(kOpusRate, 1, kOpusBitrateBps);
    std::vector<Packet> out;
    uint64_t t = from;
    for (size_t i = 0; i + kOpusFrameSamples <= pcm.size(); i += kOpusFrameSamples, t += 20) {
        uint8_t b[512];
        const int n = g_opus.encode(enc, pcm.data() + i, kOpusFrameSamples, b, sizeof(b));
        if (n > 2) out.push_back({firstSeq++, std::vector<uint8_t>(b, b + n), t});
    }
    g_opus.encDestroy(enc);
    return out;
}
struct Heard { std::vector<int16_t> pcm; VoiceFlow::Count count; int waitMs = 0, waiting = 0; };
struct Ear {
    void* dec = g_opus.decCreate(kOpusRate, 1);
    VoiceFlow flow;
    bool repairs = true, hides = true;
    explicit Ear(bool levels = false) { flow.levels = levels; }  // the measure looks at how the loudness moves
    ~Ear() { g_opus.decDestroy(dec); }
    bool Pull(int16_t* out, uint64_t now) {
        return flow.Pull(out, kOpusRenderChunk, now, [this](const std::vector<uint8_t>* p, uint8_t, bool fec, int16_t* o) {
            if ((fec && !repairs) || (!p && !hides)) return 0;
            return int(g_opus.decode(dec, p ? p->data() : nullptr, p ? int(p->size()) : 0, o, kOpusFrameSamples, fec ? 1 : 0));
        });
    }
};
/// From the first millisecond to the last one, each 10 ms, as the speakers ask for it.
static Heard Listen(Ear& ear, std::vector<Packet> line, uint64_t from, uint64_t to) {
    std::stable_sort(line.begin(), line.end(), [](const Packet& a, const Packet& b) { return a.at < b.at; });
    Heard h; size_t next = 0;
    for (uint64_t now = from; now < to; now += 10) {
        while (next < line.size() && line[next].at <= now) { ear.flow.Push(line[next].seq, 1, line[next].data, line[next].at); ++next; }
        int16_t out[kOpusRenderChunk];
        ear.Pull(out, now);
        h.pcm.insert(h.pcm.end(), out, out + kOpusRenderChunk);
    }
    h.count = ear.flow.Counts(); h.waitMs = ear.flow.WaitMs(); h.waiting = ear.flow.Waiting();
    return h;
}
static std::string Say(const VoiceFlow::Count& c) {
    return "played " + std::to_string(c.played) + ", repaired " + std::to_string(c.repaired) + ", guessed " + std::to_string(c.guessed) + ", late " + std::to_string(c.late) + ", left out " + std::to_string(c.skipped);
}
static uint64_t Silence(const std::vector<int16_t>& v, size_t from) { size_t n = 0; for (size_t i = from; i < v.size() && v[i] == 0; ++i) ++n; return n / 48; }

int main() {
    wchar_t plugins[MAX_PATH]{};
    if (GetEnvironmentVariableW(L"SCARLETT_PLUGINS", plugins, MAX_PATH) == 0) wcscpy_s(plugins, L"..\\..\\plugins");
    if (!g_opus.Load(plugins)) { std::printf("nothing to check: there is no scarlett_opus.dll\n"); return 0; }

    const std::vector<int16_t> voice = AsLoudAs(Speech(20, 9000, 7), 3000);
    const std::vector<Packet> sent = Send(voice);
    const uint64_t end = sent.back().at + 600;
    double bytes = 0; for (const Packet& p : sent) bytes += double(p.data.size());
    double best = 0;
    {   // what the codec gives by itself: nothing here can be better
        Ear e; std::vector<int16_t> out(size_t(end - 1000) * 48 + 960);
        for (const Packet& p : sent) g_opus.decode(e.dec, p.data.data(), int(p.data.size()), out.data() + (p.at - 1000) * 48, kOpusFrameSamples, 0);
        best = Understood(voice, out);
    }
    std::printf("     %zu packets, %.1f kbps, and the codec alone is understood %.2f\n", sent.size(), bytes * 8 / 20 / 1000, best);

    {   // a line without problems
        Ear e; const Heard h = Listen(e, sent, 1000, end);
        size_t first = 0; while (first < h.pcm.size() && std::abs(int(h.pcm[first])) < 20) ++first;
        Check(h.count.late == 0 && h.count.repaired == 0 && h.count.guessed <= 12 && h.count.skipped <= 1, "clean line: nothing is made up inside of a phrase (" + Say(h.count) + ")");
        Check(h.waitMs == 40, "clean line: it waits 40 ms (" + std::to_string(h.waitMs) + ")");
        const double u = Understood(voice, h.pcm);
        Check(u > best - 0.01, "clean line: it is understood (" + Num(u) + ")");
    }
    auto Bad = [&](double loss, int shake, bool pairs, unsigned seed) {
        std::mt19937 rng(seed); std::vector<Packet> out; bool lostBefore = false;
        for (Packet p : sent) {
            const double chance = pairs ? (lostBefore ? 0.5 : loss * 0.55) : loss;
            lostBefore = std::uniform_real_distribution<double>(0, 1)(rng) < chance;
            if (lostBefore) continue;
            p.at += 30 + (shake ? rng() % unsigned(shake) : 0);
            out.push_back(std::move(p));
        }
        return out;
    };
    {   // one of each ten is lost
        const auto line = Bad(0.10, 30, false, 3);
        Ear whole, bare; bare.repairs = bare.hides = false;
        const Heard h = Listen(whole, line, 1000, end), b = Listen(bare, line, 1000, end);
        const double u = Understood(voice, h.pcm), ub = Understood(voice, b.pcm);
        Check(u > best - 0.07 && u > ub + 0.04, "one of each ten lost: it is understood (" + Num(u) + "; with holes it would be " + Num(ub) + ")");
        const size_t lost = sent.size() - line.size();
        Check(h.count.repaired > lost * 3 / 4, "one of each ten lost: most are repaired with the copy of the next (" + std::to_string(lost) + " lost; " + Say(h.count) + ")");
    }
    {   // and when they are lost two or three together
        const auto line = Bad(0.10, 30, true, 5);
        Ear e; const Heard h = Listen(e, line, 1000, end);
        const double u = Understood(voice, h.pcm);
        Check(u > best - 0.09, "lost together: it is understood (" + Num(u) + "; " + std::to_string(sent.size() - line.size()) + " lost; " + Say(h.count) + ")");
    }
    {   // they come in another order
        std::vector<Packet> line = sent;
        for (size_t i = 0; i + 1 < line.size(); i += 2) { std::swap(line[i].at, line[i + 1].at); }
        Ear e; const Heard h = Listen(e, line, 1000, end);
        Check(h.count.late <= 2 && Understood(voice, h.pcm) > best - 0.01, "out of order: they sound in theirs (" + Say(h.count) + ")");
        std::vector<Packet> twice = sent; for (const Packet& p : sent) { twice.push_back(p); twice.back().at += 3; }
        Ear f; const Heard g = Listen(f, twice, 1000, end);
        Check(g.count.twice + g.count.late >= sent.size() - 5 && Understood(voice, g.pcm) > best - 0.01, "twice: each one sounds once (" + std::to_string(g.count.twice) + " again, " + std::to_string(g.count.late) + " after it sounded, " + Num(Understood(voice, g.pcm)) + ")");
    }
    {   // a wireless line: it waits more, and less again once it is calm
        std::mt19937 rng(11); std::vector<Packet> line;
        for (Packet p : sent) { if (p.at < 11000) p.at += rng() % 110; line.push_back(std::move(p)); }
        Ear e; const Heard bad = Listen(e, [&] { auto l = line; l.erase(std::remove_if(l.begin(), l.end(), [](const Packet& p) { return p.at >= 11000; }), l.end()); return l; }(), 1000, 11000);
        Check(bad.waitMs >= 100 && bad.waitMs <= 180, "irregular line: it waits as much as it needs (" + std::to_string(bad.waitMs) + " ms)");
        Check(bad.count.late < 20, "irregular line: few come too late (" + Say(bad.count) + ")");
        const Heard good = Listen(e, [&] { auto l = line; l.erase(std::remove_if(l.begin(), l.end(), [](const Packet& p) { return p.at < 11000; }), l.end()); return l; }(), 11000, end);
        Check(good.waitMs <= 60, "irregular line: once it is calm the wait goes down (" + std::to_string(good.waitMs) + " ms)");
    }
    {   // the line stops for half a second, and then everything comes together
        std::vector<Packet> line = sent;
        for (Packet& p : line) if (p.at >= 5000 && p.at < 5500) p.at = 5500;
        Ear e; std::vector<Packet> before, after;
        for (const Packet& p : line) (p.at < 9000 ? before : after).push_back(p);
        const Heard a = Listen(e, before, 1000, 9000);
        Check(a.waiting <= a.waitMs / 20 + 2, "after a cut: three seconds later there is no delay left (" + std::to_string(a.waiting * 20) + " ms kept; " + Say(a.count) + ")");
    }
    {   // a phrase, a silence, and another one
        const std::vector<int16_t> one(voice.begin(), voice.begin() + 48000);
        std::vector<Packet> line = Send(one, 1, 1000);
        const uint32_t n = uint32_t(line.size());
        for (Packet p : Send(one, n + 1, 15000)) line.push_back(std::move(p));
        Ear e; const Heard h = Listen(e, line, 1000, 17000);
        const uint64_t quiet = Silence(h.pcm, size_t((1000 + 200) * 48));
        Check(quiet > 12500, "end of a phrase: it is quiet at once (" + std::to_string(quiet) + " ms of silence)");
        Check(h.count.late == 0, "end of a phrase: the next one starts whole (" + Say(h.count) + ")");
        Check(e.flow.Empty(), "end of a phrase: nothing is left");
        for (Packet& p : line) p.at += 17000;
        const Heard again = Listen(e, line, 18000, 20000);
        Check(Rms(again.pcm) > 500, "the other one comes back with their count at the start: they are heard");
    }
    {   // one word of a single packet
        Ear e; const Heard h = Listen(e, {Packet{40, sent[40].data, 1000}}, 1000, 1400);
        Check(h.count.played == 1, "one packet alone: it sounds");
    }
    {   // the same loudness for everybody
        auto After = [&](double rms) { Ear e(true); const Heard h = Listen(e, Send(AsLoudAs(voice, rms)), 1000, end); return Rms(h.pcm, 48000 * 5, 48000 * 12); };
        const double low = After(700), usual = After(3000), high = After(9000);
        Check(high / low < 1.8, "loudness: who speaks low and who speaks high end close (" + Num(low, 0) + ", " + Num(usual, 0) + ", " + Num(high, 0) + ")");
        FlowLevel l; std::mt19937 rng(2); std::vector<int16_t> noise(kFlowFrame);
        for (int i = 0; i < 300; ++i) { for (int16_t& s : noise) s = int16_t(int(rng() % 200) - 100); l.Apply(noise.data(), kFlowFrame); }
        Check(l.Gain() < 1.1f, "loudness: the noise of a quiet room is not made louder (" + Num(l.Gain()) + ")");
    }
    {   // the whole engine, with somebody who walks away and comes back
        VoiceEngine v; v.SetModDir(plugins); v.Configure(true, true, "V", "B", 100, 35, "me"); v.SetServerVoiceState(true, 35);
        v.UpdateSpatialState({0, 0, 0}, 0, {});
        std::map<int, double> loud; size_t next = 0;
        for (uint64_t now = 1000; now < 13000; now += 10) {
            while (next < sent.size() && sent[next].at <= now) { scarlett::net::VoiceFrame f; f.senderId = "ana"; f.sequence = sent[next].seq; f.payload = sent[next].data; v.OnSnet2VoiceFrame(f, now); ++next; }
            const int part = int((now - 1000) / 4000);
            v.UpdateSpatialState({0, 0, 0}, 0, {SpeakerPos{"ana", part == 1 ? 200.0f : 4.0f, 0, 0}});
            int32_t l[kOpusRenderChunk]{}, r[kOpusRenderChunk]{};
            if (v.MixChunk(l, r, kOpusRenderChunk, now)) for (int i = 0; i < kOpusRenderChunk; ++i) loud[part] += double(r[i]) * r[i] + (part == 0 && std::abs(l[i]) > std::abs(r[i]) + 1 ? 1e12 : 0);
        }
        Check(loud[0] > 1e6 && loud[0] < 1e12, "engine: near and to the right, it is heard more in that ear");
        Check(loud[1] == 0, "engine: far away it is not heard");
        Check(loud[2] > loud[0] / 20, "engine: near again, it is heard at once");
    }
    std::printf(g_failed ? "FAILED: %d\n" : "ALL OK\n", g_failed);
    return g_failed ? 1 : 0;
}
