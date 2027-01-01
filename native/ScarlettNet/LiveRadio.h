// SPDX-License-Identifier: Apache-2.0
// Two players side by side hear the same song of the same station at the same second. Whoever drives says which one and when it began, in
// the clock of the server, and only again when it changes. There is one of each station in a game and all its vehicles play the same, so
// for each station only one of them is followed: the one where this player sits, or the nearest. The station of whoever drives is theirs.
#pragma once

#include "CarRadio.h"
#include "LiveWire.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <vector>

namespace scarlett::live {

/// @param clock milliseconds of the server, or zero while nobody has told them
inline Radio ReadRadio(uintptr_t base, NativeHandle h, int64_t clock) {
    Radio r;
    if (!game::IsVehicleRadioOn(base, h)) { r.station = game::kRadioOff; return r; }
    r.station = game::GetVehicleRadioStation(base, h);
    if (r.station == game::kRadioRandom) r.station = 0;
    if (r.station == 0 || r.station == game::kRadioOff || clock == 0) return r;
    const uint32_t song = game::GetRadioSong(base, r.station);
    const uint32_t list = song != 0 ? game::RadioSongList(base, r.station) : 0;
    const float second = list != 0 ? game::GetRadioSongTime(base, r.station) : -1.0f;
    if (!(second >= 0.0f && second < 3600.0f)) return r;
    r.list = list;
    r.song = song;
    r.began = static_cast<uint32_t>(clock - static_cast<int64_t>(second * 1000.0f));
    return r;
}

class Radios {
public:
    static constexpr uint64_t kLookMs = 500, kTuneMs = 1200, kAgainMs = 10000, kSongMs = 3000, kMoveMs = 4000;
    static constexpr int kTries = 3;
    static constexpr double kHearMeters = 35.0, kApart = 2.0, kLongest = 3600.0;

    struct One { uint32_t netId = 0; NativeHandle vehicle{}; Radio want; };
    struct Stats { uint32_t tuned = 0, songs = 0, refused = 0, moved = 0; };

    /// @param clock milliseconds of the server, or zero
    /// @param inside the vehicle of this player, and whether they drive it
    void Play(uintptr_t base, uint64_t now, int64_t clock, const abi::Vec3& me, NativeHandle inside, bool driving, const std::vector<One>& cars) {
        if (now < nextMs_) return;
        nextMs_ = now + kLookMs;
        struct Lead { const One* who = nullptr; double rank = 0; };
        std::map<uint32_t, Lead> leads;
        for (const One& o : cars) {
            if (o.want.station == 0 || !o.vehicle.IsValid()) continue;
            Car& c = cars_[o.netId];
            c.seenMs = now;
            if (StationOf(base, o.vehicle) != o.want.station) { Tune(base, now, o, c); continue; }
            c.tries = 0;
            if (o.want.song == 0 || o.want.station == game::kRadioOff) continue;
            const abi::Vec3 at = abi::GetEntityCoords(base, o.vehicle, true);
            const double far_ = std::hypot(std::hypot(double(at.x) - me.x, double(at.y) - me.y), double(at.z) - me.z);
            const double rank = o.vehicle == inside ? -1.0 : far_;
            if (rank > kHearMeters) continue;
            Lead& lead = leads[o.want.station];
            if (lead.who == nullptr || rank < lead.rank) lead = {&o, rank};
        }
        if (driving && inside.IsValid()) leads.erase(StationOf(base, inside));
        if (clock != 0) for (const auto& kv : leads) Follow(base, now, clock, kv.second.who->want);
        for (auto it = cars_.begin(); it != cars_.end();) it = now - it->second.seenMs > 30000 ? cars_.erase(it) : std::next(it);
    }

    void Clear() { cars_.clear(); stations_.clear(); nextMs_ = 0; }
    const Stats& Told() const { return stats_; }

private:
    struct Car { uint32_t station = 0; int tries = 0; uint64_t nextMs = 0, seenMs = 0; };
    struct Station { uint32_t song = 0; int tries = 0; uint64_t nextMs = 0; };

    static uint32_t StationOf(uintptr_t base, NativeHandle h) { return game::IsVehicleRadioOn(base, h) ? game::GetVehicleRadioStation(base, h) : game::kRadioOff; }

    /// Some do not take it, such as one without a radio, and the game also changes it on its own.
    void Tune(uintptr_t base, uint64_t now, const One& o, Car& c) {
        if (c.station != o.want.station) { c.station = o.want.station; c.tries = 0; c.nextMs = 0; }
        if (now < c.nextMs) return;
        c.nextMs = now + (++c.tries < kTries ? kTuneMs : kAgainMs);
        if (o.want.station != game::kRadioOff && !game::IsRadioStation(base, o.want.station)) return;
        game::TuneRadio(base, o.vehicle, o.want.station);
        ++stats_.tuned;
    }

    void Follow(uintptr_t base, uint64_t now, int64_t clock, const Radio& want) {
        const double at = static_cast<int32_t>(static_cast<uint32_t>(clock) - want.began) * 0.001;
        if (at < -kApart || at > kLongest) return;
        Station& s = stations_[want.station];
        if (s.song != want.song) { s.song = want.song; s.tries = 0; }
        if (now < s.nextMs) return;
        const float second = static_cast<float>((std::max)(0.0, at));
        if (game::GetRadioSong(base, want.station) != want.song) {
            if (s.tries >= kTries) return;
            ++s.tries;
            s.nextMs = now + kSongMs;
            ++(game::StartRadioSong(base, want.station, want.list, want.song, second) ? stats_.songs : stats_.refused);
            return;
        }
        s.tries = 0;
        // Near the end the next one is about to begin, and whoever drives says which.
        const float length = game::GetRadioSongLength(base, want.station);
        if ((length > 0.0f && at > length - kApart) || std::fabs(at - game::GetRadioSongTime(base, want.station)) <= kApart) return;
        s.nextMs = now + kMoveMs;
        if (game::SkipRadioToTime(base, want.station, second)) ++stats_.moved;
    }

    std::map<uint32_t, Car> cars_;
    std::map<uint32_t, Station> stations_;
    uint64_t nextMs_ = 0;
    Stats stats_;
};

}  // namespace scarlett::live
