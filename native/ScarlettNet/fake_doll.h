// SPDX-License-Identifier: Apache-2.0
// For the tests: a skeleton with the same shape in memory as those of the game, an animation that moves it and what the game works
// out by itself from it.
#pragma once

#include "BodyRig.h"
#include "fake_person.h"

#include <cmath>
#include <cstring>
#include <map>
#include <utility>
#include <vector>

namespace scarlett::body {

inline Turn About(float x, float y, float z, float angle) {
    const float n = std::sqrt(x * x + y * y + z * z), s = std::sin(angle / 2) / n;
    return {x * s, y * s, z * s, std::cos(angle / 2)};
}

/// Common bones that an animation moves, others that the game works out from them, and clothes. As in the game, some bones have no
/// room of their own in the block of numbers.
template <int Common, int Total> class DollOf {
public:
    static constexpr int kCommon = Common, kTotal = Total;

    /// @param like the first bones are the ones of a person, with their names and their own turns at rest
    explicit DollOf(unsigned print = 0, const motion::Person* like = nullptr) : people(like != nullptr ? static_cast<int>(like->names.size()) : 0) {
        for (int i = 0; i < kTotal; ++i) {
            if (i < people) { parents[i] = static_cast<int16_t>(like->frame.parent[i]); restAt[i] = like->frame.at[i]; restTurn[i] = like->frame.turn[i]; continue; }
            // Pelvis, a column, and limbs of eight bones that hang from it.
            int p = i < 4 ? i - 1 : i < 12 ? i - 1 : 4 + (i - 12) / 8 % 8;
            if (i >= 12 && (i - 12) % 8 != 0) p = i - 1;
            if (i >= kCommon) p = i - kCommon;
            if (i == 20 && print != 0) p = 6;
            parents[i] = static_cast<int16_t>(p);
            restAt[i] = i == 0 ? Spot{0, 0, 0} : i < 12 ? Spot{0.01f, 0.0f, 0.08f} : Spot{0.02f + 0.02f * (i % 3), 0.01f, -0.06f};
        }
        slotOf.assign(kTotal, -1);
        int slot = 0;
        for (int i = 0; i < kTotal; ++i) if (i % 23 != 22 || i < people) slotOf[i] = static_cast<int16_t>(slot++);
        slots = slot;
        const size_t bytes = 48ull * (2ull * slots + 1) + 2ull * kTotal;
        memory.assign(bytes / 16 + 2, Line{});
        auto* rows = reinterpret_cast<uint8_t*>(memory.data());
        std::memcpy(rows + 48ull * (2ull * slots + 1), slotOf.data(), 2ull * kTotal);
        rest.assign(80 * kCommon, 0);
        for (int i = 0; i < kCommon; ++i) { std::memcpy(&rest[80 * i], &restTurn[i], 16); std::memcpy(&rest[80 * i + 16], &restAt[i], 12); }
        const auto put = [](std::vector<uint8_t>& to, size_t at, uint64_t v, size_t n) { std::memcpy(&to[at], &v, n); };
        piece.assign(0x80, 0);
        put(piece, 0x28, reinterpret_cast<uint64_t>(rest.data()), 8);
        put(piece, 0x40, reinterpret_cast<uint64_t>(parents), 8);
        put(piece, 0x6C, kCommon, 2);
        skeleton.assign(0x200, 0);
        put(skeleton, 0, reinterpret_cast<uint64_t>(rows), 8);
        put(skeleton, 0x18, reinterpret_cast<uint64_t>(piece.data()), 8);
        put(skeleton, 0x1D0, kCommon, 4);
        put(skeleton, 0x1D4, kTotal, 4);
        put(skeleton, 0x1D8, static_cast<uint64_t>(slots), 4);
        // The block: a place and a turn for each bone, and one without room that all share.
        block.assign(2 * kTotal + 1, Line{});
        map.assign(6 * kTotal + 16, 0);
        for (int i = 0; i < kTotal; ++i) {
            const bool no = slotOf[i] < 0;
            map[16 + 6 * i] = static_cast<uint16_t>(no ? 0x8000 | 8 * kTotal : 8 * i);
            map[16 + 6 * i + 1] = static_cast<uint16_t>(no ? 0x8000 | 8 * kTotal : 8 * i + 4);
        }
        std::memset(&memory[0], 0, 48);
    }
    bool Says(int i) const { return i < people || Animated(i); }
    static bool Animated(int i) { return i < 12 || (i < kCommon && (i - 12) % 8 < 5); }

    uintptr_t Skeleton() const { return reinterpret_cast<uintptr_t>(skeleton.data()); }
    uintptr_t Block() const { return reinterpret_cast<uintptr_t>(block.data()); }
    uintptr_t Map() const { return reinterpret_cast<uintptr_t>(map.data() + 16); }

    /// The animation of this game: it says how its bones are, and nothing of the rest.
    void Animate(double t, float size = 1.0f) {
        for (int i = 0; i < kTotal; ++i) {
            if (slotOf[i] < 0) continue;
            if (!Says(i)) { std::memset(&block[2 * i], 0xFF, 32); continue; }
            const Turn q = restTurn[i] * About(1.0f + i % 3, static_cast<float>(i % 5), 1.0f, size * 0.6f * static_cast<float>(std::sin(t * (1.5 + 0.1 * (i % 7)) + i)));
            Spot at = restAt[i];
            if (i == 1) at.z += size * 0.05f * static_cast<float>(std::sin(t * 6));
            if (const auto away = aside.find(i); away != aside.end()) at = at + away->second;
            std::memcpy(&block[2 * i], &at, 12);
            std::memcpy(&block[2 * i + 1], &q, 16);
        }
    }
    /// What the job of the muscles does here: the others are half of the one that they hang from.
    void Muscles() {
        for (int i = 0; i < kTotal; ++i) {
            if (slotOf[i] < 0 || Says(i)) continue;
            Turn up;
            if (slotOf[parents[i]] >= 0) std::memcpy(&up, &block[2 * parents[i] + 1], 16);
            const Turn half = Between(Turn{}, up, 0.5f);
            std::memcpy(&block[2 * i], &restAt[i], 12);
            std::memcpy(&block[2 * i + 1], &half, 16);
        }
    }
    void Compose() {
        auto* rows = reinterpret_cast<rig::Row*>(memory.data());
        for (int i = 0; i < kTotal; ++i) {
            if (slotOf[i] < 0) continue;
            rig::Row local{};
            Spot at;
            std::memcpy(&at, &block[2 * i], 12);
            std::memcpy(&local.q, &block[2 * i + 1], 16);
            uint32_t no; std::memcpy(&no, &local.q, 4);
            if (no == 0xFFFFFFFFu) { local.q = restTurn[i]; at = restAt[i]; }
            local.at[0] = at.x; local.at[1] = at.y; local.at[2] = at.z;
            for (float& k : local.size) k = 1;
            rows[slotOf[i]] = local;
            const int p = parents[i];
            if (p >= 0 && slotOf[p] >= 0) {
                const rig::Row& up = rows[slots + 1 + slotOf[p]];
                const Spot to = Spot{up.at[0], up.at[1], up.at[2]} + up.q * at;
                local.q = up.q * local.q;
                Settle(local.q);
                local.at[0] = to.x; local.at[1] = to.y; local.at[2] = to.z;
            }
            rows[slots + 1 + slotOf[i]] = local;
        }
    }
    void Frame(double t, float size = 1.0f, Stage& s = TheStage()) {
        Animate(t, size);
        if (Hands* h = s.Teaches(Skeleton())) { uint8_t said[kMostBones]; const int n = s.Note(*h, Skeleton(), Block(), Map(), said, 0); Muscles(); s.Note(*h, Skeleton(), Block(), Map(), said, n); }
        else { s.Write(Skeleton(), Block(), Map()); Muscles(); }
        s.Write(Skeleton(), Block(), Map());
        Compose();
    }
    /// What the game does to a bone once the whole body is in its place, as a hand that goes to a weapon.
    void Pull(int i, Turn by) { auto& r = reinterpret_cast<rig::Row*>(memory.data())[slots + 1 + slotOf[i]]; r.q = by * r.q; }
    Spot Placed(int i) const { const auto& r = reinterpret_cast<const rig::Row*>(memory.data())[slots + 1 + slotOf[i]]; return {r.at[0], r.at[1], r.at[2]}; }
    /// How far its bones are from those of another: on average, and the worst.
    std::pair<double, double> Off(const DollOf& o) const {
        double sum = 0, most = 0; int n = 0;
        for (int i = 0; i < kTotal; ++i) if (slotOf[i] >= 0) { const double d = Apart(Placed(i), o.Placed(i)); sum += d; most = (std::max)(most, d); ++n; }
        return {sum / n, most};
    }

    struct alignas(16) Line { float v[4]{}; };
    const int people;
    int16_t parents[kTotal]{};
    Turn restTurn[kTotal];
    Spot restAt[kTotal];
    std::vector<int16_t> slotOf;
    int slots = 0;
    std::vector<Line> memory, block;
    std::vector<uint8_t> rest, piece, skeleton;
    std::vector<uint16_t> map;
    std::map<int, Spot> aside;  // bones that the animation takes out of their place, as a shoulder that goes up
};
using Doll = DollOf<140, 180>;

}  // namespace scarlett::body
