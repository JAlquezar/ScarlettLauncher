// SPDX-License-Identifier: Apache-2.0
// The radio of a vehicle: which station, and which song and second that station is playing. There is only one of each station in the
// game, so every vehicle that is on it plays the same. Nearly everything is asked with ordinary functions of the game. Only to choose a
// song there is none, and that is done here with the same steps that the game takes when one of its missions wants a song.
#pragma once

#include "GameCalls.h"

#include <cstdint>
#include <cstring>

#ifndef SCARLETT_FAKE_GAME
#include "CallGuard.h"

#include <atomic>
#endif

namespace scarlett::game {

constexpr uint32_t kRadioOff = 0x077E9145u;     // the name that the game gives to having it turned off
constexpr uint32_t kRadioRandom = 0xEBE23568u;  // any of them: it is not the name of one

/// Zero or kRadioOff turns it off. The game is given what its own menu of the vehicle fills in. The first one is only a place that can be read.
inline void TuneRadio(uintptr_t base, abi::NativeHandle car, uint32_t station) {
    const bool on = station != 0 && station != kRadioOff;
    alignas(16) uint64_t order[8]{};
    static const uint64_t s_nothing[8]{};
    order[0] = reinterpret_cast<uint64_t>(s_nothing);
    order[1] = uint64_t(on ? station : 0) << 32 | 8;
    order[3] = (on ? 1ull : 2ull) << 32;
    order[4] = on ? 1 : 0xFFFFFFFF00000002ull;
    order[5] = on ? 0x0001000100000000ull : 0x00010001FFFFFFFFull;
    order[6] = 0x100;
    SetVehicleRadioStation(base, car, order);
}

#ifdef SCARLETT_FAKE_GAME

inline bool IsRadioStation(uintptr_t base, uint32_t station) { return abi::W(base).stations.count(station) != 0; }
inline uint32_t RadioSongList(uintptr_t base, uint32_t station) { const auto it = abi::W(base).stations.find(station); return it == abi::W(base).stations.end() ? 0 : it->second.list; }
inline bool StartRadioSong(uintptr_t base, uint32_t station, uint32_t list, uint32_t song, float second) { return abi::W(base).StartSong(station, list, song, second); }

#else

namespace detail {

inline constexpr uintptr_t kRadios = 0x0AB5CDF8, kRadioOf = 0x009C9040, kRadioNow = 0x05103000, kRadioSongIn = 0x024607A0, kRadioClock = 0x051D3C40,
                           kRadioOrder = 0x009B2EC0, kRadioEmpty = 0x024303A0, kRadioNext = 0x0245E150, kSoundTable = 0x04DDB100, kSoundOfKind = 0x04E7E0F0;
inline constexpr uint32_t kKindOfList = 0x1C;

inline bool RadioReady(uintptr_t base) {
    static std::atomic<int> s_ready{0};
    const int known = s_ready.load(std::memory_order_acquire);
    if (known != 0) return known > 0;
    struct Seen { uintptr_t at; uint8_t code[14]; };
    static constexpr Seen kSeen[] = {
        {0x04C08E8C, {0x48, 0x8B, 0x0D, 0x65, 0x3F, 0xF5, 0x05, 0xE8, 0xA8, 0x01, 0xDC, 0xFB, 0xC5, 0xC8}},  // where it takes its stations from
        {kRadioOf, {0x56, 0x48, 0x83, 0xEC, 0x20, 0x81, 0xFA, 0x68, 0x35, 0xE2, 0xEB, 0x75, 0x30, 0x48}},
        {kRadioNow, {0xE9, 0x2B, 0x00, 0x00, 0x00, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC}},
        {kRadioSongIn, {0x56, 0x48, 0x83, 0xEC, 0x20, 0x4C, 0x89, 0xC6, 0xE8, 0xF3, 0x00, 0x00, 0x00, 0x48}},
        {kRadioClock, {0xE9, 0x0B, 0x00, 0x00, 0x00, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC}},
        {kRadioOrder, {0x56, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x89, 0xCE, 0xE8, 0x23, 0x00, 0x00, 0x00, 0xC5}},
        {kRadioEmpty, {0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x8D, 0xB1, 0x58, 0x01, 0x00, 0x00}},
        {kRadioNext, {0x41, 0x56, 0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x89, 0xD7, 0x48}},
        {kSoundTable, {0x48, 0x63, 0xC1, 0x48, 0x8D, 0x15, 0x96, 0x32, 0x87, 0x02, 0x48, 0x8B, 0x04, 0xC2}},
        {kSoundOfKind, {0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x45, 0x31, 0xC9, 0x44, 0x89, 0xC7, 0x48}},
    };
    bool ok = true;
    for (const Seen& s : kSeen) ok = ok && abi::MatchesPrologue(base, s.at, s.code, sizeof(s.code));
    s_ready.store(ok ? 1 : -1, std::memory_order_release);
    return ok;
}

struct RadioAsk {
    uintptr_t base = 0;
    uint32_t station = 0, list = 0, song = 0;
    double second = 0;
    bool found = false, done = false;
};

/// Without a song it only says from which list is the one that sounds. Runs guarded: nothing here has anything to clean.
inline void AnswerRadio(void* at) {
    RadioAsk& q = *static_cast<RadioAsk*>(at);
    const auto in = [&](uintptr_t rva) { return q.base + rva; };
    void* const gate = reinterpret_cast<void*>(in(abi::kRvaScriptEntityMutex));
    reinterpret_cast<void(__fastcall*)(void*)>(in(abi::kRvaScriptMutexLock))(gate);
    const uintptr_t all = *reinterpret_cast<const uintptr_t*>(in(kRadios));
    const uintptr_t station = all >= 0x10000 ? reinterpret_cast<uintptr_t(__fastcall*)(uintptr_t, uint32_t)>(in(kRadioOf))(all, q.station) : 0;
    q.found = station != 0;
    if (station != 0 && q.song == 0) {
        const uintptr_t now = reinterpret_cast<uintptr_t(__fastcall*)(uintptr_t)>(in(kRadioNow))(station);
        const uintptr_t list = now != 0 ? *reinterpret_cast<const uintptr_t*>(now + 0x2F0) : 0;
        q.list = list >= 0x10000 ? *reinterpret_cast<const uint32_t*>(list + 8) : 0;
    } else if (station != 0) {
        // It has to be one of that station, and of a list that is open in this game.
        const uintptr_t song = reinterpret_cast<uintptr_t(__fastcall*)(uintptr_t, uint32_t, const uint32_t*)>(in(kRadioSongIn))(station, q.list, &q.song);
        const uintptr_t table = reinterpret_cast<uintptr_t(__fastcall*)(int32_t)>(in(kSoundTable))(2);
        const uintptr_t list = table != 0 ? reinterpret_cast<uintptr_t(__fastcall*)(uintptr_t, uint32_t, uint32_t)>(in(kSoundOfKind))(table, q.list, kKindOfList) : 0;
        const double* const clock = reinterpret_cast<const double*(__fastcall*)(uint16_t)>(in(kRadioClock))(*reinterpret_cast<const uint16_t*>(station + 8));
        if (song != 0 && list != 0 && clock != nullptr) {
            alignas(16) uint8_t order[0x60]{};
            reinterpret_cast<void*(__fastcall*)(void*)>(in(kRadioOrder))(order);
            std::memcpy(order, clock, 8);
            std::memcpy(order + 0x10, &list, 8);
            std::memcpy(order + 0x18, &song, 8);
            std::memcpy(order + 0x38, &q.second, 8);
            reinterpret_cast<void(__fastcall*)(uintptr_t)>(in(kRadioEmpty))(station);
            q.done = reinterpret_cast<uintptr_t(__fastcall*)(uintptr_t, const void*)>(in(kRadioNext))(station, order) != 0;
        }
    }
    reinterpret_cast<void(__fastcall*)(void*)>(in(abi::kRvaScriptMutexUnlock))(gate);
}

inline bool AskRadio(RadioAsk& q) {
    if (q.base == 0 || q.station == 0 || q.station == kRadioOff || q.station == kRadioRandom || !RadioReady(q.base)) return false;
    const uint64_t args[3] = {q.station, q.list, q.song};
    const bool order = q.song != 0;
    return calls::Run(order ? kRadioNext : kRadioNow, &AnswerRadio, &q, args, 3, order) && q.found;
}

}  // namespace detail

/// Whether this game has a station with that name.
inline bool IsRadioStation(uintptr_t base, uint32_t station) {
    detail::RadioAsk q;
    q.base = base; q.station = station;
    return detail::AskRadio(q);
}

/// The list of songs where the one that sounds now comes from, or zero while there is none.
inline uint32_t RadioSongList(uintptr_t base, uint32_t station) {
    detail::RadioAsk q;
    q.base = base; q.station = station;
    return detail::AskRadio(q) ? q.list : 0;
}

/// That station leaves what it was playing and goes on with this song, from that second.
inline bool StartRadioSong(uintptr_t base, uint32_t station, uint32_t list, uint32_t song, float second) {
    if (list == 0 || song == 0 || !(second >= 0.0f && second < 3600.0f)) return false;
    detail::RadioAsk q;
    q.base = base; q.station = station; q.list = list; q.song = song; q.second = second;
    return detail::AskRadio(q) && q.done;
}

#endif

}  // namespace scarlett::game
