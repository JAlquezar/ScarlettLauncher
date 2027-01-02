// SPDX-License-Identifier: Apache-2.0
// The skeleton of a body inside the game, and the two moments in which a posture can be put on it. Build 1.0.2.1.
//
// The game works out a body in two steps, in threads of its own. First the animation leaves how each bone is turned in a block of
// numbers; a job (0x048B3530) adds to it the muscles, the joints and the clothes, which depend on the rest. Then another one
// (0x04DA5740) puts every bone in its place. A posture put in that block before the first step gets its muscles and its clothes
// from this same game. Far away the first step does not happen, so it is put again before the second.
//
// How the skeleton is laid out was read in the code of the game itself: 0x04DA5A50 gives the parent of a bone, 0x04DA5A80 reads
// one from the block and 0x04DA5740 walks through all of them.
#pragma once

#include "BodyPlay.h"
#ifndef SCARLETT_FAKE_GAME
#include "InlineHook.h"
#endif

#include <atomic>

namespace scarlett::body {

namespace rig {

constexpr uintptr_t kSkeletonOf = 0x04E258A0, kMuscles = 0x048B3530, kCompose = 0x04DA5740;
constexpr uint8_t kSkeletonOfStart[] = {0x56, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x89, 0xCE, 0xE8, 0x43};
constexpr uint8_t kMusclesStart[] = {0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53, 0x48, 0x81, 0xEC, 0xC8, 0x00, 0x00, 0x00};
constexpr uint8_t kComposeStart[] = {0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53, 0x48, 0x81, 0xEC, 0x28, 0x01, 0x00, 0x00};

/// One bone in the memory of the skeleton.
struct Row { Turn q; float at[4]; float size[4]; };
static_assert(sizeof(Row) == 48);

/// What is known of a skeleton. Its rows go under the parent first and in the space of the body afterwards, with one in between.
struct Shape {
    Row* rows = nullptr;
    int common = 0, slots = 0;
    const int16_t* slotOf = nullptr;   // row of each bone, or -1
    const int16_t* parents = nullptr;  // of the common ones
    const uint8_t* rest = nullptr;     // 80 bytes each: turn, place, size
    const Row& Placed(int slot) const { return rows[slots + 1 + slot]; }
};

template <class T> inline T Read(uintptr_t at) { return *reinterpret_cast<const T*>(at); }

/// Only inside of a __try: the skeleton belongs to the game.
inline bool Look(uintptr_t skeleton, Shape& s) {
    if (skeleton < 0x10000) return false;
    const auto rows = Read<uintptr_t>(skeleton), piece = Read<uintptr_t>(skeleton + 0x18);
    s.common = Read<int32_t>(skeleton + 0x1D0);
    const int total = Read<int32_t>(skeleton + 0x1D4);
    s.slots = Read<int32_t>(skeleton + 0x1D8);
    if (rows < 0x10000 || (rows & 15) != 0 || piece < 0x10000 || s.common <= kRoots || s.common > kMostBones || total < s.common || total > 8192 || s.slots <= kRoots || s.slots > total) return false;
    if (Read<uint16_t>(piece + 0x6C) != s.common) return false;
    s.rows = reinterpret_cast<Row*>(rows);
    s.slotOf = reinterpret_cast<const int16_t*>(rows + 48ull * (2ull * s.slots + 1));
    s.parents = reinterpret_cast<const int16_t*>(Read<uintptr_t>(piece + 0x40));
    s.rest = reinterpret_cast<const uint8_t*>(Read<uintptr_t>(piece + 0x28));
    return reinterpret_cast<uintptr_t>(s.parents) >= 0x10000 && reinterpret_cast<uintptr_t>(s.rest) >= 0x10000;
}

/// The same print, the same bones hanging from the same ones: a posture of one is good for the other.
inline uint32_t Print(const Shape& s) {
    uint32_t h = 0x811C9DC5u;
    const auto add = [&](uint32_t v) { h = (h ^ (v & 0xFF)) * 0x01000193u; h = (h ^ (v >> 8 & 0xFF)) * 0x01000193u; };
    add(static_cast<uint32_t>(s.common));
    for (int i = 0; i < s.common; ++i) add(static_cast<uint16_t>(s.parents[i]));
    return h;
}

/// Where the numbers of a bone are in the block, or nothing if the block has no room of its own for it.
struct Places { float* turn = nullptr; float* at = nullptr; };
inline Places Of(uintptr_t block, uintptr_t map, int bone) {
    const auto* m = reinterpret_cast<const uint16_t*>(map + 12ull * bone);
    Places p;
    if ((m[1] & 0x8000) == 0) p.turn = reinterpret_cast<float*>(block + 4ull * m[1]);
    if ((m[0] & 0x8000) == 0) p.at = reinterpret_cast<float*>(block + 4ull * m[0]);
    return p;
}
/// All ones: nobody has said how this bone is, and it stays as at rest.
inline bool Said(const float* v) { uint32_t u; std::memcpy(&u, v, 4); return u != 0xFFFFFFFFu; }

namespace detail {
/// The rows are copied first, and looked at again afterwards: a thread of the game may be writing them.
inline int Copy(uintptr_t skeleton, Row* rows, int16_t* slotOf, int16_t* parents, Spot* rest, uint32_t* print, int* slots, int* common) noexcept {
    __try {
        Shape s;
        if (!Look(skeleton, s)) return 0;
        const size_t n = static_cast<size_t>((std::min)(s.slots, kMostBones));
        std::memcpy(rows, s.rows + s.slots + 1, n * sizeof(Row));
        std::memcpy(slotOf, s.slotOf, sizeof(int16_t) * s.common);
        std::memcpy(parents, s.parents, sizeof(int16_t) * s.common);
        for (int i = 0; i < s.common; ++i) std::memcpy(&rest[i], s.rest + 80ull * i + 16, sizeof(Spot));
        *print = Print(s);
        *slots = static_cast<int>(n);
        *common = s.common;
        for (size_t i = 0; i < n; i += n / 12 + 1) if (std::memcmp(&rows[i], s.rows + s.slots + 1 + i, 28) != 0) return 2;
        return 1;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
}  // namespace detail

/// Reads how a body is now: each bone under its parent. Of the game thread.
/// @returns 1 good, 0 it has no skeleton to read, 2 somebody was writing it, -1 it failed
inline int ReadBody(uintptr_t skeleton, Body& out) {
    static Row rows[kMostBones];
    static int16_t slotOf[kMostBones], parents[kMostBones];
    int slots = 0, common = 0;
    int got = detail::Copy(skeleton, rows, slotOf, parents, out.rest.data(), &out.rig, &slots, &common);
    if (got == 2) got = detail::Copy(skeleton, rows, slotOf, parents, out.rest.data(), &out.rig, &slots, &common);
    if (got != 1) return got;
    out.bones = common;
    out.reach.fill(0.0f);
    const auto placed = [&](int bone) { return bone >= 0 && bone < common && slotOf[bone] >= 0 && slotOf[bone] < slots ? &rows[slotOf[bone]] : nullptr; };
    for (int i = 0; i < common; ++i) {
        const Row* me = placed(i);
        const Row* up = parents[i] < i ? placed(parents[i]) : nullptr;
        out.turn[i] = Turn{};
        out.at[i] = out.rest[i];
        if (me == nullptr) { if (i < kRoots) return 0; continue; }
        Turn mine = me->q;
        const Spot at{me->at[0], me->at[1], me->at[2]};
        if (!Settle(mine) || !Finite(at)) { if (i < kRoots) return 0; continue; }
        if (up == nullptr) { out.turn[i] = mine; out.at[i] = at; continue; }
        Turn over = up->q;
        if (!Settle(over)) continue;
        out.turn[i] = Back(over) * mine;
        Settle(out.turn[i]);
        out.at[i] = Back(over) * (at - Spot{up->at[0], up->at[1], up->at[2]});
        int p = parents[i];
        for (int hops = 0; p >= 0 && p < common && hops < 64; ++hops) {
            if (const Row* a = placed(p)) {
                const float d = Apart(at, Spot{a->at[0], a->at[1], a->at[2]});
                if (d < 4.0f) out.reach[p] = (std::max)(out.reach[p], d);
            }
            p = parents[p] < p ? parents[p] : -1;
        }
    }
    return 1;
}

/// How a skeleton is at rest, for whoever wants to put something of their own on it.
inline bool ReadRest(uintptr_t skeleton, int& common, int16_t* parents, Turn* turn, Spot* at) noexcept {
    __try {
        Shape s;
        if (!Look(skeleton, s)) return false;
        common = s.common;
        for (int i = 0; i < s.common; ++i) {
            parents[i] = s.parents[i];
            std::memcpy(&turn[i], s.rest + 80ull * i, sizeof(Turn));
            std::memcpy(&at[i], s.rest + 80ull * i + 16, sizeof(Spot));
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

}  // namespace rig

/// Who says how each bone of a skeleton is: an animation, or the game working it out from the others. What the game works out is
/// neither sent nor written: each game does it again, and written from outside it breaks the clothes.
class Hands {
public:
    static constexpr int kLooks = 60;  // six or so each frame, each with other bones
    static constexpr int8_t kSure = 64;

    void Start(uint32_t rig, int bones) {
        if (rig == rig_.load(std::memory_order_relaxed) && bones == bones_.load(std::memory_order_relaxed)) return;
        bones_.store(0, std::memory_order_release);
        for (auto& s : score_) s.store(0, std::memory_order_relaxed);
        looks_.store(0, std::memory_order_relaxed);
        rig_.store(rig, std::memory_order_relaxed);
        bones_.store(bones, std::memory_order_release);
    }
    bool Is(uint32_t rig, int bones) const { return rig == rig_.load(std::memory_order_relaxed) && bones == bones_.load(std::memory_order_relaxed); }
    /// @param before it had been said when the game began to work out the rest
    void Saw(int bone, bool before) {
        auto& s = score_[bone];
        int8_t was = s.load(std::memory_order_relaxed), is;
        // One time that the game does it weighs as much as many of the animation: a body on the ground has its arms worked out for
        // a while, and once an animation has them again, and keeps them, they are of the animation.
        do is = before ? static_cast<int8_t>((std::min)(+kSure, was == 0 ? +kSure : was + 1)) : static_cast<int8_t>(-kSure);
        while (!s.compare_exchange_weak(was, is, std::memory_order_relaxed));
    }
    void Looked() { looks_.fetch_add(1, std::memory_order_relaxed); }
    int Bones() const { return bones_.load(std::memory_order_acquire); }
    bool Known() const { return looks_.load(std::memory_order_relaxed) >= kLooks; }
    bool Animated(int bone) const { return score_[bone].load(std::memory_order_relaxed) > 0; }

private:
    std::atomic<uint32_t> rig_{0};
    std::atomic<int> bones_{0}, looks_{0};
    std::array<std::atomic<int8_t>, kMostBones> score_{};
};

/// The postures that the threads of the game have to put, and on which skeletons. The thread of the scripts leaves them here in
/// each frame. Nobody waits for anybody.
class Stage {
public:
    static constexpr int kBodies = 80, kSchools = 12, kLessonFrames = 60;
    /// What is known of a body is put together from many messages, so it has more bones than the ones that fit in one.
    static constexpr int kMostWorn = 512;

    struct Posture {
        float weight = 0;
        int common = 0, joints = 0, shifts = 0;
        uint16_t bone[kMostWorn]{};
        bool inPlace[kMostWorn]{};  // its player has it where the skeleton has it at rest
        Turn turn[kMostWorn]{};
        uint16_t shifted[kMostShifts]{};
        Spot at[kMostShifts]{};
    };

    // ---- Thread of the scripts

    /// @returns false when there are already too many
    bool Put(uintptr_t skeleton, int common, const Shown& s) {
        Seat* mine = nullptr;
        for (Seat& seat : seats_) if (seat.skeleton.load(std::memory_order_relaxed) == skeleton) { mine = &seat; break; }
        const bool fresh = mine == nullptr;
        if (fresh) for (Seat& seat : seats_) if (seat.skeleton.load(std::memory_order_relaxed) == 0) { mine = &seat; break; }
        if (mine == nullptr) return false;
        const uint32_t next = mine->ready.load(std::memory_order_relaxed) + 1;
        Posture& p = mine->page[next % 3];
        p.weight = s.weight;
        p.common = common;
        p.joints = p.shifts = 0;
        // A bone that is out of its place is told, so one that is not told is in its place. With more of them than can be told, that
        // is only sure of the long ones, which go first.
        const bool all = s.shifts.size() < static_cast<size_t>(kMostShifts);
        for (const Joint& j : s.joints) {
            if (j.bone >= common || p.joints >= kMostWorn) continue;
            const bool out = std::any_of(s.shifts.begin(), s.shifts.end(), [&](const Shift& t) { return t.bone == j.bone; });
            p.bone[p.joints] = j.bone;
            p.inPlace[p.joints] = !out && j.bone >= 2 && (all || j.fine);
            p.turn[p.joints++] = j.turn;
        }
        for (const Shift& t : s.shifts) if (t.bone < common && p.shifts < kMostShifts && Finite(t.at)) { p.shifted[p.shifts] = t.bone; p.at[p.shifts++] = t.at; }
        mine->ready.store(next, std::memory_order_release);
        mine->seen = true;
        if (fresh) mine->skeleton.store(skeleton, std::memory_order_release);
        return true;
    }
    void Begin() { for (Seat& seat : seats_) seat.seen = false; }
    /// Whoever was not put in this frame has no posture any more.
    void End() {
        int n = 0;
        uint64_t marks = 0;
        for (Seat& seat : seats_) {
            if (!seat.seen && seat.skeleton.load(std::memory_order_relaxed) != 0) seat.skeleton.store(0, std::memory_order_release);
            if (const uintptr_t k = seat.skeleton.load(std::memory_order_relaxed); k != 0) { ++n; marks |= Mark(k); }
        }
        marks_.store(marks, std::memory_order_release);
        taken_.store(n, std::memory_order_release);
        ++frame_;
        int watched = 0;
        for (School& s : schools_) {
            if (s.skeleton.load(std::memory_order_relaxed) == 0) continue;
            if (frame_ - s.frame > kLessonFrames) s.skeleton.store(0, std::memory_order_release); else ++watched;
        }
        watched_.store(watched, std::memory_order_release);
    }
    void Clear() {
        Begin();
        for (School& s : schools_) s.skeleton.store(0, std::memory_order_release);
        End();
        own_.store(0, std::memory_order_release);
    }
    /// Our own body: from it is learnt who says how each bone is, while nothing is put on it.
    void Learn(uintptr_t skeleton, uint32_t print, int common) { hands_.Start(print, common); own_.store(skeleton, std::memory_order_release); }
    const Hands& Who() const { return hands_; }
    /// The same from a character that this game moves. All the ones with the same skeleton teach the same.
    /// @returns nothing when there are already too many different ones
    const Hands* Watch(uintptr_t skeleton, uint32_t print, int common) {
        if (hands_.Is(print, common) && hands_.Known()) return &hands_;
        School *mine = nullptr, *oldest = &schools_[0];
        for (School& s : schools_) {
            if (s.hands.Is(print, common)) { mine = &s; break; }
            if (s.frame < oldest->frame) oldest = &s;
        }
        if (mine == nullptr) {
            if (oldest->frame != 0 && oldest->frame == frame_) return nullptr;
            mine = oldest;
            mine->skeleton.store(0, std::memory_order_release);
            mine->hands.Start(print, common);
        }
        mine->frame = frame_;
        if (mine->skeleton.exchange(skeleton, std::memory_order_acq_rel) == 0) watched_.fetch_add(1, std::memory_order_release);
        return &mine->hands;
    }

    int Taken() const { return taken_.load(std::memory_order_relaxed); }
    uint32_t Written() const { return written_.load(std::memory_order_relaxed); }
    bool Broken() const { return broken_.load(std::memory_order_relaxed); }

    // ---- Threads of the game

    bool Idle() const { return broken_.load(std::memory_order_relaxed) || (taken_.load(std::memory_order_acquire) == 0 && own_.load(std::memory_order_relaxed) == 0 && watched_.load(std::memory_order_relaxed) == 0); }

    void Write(uintptr_t skeleton, uintptr_t block, uintptr_t map) noexcept {
        if (taken_.load(std::memory_order_acquire) == 0 || (marks_.load(std::memory_order_relaxed) & Mark(skeleton)) == 0) return;
        for (const Seat& seat : seats_) {
            if (seat.skeleton.load(std::memory_order_acquire) != skeleton) continue;
            // It goes straight to its place: a copy of it would be too much for the stack of a thread that is not ours. Whoever was
            // stopped for two whole frames in the middle of it puts it again.
            for (int tries = 0; tries < kTries; ++tries) {
                const uint32_t was = seat.ready.load(std::memory_order_acquire);
                if (!WriteOn(skeleton, block, map, seat.page[was % 3])) { broken_.store(true, std::memory_order_relaxed); return; }
                std::atomic_thread_fence(std::memory_order_acquire);
                if (seat.ready.load(std::memory_order_relaxed) - was < 2) break;
            }
            written_.fetch_add(1, std::memory_order_relaxed);
            return;
        }
    }
    /// What is learnt from this skeleton, or nothing when it is one of those that get a posture: a movement of a resource goes on our own body too.
    Hands* Teaches(uintptr_t skeleton) {
        if (skeleton == 0) return nullptr;
        if (taken_.load(std::memory_order_acquire) != 0 && (marks_.load(std::memory_order_relaxed) & Mark(skeleton)) != 0)
            for (const Seat& seat : seats_) if (seat.skeleton.load(std::memory_order_acquire) == skeleton) return nullptr;
        if (own_.load(std::memory_order_acquire) == skeleton) return &hands_;
        if (watched_.load(std::memory_order_acquire) == 0) return nullptr;
        for (School& s : schools_) if (s.skeleton.load(std::memory_order_acquire) == skeleton) return &s.hands;
        return nullptr;
    }
    /// @param said one for each bone. Before the game works the rest out it is filled, and afterwards it is compared.
    /// @param n zero before, and afterwards what it gave before
    int Note(Hands& hands, uintptr_t skeleton, uintptr_t block, uintptr_t map, uint8_t* said, int n) noexcept {
        const bool after = n != 0;
        if (!after) n = hands.Bones();
        __try {
            if (rig::Read<int32_t>(skeleton + 0x1D0) != n) return 0;  // another body took its place
            for (int i = 0; i < n; ++i) {
                const rig::Places p = rig::Of(block, map, i);
                const bool is = p.turn != nullptr && rig::Said(p.turn);
                if (!after) said[i] = is ? 1 : 0;
                else if (is) hands.Saw(i, said[i] != 0);
            }
        } __except (EXCEPTION_EXECUTE_HANDLER) { broken_.store(true, std::memory_order_relaxed); return 0; }
        if (after) hands.Looked();
        return n;
    }

private:
    static constexpr int kTries = 32;
    struct Seat {
        std::atomic<uintptr_t> skeleton{0};
        std::atomic<uint32_t> ready{0};
        bool seen = false;
        Posture page[3];
    };
    struct School { std::atomic<uintptr_t> skeleton{0}; uint64_t frame = 0; Hands hands; };
    static uint64_t Mark(uintptr_t skeleton) { return 1ull << ((skeleton >> 4 ^ skeleton >> 10 ^ skeleton >> 16) & 63); }

    /// @param p somebody may be writing on it: no number of it is taken for good without looking at it
    static bool WriteOn(uintptr_t skeleton, uintptr_t block, uintptr_t map, const Posture& p) noexcept {
        const float weight = p.weight;
        if (!(weight > 0)) return true;
        __try {
            const int common = rig::Read<int32_t>(skeleton + 0x1D0);
            if (common != p.common || common > kMostBones) return true;
            const auto rest = rig::Read<uintptr_t>(rig::Read<uintptr_t>(skeleton + 0x18) + 0x28);
            const int joints = (std::min)(p.joints, kMostWorn), shifts = (std::min)(p.shifts, kMostShifts);
            for (int i = 0; i < joints; ++i) {
                const int bone = p.bone[i];
                if (bone >= common) continue;
                const rig::Places to = rig::Of(block, map, bone);
                if (to.turn != nullptr) {
                    Turn q = p.turn[i];
                    if (weight < 1.0f) {
                        Turn was;
                        std::memcpy(&was, to.turn, sizeof(was));
                        if (!rig::Said(to.turn) || !Settle(was)) continue;  // without something to come from it would appear all at once
                        q = Between(was, q, weight);
                    }
                    std::memcpy(to.turn, &q, sizeof(q));
                }
                // The animation of this game may have taken it out of its place: a shoulder that goes up with a weapon, under an arm that hangs.
                if (p.inPlace[i]) Place(to.at, AtRest(rest, bone), weight);
            }
            for (int i = 0; i < shifts; ++i) {
                const int bone = p.shifted[i];
                if (bone >= common) continue;
                float* const to = rig::Of(block, map, bone).at;
                if (to == nullptr || !rig::Said(to)) continue;
                Spot from, at = p.at[i];
                if (bone < 2) std::memcpy(&from, to, sizeof(from)); else from = AtRest(rest, bone);
                // Nobody may stretch a body: the first ones carry it, and the rest move a hand's breadth at the most.
                if (!Finite(from) || !(Apart(from, at) <= (bone < 2 ? kMostShift : 0.35f))) { if (bone < 2) continue; at = from; }
                Place(to, at, weight);
            }
            return true;
        } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    }
    static Spot AtRest(uintptr_t rest, int bone) { Spot at; std::memcpy(&at, reinterpret_cast<const void*>(rest + 80ull * bone + 16), sizeof(at)); return at; }
    /// A bone whose place nobody has said is at rest already.
    static void Place(float* to, Spot at, float weight) {
        if (to == nullptr || !rig::Said(to)) return;
        if (weight < 1.0f) {
            Spot was;
            std::memcpy(&was, to, sizeof(was));
            if (!Finite(was)) return;
            at = Between(was, at, weight);
        }
        std::memcpy(to, &at, sizeof(at));
    }

    Seat seats_[kBodies];
    Hands hands_;
    School schools_[kSchools];
    uint64_t frame_ = 1;
    std::atomic<int> watched_{0};
    std::atomic<uintptr_t> own_{0};
    std::atomic<int> taken_{0};
    std::atomic<uint64_t> marks_{0};
    std::atomic<uint32_t> written_{0};
    std::atomic<bool> broken_{false};
};

/// Made when it is needed: as a variable of the plugin its two megabytes would travel in every download.
inline Stage& TheStage() { static Stage* const s = new Stage; return *s; }

#ifndef SCARLETT_FAKE_GAME

/// Our functions in front of the two of the game.
class BodyHooks {
public:
    /// @returns whether both are there. Another build, or somebody else's hook: nothing is touched, and copies move as before.
    static bool Install(uintptr_t base) {
        if (state_ != 0) return state_ > 0;
        state_ = -1;
        auto* muscles = reinterpret_cast<uint8_t*>(base + rig::kMuscles);
        auto* compose = reinterpret_cast<uint8_t*>(base + rig::kCompose);
        if (!Same(muscles, rig::kMusclesStart, sizeof(rig::kMusclesStart)) || !Same(compose, rig::kComposeStart, sizeof(rig::kComposeStart))) return false;
        if (!onMuscles_.Install(muscles, rig::kMusclesStart, sizeof(rig::kMusclesStart), reinterpret_cast<void*>(&OnMuscles), reinterpret_cast<void**>(&muscles_))) return false;
        if (!onCompose_.Install(compose, rig::kComposeStart, sizeof(rig::kComposeStart), reinterpret_cast<void*>(&OnCompose), reinterpret_cast<void**>(&compose_))) return false;
        state_ = 1;
        return true;
    }
    static bool There() { return state_ > 0; }

private:
    using MusclesFn = uint64_t(__fastcall*)(uintptr_t job);
    using ComposeFn = uint64_t(__fastcall*)(uintptr_t skeleton, uintptr_t block, uintptr_t map, uintptr_t rest);

    static bool Same(const uint8_t* at, const uint8_t* want, size_t n) noexcept {
        __try { return std::memcmp(at, want, n) == 0; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    }
    /// What the job is about: 0x048B3530 reads the same.
    static bool Parts(uintptr_t job, uintptr_t* skeleton, uintptr_t* block, uintptr_t* map) noexcept {
        __try {
            *block = rig::Read<uintptr_t>(job + 0x28);
            const auto body = rig::Read<uintptr_t>(job + 0x40), at = rig::Read<uintptr_t>(job + 0x48);
            if (*block < 0x10000 || body < 0x10000 || at < 0x10000) return false;
            const auto table = rig::Read<uintptr_t>(at);
            *skeleton = rig::Read<uintptr_t>(body + 0x40);
            *map = table + 0x20;
            return table >= 0x10000 && *skeleton >= 0x10000;
        } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    }
    static uint64_t __fastcall OnMuscles(uintptr_t job) {
        Stage& s = TheStage();
        uintptr_t skeleton = 0, block = 0, map = 0;
        if (s.Idle() || !Parts(job, &skeleton, &block, &map)) return muscles_(job);
        Hands* hands = s.Teaches(skeleton);
        if (hands == nullptr) { s.Write(skeleton, block, map); return muscles_(job); }
        uint8_t said[kMostBones];
        const int n = s.Note(*hands, skeleton, block, map, said, 0);
        const uint64_t r = muscles_(job);
        if (n != 0) s.Note(*hands, skeleton, block, map, said, n);
        return r;
    }
    static uint64_t __fastcall OnCompose(uintptr_t skeleton, uintptr_t block, uintptr_t map, uintptr_t rest) {
        Stage& s = TheStage();
        if (!s.Idle() && block >= 0x10000 && map >= 0x10000) s.Write(skeleton, block, map);
        return compose_(skeleton, block, map, rest);
    }

    static inline hook::InlineHook onMuscles_, onCompose_;
    static inline MusclesFn muscles_ = nullptr;
    static inline ComposeFn compose_ = nullptr;
    static inline int state_ = 0;
};

#endif

}  // namespace scarlett::body
