// SPDX-License-Identifier: Apache-2.0
// The voice of one person as it comes from the network: in order, with the holes covered, and with no more wait than the line needs.
//
// The packets are kept as they came and are only decoded when the speakers ask for sound. That way, when one is missing, the next one is
// usually already here, and Opus carries inside of it a small copy of the one before (it is sent like that from the first version).
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <functional>
#include <utility>
#include <vector>

namespace scarlett::voice {

constexpr int kFlowFrame = 960;       // 20 ms at 48 kHz
constexpr int kFlowFrameMs = 20;

/// How long a voice waits before it sounds. It follows how irregular the packets come, and not how far the other person is.
class FlowWait {
public:
    static constexpr int kLeast = 2, kUsual = 3, kMost = 12;  // frames: 40, 60 and 240 ms

    void Came(uint32_t seq, uint64_t nowMs) {
        const int64_t step = int64_t(int32_t(seq - last_));
        if (any_ && step > -50 && step < 50) {
            // How much later than the one before it. More than that is somebody who was quiet, because a silence spends no numbers.
            const int64_t late = int64_t(nowMs - lastMs_) - step * kFlowFrameMs;
            if (late <= kNewTalkMs) { late_[size_t(next_++ % late_.size())] = int((std::max)(int64_t(0), late)); if (next_ % 8 == 0) Learn(); }
            if (step < 0) return;
        }
        any_ = true; last_ = seq; lastMs_ = nowMs;
    }
    /// One came when its moment had gone.
    void TooLate() { if (frames_ < kMost) ++frames_; calm_ = 0; }
    int Frames() const { return frames_; }

private:
    static constexpr int64_t kNewTalkMs = 150;
    std::array<int, 128> late_{};
    uint32_t next_ = 0, last_ = 0;
    uint64_t lastMs_ = 0;
    bool any_ = false;
    int frames_ = kUsual, calm_ = 0;

    void Learn() {
        const size_t n = (std::min)(size_t(next_), late_.size());
        if (n < 8) return;
        std::array<int, 128> s = late_;
        std::sort(s.begin(), s.begin() + ptrdiff_t(n));
        // Two packets that come at random inside of 100 ms are 68 ms or less apart nineteen of each twenty times: from one to the other, x 1.5.
        const int want = (std::max)(kLeast, (std::min)(kMost, (s[n * 95 / 100] * 3 / 2 + kFlowFrameMs - 1) / kFlowFrameMs + 1));
        // It grows at once, and comes down a step at a time once the line has been calm.
        if (want > frames_) { frames_ = want; calm_ = 0; }
        else if (want < frames_ && ++calm_ >= 6) { --frames_; calm_ = 0; }
    }
};

/// Everybody at the same loudness: whoever whispers to a bad microphone, and whoever shouts to a good one.
class FlowLevel {
public:
    void Apply(int16_t* pcm, int count) {
        double power = 0;
        for (int i = 0; i < count; ++i) power += double(pcm[i]) * pcm[i];
        const float loud = float(std::sqrt(power / (std::max)(1, count)));
        // How loud they speak is learned from the syllables, so that the pauses and the breath do not rise.
        if (loud > kSilence && loud > usual_ * 0.35f) usual_ += (loud - usual_) * (usual_ == 0.0f ? 1.0f : loud > usual_ ? 0.15f : 0.03f);
        const float want = usual_ > 0.0f ? (std::max)(kLeast, (std::min)(kMost, kTarget / usual_)) : 1.0f;
        const float from = gain_;
        gain_ += (want - gain_) * (want < gain_ ? 0.35f : 0.06f);
        for (int i = 0; i < count; ++i) {
            const float s = pcm[i] * (from + (gain_ - from) * float(i) / float(count));
            pcm[i] = int16_t(Soft(s));
        }
    }
    float Gain() const { return gain_; }

private:
    static constexpr float kTarget = 3600.0f, kSilence = 180.0f, kLeast = 0.35f, kMost = 6.0f;
    float gain_ = 1.0f, usual_ = 0.0f;

