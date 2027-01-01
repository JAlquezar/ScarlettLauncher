// SPDX-License-Identifier: Apache-2.0
// The sounds of the resources, each one in its place of the world, in the same speakers as the voice. See SoundFile.h for what a sound is.
//
// Whoever plays them are the thread of the game, which says what has to sound and where, and the one of the speakers, which asks for ten
// milliseconds at a time. Only the eight that are heard the most are decoded: the others go on in silence, at the same rate.
#pragma once

#include "SoundFile.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <map>
#include <memory>
#include <mutex>
#include <vector>

namespace scarlett::sound {

constexpr size_t kMostAtOnce = 8, kMostSounds = 64, kMostOfOne = 32;
constexpr float kLeastMetres = 1.0f, kMostMetres = 300.0f, kUsualMetres = 30.0f;
constexpr int kMostChunk = 960;

/// The functions of scarlett_opus.dll. Without them only the WAV are heard.
struct Opener {
    void* (*create)(int32_t rate, int32_t channels) = nullptr;
    void (*destroy)(void*) = nullptr;
    int32_t (*decode)(void*, const uint8_t*, int32_t, int16_t*, int32_t, int32_t) = nullptr;
    bool There() const { return create && destroy && decode; }
};

struct Spot { float x = 0, y = 0, z = 0; };

/// How one of them has to sound.
struct How {
    float volume = 1.0f;       // from 0 to 1
    float metres = kUsualMetres;  // from where it is no longer heard
    bool placed = false;       // without a place it is heard the same from anywhere
    Spot at;
    bool loop = false, paused = false;
    int fadeMs = 30;           // how long it takes to come, and to go when it is paused
};

/// One that is open: from where it goes, and its decoder while it is heard.
class Reel {
public:
    Reel(std::shared_ptr<const Clip> clip, double seconds, bool loop) : clip_(std::move(clip)), loop_(loop) { Seek(seconds); }
    ~Reel() { Close(); }
    Reel(const Reel&) = delete;
    Reel& operator=(const Reel&) = delete;

    void Loop(bool on) { loop_ = on; }
    void Seek(double seconds) {
        const double length = clip_->Seconds();
        if (!(seconds > 0)) seconds = 0;
        if (loop_ && length > 0) seconds = std::fmod(seconds, length);
        at_ = (std::min)(double(clip_->frames), seconds * clip_->rate);
        Lost();
    }
    double Seconds() const { return at_ / clip_->rate; }
    double Length() const { return clip_->Seconds(); }
    bool Over() const { return !loop_ && at_ >= clip_->frames; }

    /// It goes by without being heard.
    void Skip(int count) {
        at_ += double(count) * clip_->rate / kRate;
        Wrap();
        Lost();
    }

    /// Left and right, one after the other, and silence where it ends.
    void Pull(const Opener& opener, float* out, int count) {
        std::memset(out, 0, size_t(count) * 2 * sizeof(float));
        if (clip_->opus) Opus(opener, out, count); else Wave(out, count);
    }
    void Close() { if (decoder_ && destroy_) destroy_(decoder_); decoder_ = nullptr; Lost(); }

private:
    std::shared_ptr<const Clip> clip_;
    bool loop_ = false;
    double at_ = 0;                  // in frames of its own rate
    void* decoder_ = nullptr;
    void (*destroy_)(void*) = nullptr;
    size_t packet_ = 0;              // the next one
    int have_ = 0, used_ = 0;
    bool found_ = false;             // the packet and what is decoded are the ones of `at_`
    std::vector<int16_t> pcm_;

    void Lost() { found_ = false; have_ = used_ = 0; }
    void Wrap() {
        if (!loop_ || at_ < clip_->frames) return;
        at_ = clip_->frames > 0 ? std::fmod(at_, double(clip_->frames)) : 0;
        Lost();
    }

