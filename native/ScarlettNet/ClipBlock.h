// SPDX-License-Identifier: Apache-2.0
// What the game takes when a script asks it to play a clip on a body. Its constructor (0x04A4E870) says where each thing is; which values make a
// clip run to its end, start again or leave the legs walking was seen in the game by FasterMP and VI-MP (see NOTICE.md). Nothing here calls the game.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace scarlett::clips {

enum class Part : uint8_t { Whole, Upper, Arms };

struct Clip {
    uint32_t set = 0, name = 0;  // the hashes of the dictionary and of the clip
    int32_t ms = -1;             // below one, until it ends or somebody stops it
    bool again = false;          // starts again at its end
    bool stays = false;          // keeps its last frame
    Part part = Part::Whole;     // only that much of the body: the legs go on walking
    float speed = 1;
};

inline constexpr uint32_t kUpper = 0xD89921AE, kArms = 0xBD702808;  // "bonemask_upperonly" and "bonemask_arms"

/// The same letters as FiveM: 1 again, 2 stays, 16 upper body, 32 beside what the body was doing.
inline void ReadFlags(int64_t flags, Clip& c) {
    c.again = (flags & 1) != 0;
    c.stays = (flags & 2) != 0;
    c.part = (flags & 48) != 0 ? Part::Upper : Part::Whole;
}

/// The game reads places of sixteen bytes in it.
class alignas(16) Block {
public:
    void Fill(const Clip& c) {
        bytes_.fill(0);
        Put(0x08, c.set);
        Put(0x0C, c.name);
        Put(0x14, c.speed);
        Put(0x18, 1.0f);
        // Without a mask, the game leaves the whole body.
        if (c.part != Part::Whole) Put(0x1C, c.part == Part::Arms ? kArms : kUpper);
        Put(0x28, c.ms > 0 ? static_cast<uint32_t>(c.ms) : 0xFFFFFFFFu);
        Put(0x38, 0x4000u | (c.again ? 1u : 0u) | (c.stays ? 2u : 0u) | (c.part != Part::Whole ? 48u : 0u));
        if (c.part != Part::Whole) Put(0x40, uint8_t(1));  // in the second place for tasks, beside walking
    }
    const void* Get() const { return bytes_.data(); }

private:
    template <typename T>
    void Put(size_t at, T v) { std::memcpy(bytes_.data() + at, &v, sizeof(v)); }
    std::array<uint8_t, 0x200> bytes_{};
};

/// The last ones are kept: the game may look at one again while its clip runs.
class Blocks {
public:
    const void* Next(const Clip& c) {
        Block& b = all_[at_++ % all_.size()];
        b.Fill(c);
        return b.Get();
    }

private:
    std::array<Block, 32> all_{};
    size_t at_ = 0;
};

}  // namespace scarlett::clips