    static float Soft(float s) {  // round from three quarters up, instead of a cut
        constexpr float kFrom = 24000.0f, kRoom = 32767.0f - kFrom;
        const float a = std::fabs(s);
        if (a <= kFrom) return s;
        return std::copysign(kFrom + kRoom * std::tanh((a - kFrom) / kRoom), s);
    }
};

class VoiceFlow {
public:
    /// Of one packet, its sound; without packet, what Opus makes up; with `fec`, the one before the packet. How many samples, or 0.
    using Decode = std::function<int(const std::vector<uint8_t>* packet, uint8_t codec, bool fec, int16_t* out)>;
    struct Count { uint32_t played = 0, repaired = 0, guessed = 0, late = 0, skipped = 0, twice = 0; };

    void Push(uint32_t seq, uint8_t codec, std::vector<uint8_t> packet, uint64_t nowMs) {
        if (started_) {
            const uint32_t gone = sounding_ ? play_ : floor_;
            if (Before(seq, gone) && gone - seq <= kRestart) { ++count_.late; if (sounding_) wait_.TooLate(); return; }
            // So far away that the other one began again, or that nobody has heard them for long. A table of 32 does not hold both ends.
            if (Before(seq, gone) || seq - gone >= kSlots) Restart();
        }
        Slot& s = slots_[seq % kSlots];
        if (s.full && s.seq == seq) { ++count_.twice; return; }
        wait_.Came(seq, nowMs);
        if (!s.full) ++held_;
        s = {true, seq, codec, std::move(packet)};
        if (!started_) { play_ = floor_ = seq - 1 - kEarly; started_ = true; }
        if (!sounding_ && firstMs_ == 0) firstMs_ = nowMs;
    }

    /// Fills `out` with what has to sound now. False, and silence, when there is nobody to hear.
    bool Pull(int16_t* out, int count, uint64_t nowMs, const Decode& decode) {
        if (!sounding_ && !Ready(nowMs)) { std::memset(out, 0, size_t(count) * sizeof(int16_t)); return false; }
        int done = 0;
        while (done < count) {
            if (at_ >= have_ && !Next(nowMs, decode)) break;
            const int n = (std::min)(count - done, have_ - at_);
            std::memcpy(out + done, pcm_.data() + at_, size_t(n) * sizeof(int16_t));
            at_ += n; done += n;
        }
        if (done < count) std::memset(out + done, 0, size_t(count - done) * sizeof(int16_t));
        return done > 0;
    }

    /// Whoever is too far is not decoded, but their packets go by at the same rate.
    void Skip(int count, uint64_t nowMs) {
        if (!sounding_ && !Ready(nowMs)) return;
        at_ += count;
        while (at_ >= have_) {
            if (held_ == 0) { Stop(); return; }
            at_ -= have_; have_ = kFlowFrame;
            Take();
        }
    }

    void Clear() { Restart(); }
    bool Empty() const { return held_ == 0 && at_ >= have_; }
    int Waiting() const { return held_; }
    int WaitMs() const { return wait_.Frames() * kFlowFrameMs; }
    const Count& Counts() const { return count_; }
    bool levels = true;  // the same loudness for everybody

private:
    static constexpr uint32_t kSlots = 32, kRestart = 64, kEarly = 4;
    static constexpr int kGuess = 5;     // 100 ms at most without anything to lean on
    static constexpr int kBlend = 480;
    struct Slot { bool full = false; uint32_t seq = 0; uint8_t codec = 0; std::vector<uint8_t> packet; };
    std::array<Slot, kSlots> slots_{};
    std::array<int16_t, kFlowFrame> pcm_{}, gone_{};
    FlowWait wait_{};
    FlowLevel level_{};
    Count count_{};
    uint32_t play_ = 0, floor_ = 0;
    uint64_t firstMs_ = 0, longSince_ = 0;
    int held_ = 0, at_ = 0, have_ = 0, guesses_ = 0;
    float size_ = 60.0f;  // of a usual packet
    bool started_ = false, sounding_ = false, blend_ = false;