    void Wave(float* out, int count) {
        const double step = double(clip_->rate) / kRate;
        const int ch = clip_->channels;
        const auto sample = [&](uint32_t frame, int side) {
            if (frame >= clip_->frames) { if (!loop_) return 0.0f; frame %= clip_->frames; }
            int16_t v = 0;
            std::memcpy(&v, clip_->data.data() + (size_t(frame) * size_t(ch) + size_t(ch == 2 ? side : 0)) * 2, 2);
            return float(v);
        };
        for (int i = 0; i < count && at_ < clip_->frames; ++i) {
            const uint32_t whole = uint32_t(at_);
            const float part = float(at_ - whole);
            for (int side = 0; side < 2; ++side) { const float a = sample(whole, side), b = part > 0 ? sample(whole + 1, side) : a; out[i * 2 + side] = (a + (b - a) * part) * clip_->gain; }
            at_ += step;
            Wrap();
        }
    }

    void Opus(const Opener& opener, float* out, int count) {
        if (!opener.There() || clip_->packets.empty()) { at_ += count; Wrap(); return; }
        if (!decoder_) { decoder_ = opener.create(kRate, clip_->channels); destroy_ = opener.destroy; Lost(); }
        if (!decoder_) { at_ += count; Wrap(); return; }
        int done = 0;
        for (int guard = 0; done < count && at_ < clip_->frames && guard < 256; ++guard) {
            if (!found_) Find(opener);
            if (used_ >= have_ && !Next(opener)) { at_ = clip_->frames; Wrap(); if (!loop_) return; continue; }
            const int left = int((std::min)(double(have_ - used_), double(clip_->frames) - at_)), n = (std::min)(count - done, (std::max)(1, left));
            const int ch = clip_->channels;
            for (int i = 0; i < n; ++i)
                for (int side = 0; side < 2; ++side) out[(done + i) * 2 + side] = float(pcm_[size_t((used_ + i) * ch + (ch == 2 ? side : 0))]) * clip_->gain;
            used_ += n; done += n; at_ += n;
            Wrap();
        }
    }
    /// The packet where `at_` is, and some before it: the decoder needs them to sound as it should.
    void Find(const Opener& opener) {
        const uint64_t want = uint64_t(at_) + clip_->skip;
        uint64_t sum = 0;
        size_t i = 0;
        while (i < clip_->packets.size() && sum + clip_->packets[i].frames <= want) sum += clip_->packets[i++].frames;
        uint32_t before = 0;
        while (i > 0 && before < 3840) { --i; before += clip_->packets[i].frames; sum -= clip_->packets[i].frames; }
        packet_ = i;
        found_ = true;
        have_ = used_ = 0;
        uint64_t drop = want - sum;
        while (drop > 0 && Next(opener)) { const int n = int((std::min)(drop, uint64_t(have_))); used_ = n; drop -= uint64_t(n); }
    }
    bool Next(const Opener& opener) {
        if (packet_ >= clip_->packets.size()) return false;
        const Packet& p = clip_->packets[packet_++];
        pcm_.resize(size_t(kMostPacketFrames) * 2);
        const int got = opener.decode(decoder_, clip_->data.data() + p.at, p.size, pcm_.data(), kMostPacketFrames, 0);
        have_ = p.frames;
        used_ = 0;
        // One that is broken is a silence as long as it says: the ones after it stay in their place.
        const size_t from = size_t((std::max)(0, (std::min)(got, int(p.frames)))) * size_t(clip_->channels), to = size_t(p.frames) * size_t(clip_->channels);
        if (from < to) std::memset(pcm_.data() + from, 0, (to - from) * sizeof(int16_t));
        return true;
    }
};

class Mix {
public:
    struct State { double seconds = 0, length = 0; bool paused = false, heard = false; };
    struct Counts { size_t sounds = 0, heard = 0; };

    void Use(const Opener& opener) { std::lock_guard<std::mutex> lock(mu_); opener_ = opener; }
    bool OpensOpus() const { std::lock_guard<std::mutex> lock(mu_); return opener_.There(); }

