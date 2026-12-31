// SPDX-License-Identifier: Apache-2.0
// A page with the gamepad: what each part of it is for the page that has the control. Only rules, for the checks to go through.
//
//   left stick    the cursor           cross      the arrow keys, that repeat while they are down
//   A             what is touched: the click where the cursor is, or Enter if the cross was the last thing used
//   right stick   the wheel            B          Escape
//   View + Menu   held for a second: the player takes the control back, as with Shift + Escape
#pragma once

#include <cmath>
#include <cstdint>
#include <vector>

namespace scarlett::nui {

struct PadState {
    uint32_t buttons = 0;            // as XInput numbers them
    bool left = false, right = false;  // the triggers
    float leftX = 0, leftY = 0, rightX = 0, rightY = 0;  // -1 to 1, up and right are positive
};

class PadHand {
public:
    static constexpr uint32_t kUp = 0x0001, kDown = 0x0002, kLeft = 0x0004, kRight = 0x0008, kMenu = 0x0010, kView = 0x0020, kA = 0x1000, kB = 0x2000;
    static constexpr uint64_t kFirstRepeatMs = 420, kRepeatMs = 110, kTakeBackMs = 1000;
    static constexpr float kDead = 0.24f;       // a stick that nobody touches is not at rest exactly
    static constexpr float kCrossing = 1.15f;   // how many times the cursor goes across the page from top to bottom in a second
    static constexpr float kWheel = 1100.0f;    // of the wheel in a second: one notch is 120

    enum class Do { Move, Press, LetGo, Wheel, Key, KeyAgain, KeyUp, TakeBack };
    struct Act { Do what; float x = 0, y = 0; };  // Move: in heights of the page, down is positive. Wheel: y, up is positive. Keys: x is the code

    /// @param keys, pointer  what the page holds. With neither, or without a page, the hand lets go of everything.
    std::vector<Act> Step(uint64_t now, const PadState& pad, bool keys, bool pointer) {
        std::vector<Act> out;
        if (!keys && !pointer) {
            LetGo(out);
            on_ = false;
            return out;
        }
        // What was already down opened the page: it is not for it.
        if (!on_) { on_ = true; old_ = pad.buttons; at_ = now; cross_ = false; bothFrom_ = 0; }
        old_ &= pad.buttons;
        const uint32_t b = pad.buttons & ~old_;
        const float seconds = float(now - at_ > 100 ? 100 : now - at_) / 1000.0f;
        at_ = now;

        if ((b & (kMenu | kView)) == (kMenu | kView)) {
            if (bothFrom_ == 0) bothFrom_ = now;
            if (now - bothFrom_ >= kTakeBackMs) { LetGo(out); on_ = false; out.push_back({Do::TakeBack}); return out; }
        } else bothFrom_ = 0;

        if (pointer) {
            const Way l = Read(pad.leftX, pad.leftY), r = Read(pad.rightX, pad.rightY);
            if (l.x != 0 || l.y != 0) { cross_ = false; out.push_back({Do::Move, l.x * kCrossing * seconds, -l.y * kCrossing * seconds}); }
            if (r.y != 0) out.push_back({Do::Wheel, 0, r.y * kWheel * seconds});
        }
        if (keys) {
            Key(out, now, up_, b & kUp, 0x26);
            Key(out, now, down_, b & kDown, 0x28);
            Key(out, now, left_, b & kLeft, 0x25);
            Key(out, now, right_, b & kRight, 0x27);
            Key(out, now, escape_, b & kB, 0x1B);
            if ((b & (kUp | kDown | kLeft | kRight)) != 0) cross_ = true;
        }
        const bool a = (b & kA) != 0, asKey = keys && (cross_ || !pointer);
        if (a && !click_ && !enter_.down) { if (asKey) Key(out, now, enter_, true, 0x0D); else if (pointer) { click_ = true; out.push_back({Do::Press}); } }
        if (!a) { if (click_) { click_ = false; out.push_back({Do::LetGo}); } Key(out, now, enter_, false, 0x0D); }
        return out;
    }

private:
    struct Way { float x = 0, y = 0; };
    struct Held { bool down = false; uint64_t next = 0; };

    /// Slow near the middle, to point at small things, and without a step where it begins.
    static Way Read(float x, float y) {
        const float away = std::sqrt(x * x + y * y);
        if (!(away > kDead)) return {};
        const float push = (std::fmin(away, 1.0f) - kDead) / (1.0f - kDead), speed = push * push;
        return {x / away * speed, y / away * speed};
    }
    static void Key(std::vector<Act>& out, uint64_t now, Held& k, bool down, int code) {
        const bool again = code >= 0x25 && code <= 0x28;  // Enter and Escape, once
        if (down && !k.down) { k = {true, now + kFirstRepeatMs}; out.push_back({Do::Key, float(code)}); }
        else if (down && again && now >= k.next) { k.next = now + kRepeatMs; out.push_back({Do::KeyAgain, float(code)}); }
        else if (!down && k.down) { k.down = false; out.push_back({Do::KeyUp, float(code)}); }
    }
    void LetGo(std::vector<Act>& out) {
        if (click_) { click_ = false; out.push_back({Do::LetGo}); }
        Key(out, 0, up_, false, 0x26); Key(out, 0, down_, false, 0x28); Key(out, 0, left_, false, 0x25); Key(out, 0, right_, false, 0x27);
        Key(out, 0, escape_, false, 0x1B); Key(out, 0, enter_, false, 0x0D);
    }

    bool on_ = false, cross_ = false, click_ = false;
    uint32_t old_ = 0;
    uint64_t at_ = 0, bothFrom_ = 0;
    Held up_, down_, left_, right_, escape_, enter_;
};

}  // namespace scarlett::nui
