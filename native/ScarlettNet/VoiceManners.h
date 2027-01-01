// SPDX-License-Identifier: Apache-2.0
// How a voice was spoken, in one byte: the way that it comes in the four low bits, and how far it goes in the four above.
// The same as VoiceManners.cs of the server. And how each way sounds: a radio and a telephone are not the mouth of somebody.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace scarlett::voice {

enum class Way : uint8_t { Mouth = 0, Radio = 1, Call = 2 };

/// In metres. 0 is the usual of the server: what is said when nobody has chosen another.
constexpr double kSteps[16] = {0, 2, 3, 4, 6, 8, 10, 13, 16, 20, 26, 35, 45, 60, 80, 100};

constexpr uint8_t MannerByte(Way way, int step) { return static_cast<uint8_t>(static_cast<uint8_t>(way) | (step & 15) << 4); }
constexpr Way WayOf(uint8_t b) { return (b & 15) == 1 ? Way::Radio : (b & 15) == 2 ? Way::Call : Way::Mouth; }
constexpr int StepOf(uint8_t b) { return b >> 4; }

/// The one that is nearest to those metres. 0 when they say nothing.
inline int StepFor(double metres) {
    if (!(metres > 0.0) || !std::isfinite(metres)) return 0;
    int best = 1;
    for (int i = 2; i < 16; ++i) if (std::fabs(std::log(metres / kSteps[i])) < std::fabs(std::log(metres / kSteps[best]))) best = i;
    return best;
}

/// How far it goes. Nobody shouts further than twice the usual of the server.
inline float MetresOf(int step, float usual) { return step > 0 && step < 16 ? (std::min)(static_cast<float>(kSteps[step]), usual * 2.0f) : usual; }

/// What is left of a voice that goes through a radio or a telephone.
struct Wire {
    float low[2]{}, high[2]{};
    uint32_t dice = 0x5CA21E77u;
    int hiss = 0;
    bool onAir = false;
    unsigned long long soundMs = 0;

    /// Two gentle slopes on each side. `up` and `down` are 1 - e^(-2 pi f / 48000) of the two ends of the band.
    float Band(float s, float up, float down) {
        for (float& h : high) { h += up * (s - h); s -= h; }
        for (float& l : low) { l += down * (s - l); s = l; }
        return s;
    }
    /// Between 400 and 2800 Hz, louder and a bit saturated.
    float Radio(float s) { return 26000.0f * std::tanh(Band(s, 0.0510f, 0.3068f) * 2.0f / 26000.0f); }
    /// Between 300 and 3400 Hz.
    float Phone(float s) { return (std::max)(-32767.0f, (std::min)(32767.0f, Band(s, 0.0385f, 0.3592f) * 1.4f)); }
    /// The carrier of a radio, that is heard when somebody takes the channel and when they let it go.
    float Hiss() {
        if (hiss <= 0) return 0.0f;
        --hiss;
        dice ^= dice << 13; dice ^= dice >> 17; dice ^= dice << 5;
        return (static_cast<float>(dice >> 16) - 32768.0f) * 0.05f;
    }
    /// @returns whether there is something to be heard, although nobody speaks any more
    bool Carrier(bool sounds, unsigned long long now) {
        if (sounds) { if (!onAir) { onAir = true; hiss = 2160; } soundMs = now; }
        else if (onAir && now - soundMs > 120) { onAir = false; hiss = 2880; }
        return hiss > 0;
    }
};

}  // namespace scarlett::voice