    static bool Before(uint32_t a, uint32_t b) { return int32_t(a - b) < 0; }
    Slot* At(uint32_t seq) { Slot& s = slots_[seq % kSlots]; return s.full && s.seq == seq ? &s : nullptr; }

    void Restart() {
        for (Slot& s : slots_) s.full = false;
        held_ = at_ = have_ = guesses_ = 0; firstMs_ = longSince_ = 0; started_ = sounding_ = blend_ = false;
    }
    void Stop() { sounding_ = blend_ = false; floor_ = play_; at_ = have_ = guesses_ = 0; firstMs_ = longSince_ = 0; }
    bool Ready(uint64_t nowMs) {
        if (held_ == 0) return false;
        // With few frames and nothing else coming, it was a short word: it is not kept waiting for more.
        if (held_ < wait_.Frames() && nowMs - firstMs_ < uint64_t(wait_.Frames() * kFlowFrameMs)) return false;
        while (!At(play_)) ++play_;  // from the first that came
        sounding_ = true; at_ = have_ = guesses_ = 0;
        return true;
    }
    void Take() { if (Slot* s = At(play_)) { s->full = false; --held_; } ++play_; }

    bool Next(uint64_t nowMs, const Decode& decode) {
        // Too much kept for a while, after a cut: one frame less, and better one where little is said.
        if (held_ > wait_.Frames() + 1) {
            if (longSince_ == 0) longSince_ = nowMs;
            const uint64_t since = nowMs - longSince_;
            if (since >= 100) if (Slot* s = At(play_)) if (float(s->packet.size()) < size_ * 0.5f || since >= 400 || held_ > wait_.Frames() + 6) {
                blend_ = decode(&s->packet, s->codec, false, gone_.data()) >= kBlend;  // the decoder goes by it too
                Take(); ++count_.skipped; longSince_ = nowMs;
            }
        } else longSince_ = 0;

        int n = 0;
        bool made = false;
        if (Slot* s = At(play_)) { n = decode(&s->packet, s->codec, false, pcm_.data()); ++count_.played; guesses_ = 0; size_ += (float(s->packet.size()) - size_) * 0.02f; }
        else {
            if (held_ == 0 && guesses_ >= 2) { Stop(); return false; }   // they stopped talking, or the line did
            Slot* after = At(play_ + 1);
            if (after && after->codec != 0) { n = decode(&after->packet, after->codec, true, pcm_.data()); ++count_.repaired; guesses_ = 0; }
            else if (guesses_ < kGuess) { n = decode(nullptr, 1, false, pcm_.data()); ++count_.guessed; ++guesses_; made = true; }
            else if (held_ > 0) { while (!At(play_)) ++play_; return Next(nowMs, decode); }  // a long hole: on to what there is
            else { Stop(); return false; }
        }
        // A number is only spent when something was sent, so at the end of a phrase the count waits for the next one.
        if (held_ > 0 || !made) Take();
        if (n <= 0) { n = kFlowFrame; std::memset(pcm_.data(), 0, sizeof(pcm_)); }
        have_ = (std::min)(n, kFlowFrame); at_ = 0;
        if (blend_ && have_ >= kBlend)  // out of the one that is left out, and into this one
            for (int i = 0; i < kBlend; ++i) pcm_[size_t(i)] = int16_t((gone_[size_t(i)] * (kBlend - i) + pcm_[size_t(i)] * i) / kBlend);
        blend_ = false;
        if (levels && n > 0) level_.Apply(pcm_.data(), have_);
        if (made) Fade();
        return true;
    }
    void Fade() {  // what is made up goes away by itself
        const float from = 1.0f - float(guesses_ - 1) / kGuess, to = 1.0f - float(guesses_) / kGuess;
        for (int i = 0; i < have_; ++i) pcm_[size_t(i)] = int16_t(pcm_[size_t(i)] * (from + (to - from) * float(i) / float(have_)));
    }
};

}  // namespace scarlett::voice