    /// @returns false when there is no room for another one
    bool Start(int64_t id, uint32_t owner, std::shared_ptr<const Clip> clip, const How& how, double seconds) {
        if (!clip || clip->frames == 0) return false;
        std::lock_guard<std::mutex> lock(mu_);
        if (all_.count(id) != 0 || all_.size() >= kMostSounds || OfLocked(owner) >= kMostOfOne) return false;
        One& o = all_[id];
        o.owner = owner;
        o.how = Sane(how);
        o.reel = std::make_unique<Reel>(std::move(clip), seconds, how.loop);
        o.fade = o.how.fadeMs > 0 ? 0.0f : 1.0f;
        return true;
    }
    bool Change(int64_t id, const How& how) {
        std::lock_guard<std::mutex> lock(mu_);
        const auto it = all_.find(id);
        if (it == all_.end() || it->second.going) return false;
        it->second.how = Sane(how);
        it->second.reel->Loop(how.loop);
        return true;
    }
    void Move(int64_t id, const Spot& at) {
        std::lock_guard<std::mutex> lock(mu_);
        const auto it = all_.find(id);
        if (it != all_.end() && Sane(at)) { it->second.how.at = at; it->second.how.placed = true; }
    }
    void Seek(int64_t id, double seconds) {
        std::lock_guard<std::mutex> lock(mu_);
        const auto it = all_.find(id);
        if (it != all_.end()) it->second.reel->Seek(seconds);
    }
    void Stop(int64_t id, int fadeMs) {
        std::lock_guard<std::mutex> lock(mu_);
        const auto it = all_.find(id);
        if (it == all_.end()) return;
        it->second.going = true;
        it->second.how.fadeMs = (std::max)(10, (std::min)(10000, fadeMs));
    }
    void Forget(uint32_t owner) { std::lock_guard<std::mutex> lock(mu_); for (auto& kv : all_) if (kv.second.owner == owner) { kv.second.going = true; kv.second.how.fadeMs = 30; } }
    void Clear() { std::lock_guard<std::mutex> lock(mu_); all_.clear(); }

    /// False when it is over, or there never was one.
    bool Now(int64_t id, State& out) const {
        std::lock_guard<std::mutex> lock(mu_);
        const auto it = all_.find(id);
        if (it == all_.end() || it->second.going) return false;
        out = {it->second.reel->Seconds(), it->second.reel->Length(), it->second.how.paused, it->second.heard};
        return true;
    }
    Counts Count() const {
        std::lock_guard<std::mutex> lock(mu_);
        Counts c{all_.size(), 0};
        for (const auto& kv : all_) c.heard += kv.second.heard ? 1 : 0;
        return c;
    }

    /// Where this player hears from, and where they look at.
    void Listen(const Spot& at, float yaw) { std::lock_guard<std::mutex> lock(mu_); ear_ = at; yaw_ = yaw; }
    /// What the player wants, from 0 to 1. It is over everything that a resource says.
    void Choose(float volume) { mine_.store(std::isfinite(volume) ? (std::max)(0.0f, (std::min)(1.0f, volume)) : 1.0f); }
    float Chosen() const { return mine_.load(); }

