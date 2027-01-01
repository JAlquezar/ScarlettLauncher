// SPDX-License-Identifier: Apache-2.0
// Finds the doors of the buildings in the game and asks for what Doors.h decides. The game has them all in one list, by a number that is
// the same in every game, and the ones that are loaded have a part in another list, where their place is.
#pragma once

#include "Doors.h"
#include "GameReads.h"

#include <mutex>
#include <string>

namespace scarlett::doors {

inline constexpr uintptr_t kList = 0x07C22880, kParts = 0x0ABBE2E8, kKind = 0x0633F2B0;
inline constexpr uint32_t kGroup = 0x110, kMostGroups = 4096, kNone = 0x1FFFF;

/// The doors of some groups of the list that are loaded near a place.
/// @return how many, or below zero if it could not be read. `groups` is how many there are
inline int ReadDoors(uintptr_t base, uint32_t from, uint32_t count, float x, float y, float z, float metres, Door* out, int most, uint32_t* groups) noexcept {
    *groups = 0;
    __try {
        const uint32_t all = *reinterpret_cast<const uint32_t*>(base + kList);
        const uintptr_t first = *reinterpret_cast<const uintptr_t*>(base + kList + 8), parts = *reinterpret_cast<const uintptr_t*>(base + kParts);
        if (all == 0 || first < 0x10000 || parts < 0x10000) return 0;
        const uintptr_t items = *reinterpret_cast<const uintptr_t*>(parts);
        const uint32_t size = *reinterpret_cast<const uint32_t*>(parts + 0x08), slots = *reinterpret_cast<const uint32_t*>(parts + 0x0C), mask = *reinterpret_cast<const uint32_t*>(parts + 0x30);
        const uint32_t* used = *reinterpret_cast<const uint32_t* const*>(parts + 0x28);
        if (all > kMostGroups || (all & (all - 1)) != 0 || size != 0x110 || slots > kNone || mask == 0 || items < 0x10000 || reinterpret_cast<uintptr_t>(used) < 0x10000) return -1;
        *groups = all;
        int n = 0;
        for (uint32_t g = from; g < all && g < from + count; ++g) {
            const uint8_t* group = reinterpret_cast<const uint8_t*>(first + uintptr_t(g) * kGroup);
            for (uint32_t i = 0; i < 16 && n < most; ++i) {
                if ((group[i] & 0x80) != 0) continue;
                const uint64_t id = *reinterpret_cast<const uint64_t*>(group + 16 + i * 16);
                const uintptr_t door = *reinterpret_cast<const uintptr_t*>(group + 24 + i * 16);
                if (door < 0x10000) continue;
                const uint32_t part = *reinterpret_cast<const uint32_t*>(door + 0x2C), slot = part & kNone;
                if (slot == kNone || slot >= slots || *reinterpret_cast<const uintptr_t*>(door) != base + kKind || *reinterpret_cast<const uint64_t*>(door + 0x10) != id) continue;
                // The part may have been given to another door since.
                if ((used[slot] & mask) != mask || (used[slot] & 0x07FE0000u) != (part & 0xFFFE0000u)) continue;
                const abi::Vec3 at = game::PlaceOf(reinterpret_cast<const void*>(items + uintptr_t(slot) * size));
                const float dx = at.x - x, dy = at.y - y, dz = at.z - z;
                if (!(dx * dx + dy * dy + dz * dz <= metres * metres)) continue;
                Door& d = out[n++];
                d.id = id;
                d.x = at.x; d.y = at.y; d.z = at.z;
                d.flags = *reinterpret_cast<const uint32_t*>(door + 0x34);
                d.ratio = FromHalf(*reinterpret_cast<const uint16_t*>(door + 0xEA));
            }
        }
        return n;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}

/// The doors around the player. The list is long, so a part of it is read in each frame.
class Book {
public:
    static constexpr uint32_t kGroups = 512;
    static constexpr int kMost = 64;
    static constexpr float kMeters = 60.0f;
    static constexpr uint64_t kEveryMs = 250;

    /// @return whether the whole list has just been read
    bool Step(uintptr_t base, float x, float y, float z, uint64_t now) {
        if (wrong_ || (next_ == 0 && now < nextMs_)) return false;
        if (next_ == 0) { nextMs_ = now + kEveryMs; found_.clear(); }
        Door some[kMost];
        uint32_t groups = 0;
        const int n = ReadDoors(base, next_, kGroups, x, y, z, kMeters, some, kMost, &groups);
        // The game moves the list when it grows: one that went wrong is read again, and not for ever.
        if (n < 0) { next_ = 0; wrong_ = ++failed_ >= 20; return false; }
        found_.insert(found_.end(), some, some + n);
        next_ += kGroups;
        if (next_ < groups) return false;
        next_ = 0;
        failed_ = 0;
        const std::lock_guard<std::mutex> lock(mu_);
        near_ = found_;
        return true;
    }
    std::vector<Door> Near() const { const std::lock_guard<std::mutex> lock(mu_); return near_; }
    bool Wrong() const { return wrong_; }

private:
    std::vector<Door> found_, near_;
    mutable std::mutex mu_;
    uint32_t next_ = 0;
    uint64_t nextMs_ = 0;
    int failed_ = 0;
    bool wrong_ = false;
};

inline Book& TheBook() { static Book b; return b; }

/// What the resources and the server say, and what goes to the server, from one part of the plugin to the other.
class Desk {
public:
    void Say(std::vector<Rule> rules, std::vector<Shared> open, uint32_t self) { const std::lock_guard<std::mutex> lock(mu_); rules_ = std::move(rules); open_ = std::move(open); self_ = self; }
    void Turn(uint64_t id, float ratio) { const std::lock_guard<std::mutex> lock(mu_); if (turns_.size() < 32) turns_.emplace_back(id, ratio); }
    bool Take(Move& out) {
        const std::lock_guard<std::mutex> lock(mu_);
        if (news_.empty()) return false;
        out = news_.front();
        news_.erase(news_.begin());
        return true;
    }

    /// In a turn of a script of the game, as often as there are any.
    void Step(uintptr_t base, bool up, uint64_t now) {
        if (!up && keeper_.Idle()) return;
        if (now < nextMs_) return;
        nextMs_ = now + 12;
        if (ready_ == 0) ready_ = Check(base) ? 1 : -1;
        if (ready_ < 0) return;
        struct Live final : Game {
            uintptr_t base;
            void Flags(uint64_t id, uint32_t select, uint32_t value, uint32_t release) override { game::RequestDoorFlags(base, id, false, select, value, release); }
            void Turn(uint64_t id, float ratio) override { game::SetDoorOpenRatio(base, id, ratio, true, false); }
        } live;
        live.base = base;
        const abi::NativeHandle ped = abi::GetLocalPlayerPed(base);
        if (!ped.IsValid()) return;
        const abi::Vec3 me = abi::GetEntityCoords(base, ped);
        std::vector<std::pair<uint64_t, float>> turns;
        {
            const std::lock_guard<std::mutex> lock(mu_);
            turns.swap(turns_);
            if (!up) { rules_.clear(); open_.clear(); news_.clear(); turns.clear(); }
            keeper_.Want(rules_);
            keeper_.Share(open_, self_);
        }
        for (const auto& [id, ratio] : turns) live.Turn(id, ratio);
        if (!TheBook().Step(base, me.x, me.y, me.z, now)) return;
        std::vector<Move> news;
        keeper_.Step(live, TheBook().Near(), me.x, me.y, me.z, now, news);
        if (!up) return;
        const std::lock_guard<std::mutex> lock(mu_);
        for (Move& m : news) if (news_.size() < 16) news_.push_back(m);
    }
    /// For the log, when it is known.
    const char* State() const { return ready_ == 0 ? nullptr : ready_ < 0 ? "WARNING another build of the game: its doors stay as they are" : TheBook().Wrong() ? "WARNING the list of the doors could not be read" : "the doors of the buildings are read"; }

private:
    static bool Check(uintptr_t base) {
        static constexpr uint8_t list[] = {0x8B, 0x15, 0x84, 0xC0, 0x59, 0x07, 0x85, 0xD2}, first[] = {0x48, 0x8B, 0x05, 0x7A, 0xC0, 0x59, 0x07},
                                 parts[] = {0x48, 0x8B, 0x15, 0xF9, 0x3E, 0x71, 0x05}, place[] = {0xC5, 0xF8, 0x28, 0x40, 0x70}, ratio[] = {0x0F, 0xB7, 0x80, 0xEA, 0x00, 0x00, 0x00};
        return abi::MatchesPrologue(base, 0x006867F6, list, sizeof(list)) && abi::MatchesPrologue(base, 0x00686807, first, sizeof(first)) && abi::MatchesPrologue(base, 0x054AA3E8, parts, sizeof(parts)) &&
               abi::MatchesPrologue(base, 0x003501D6, place, sizeof(place)) && abi::MatchesPrologue(base, 0x03CE131E, ratio, sizeof(ratio));
    }

    std::mutex mu_;
    std::vector<Rule> rules_;
    std::vector<Shared> open_;
    std::vector<Move> news_;
    std::vector<std::pair<uint64_t, float>> turns_;
    uint32_t self_ = 0;
    Keeper keeper_;
    uint64_t nextMs_ = 0;
    int ready_ = 0;
};

inline Desk& TheDesk() { static Desk d; return d; }

}  // namespace scarlett::doors