    /// Adds what sounds now to the two ears. Only the thread of the speakers asks for it, and its self-check.
    bool Pull(int32_t* left, int32_t* right, int count) {
        if (count <= 0 || count > kMostChunk) return false;
        std::lock_guard<std::mutex> lock(mu_);
        if (all_.empty()) return false;
        const float mine = mine_.load();
        struct Heard { One* one; float l, r; };
        std::vector<Heard> order;
        order.reserve(all_.size());
        for (auto& kv : all_) {
            float l = 0, r = 0;
            Gains(kv.second, mine, l, r);
            order.push_back({&kv.second, l, r});
        }
        std::stable_sort(order.begin(), order.end(), [](const Heard& a, const Heard& b) { return (std::max)(a.l, a.r) > (std::max)(b.l, b.r); });

        float sum[kMostChunk * 2]{}, one[kMostChunk * 2];
        bool any = false;
        for (size_t i = 0; i < order.size(); ++i) {
            One& o = *order[i].one;
            const float want = o.going || o.how.paused ? 0.0f : 1.0f, from = o.fade;
            const float step = float(count) * 1000.0f / kRate / float((std::max)(1, o.how.fadeMs));
            o.fade = want > from ? (std::min)(want, from + step) : (std::max)(want, from - step);
            // Paused and already silent: it waits where it is.
            if (o.how.paused && !o.going && from <= 0.0f) { o.heard = false; o.left = o.right = 0; continue; }
            const bool room = i < kMostAtOnce && (std::max)(order[i].l, order[i].r) > 0.0005f;
            if (!room && o.left <= 0.0005f && o.right <= 0.0005f) { o.heard = false; o.left = o.right = 0; o.reel->Skip(count); continue; }
            // One that no longer has room goes in this turn, without a click.
            const float toL = room ? order[i].l * o.fade : 0.0f, toR = room ? order[i].r * o.fade : 0.0f;
            o.reel->Pull(opener_, one, count);
            for (int n = 0; n < count; ++n) {
                const float part = float(n) / float(count), a = one[n * 2], b = one[n * 2 + 1];
                // From a place, the two sides of a song are one: where it comes from is said by the ears.
                const float inL = o.how.placed ? (a + b) * 0.5f : a, inR = o.how.placed ? inL : b;
                sum[n * 2] += inL * (o.left + (toL - o.left) * part);
                sum[n * 2 + 1] += inR * (o.right + (toR - o.right) * part);
            }
            o.left = toL; o.right = toR;
            o.heard = any = true;
        }
        for (auto it = all_.begin(); it != all_.end();)
            if (it->second.reel->Over() || (it->second.going && it->second.fade <= 0.0f)) it = all_.erase(it); else ++it;
        if (!any) return false;
        for (int n = 0; n < count; ++n) { left[n] += int32_t(Round(sum[n * 2])); right[n] += int32_t(Round(sum[n * 2 + 1])); }
        return true;
    }

private:
    struct One { uint32_t owner = 0; How how; std::unique_ptr<Reel> reel; float fade = 0, left = 0, right = 0; bool going = false, heard = false; };
    mutable std::mutex mu_;
    std::map<int64_t, One> all_;
    Opener opener_;
    Spot ear_;
    float yaw_ = 0;
    std::atomic<float> mine_{1.0f};

    size_t OfLocked(uint32_t owner) const { size_t n = 0; for (const auto& kv : all_) n += kv.second.owner == owner ? 1 : 0; return n; }
    static bool Sane(const Spot& s) { return std::isfinite(s.x) && std::isfinite(s.y) && std::isfinite(s.z); }
    static How Sane(How h) {
        h.volume = std::isfinite(h.volume) ? (std::max)(0.0f, (std::min)(1.0f, h.volume)) : 0.0f;
        h.metres = std::isfinite(h.metres) ? (std::max)(kLeastMetres, (std::min)(kMostMetres, h.metres)) : kUsualMetres;
        h.fadeMs = (std::max)(0, (std::min)(10000, h.fadeMs));
        if (!Sane(h.at)) { h.at = {}; h.volume = 0.0f; }
        return h;
    }
    void Gains(const One& o, float mine, float& l, float& r) const {
        const float all = mine * o.how.volume;
        l = r = all;
        if (!o.how.placed) return;
        const float dx = o.how.at.x - ear_.x, dy = o.how.at.y - ear_.y, dz = o.how.at.z - ear_.z, far_ = std::sqrt(dx * dx + dy * dy + dz * dz);
        if (!(far_ < o.how.metres)) { l = r = 0; return; }
        const float whole = (std::min)(3.0f, o.how.metres * 0.2f);
        const float gone = far_ <= whole ? 0.0f : (far_ - whole) / (o.how.metres - whole), left = 1.0f - gone;
        // So near that it is all around, it has no side.
        const float side = far_ > 0.01f ? (dx * std::cos(yaw_) + dy * std::sin(yaw_)) / far_ * (std::min)(1.0f, far_ / 2.0f) : 0.0f;
        l = all * left * left * (1.0f - 0.7f * (std::max)(0.0f, side));
        r = all * left * left * (1.0f - 0.7f * (std::max)(0.0f, -side));
    }
    /// Eight at once at their loudest do not cover the voice nor hurt: from half of what fits up, it is rounded.
    static float Round(float s) {
        constexpr float kFrom = 16384.0f, kRoom = 8192.0f;
        const float a = std::fabs(s);
        return a <= kFrom ? s : std::copysign(kFrom + kRoom * std::tanh((a - kFrom) / kRoom), s);
    }
};

}  // namespace scarlett::sound
