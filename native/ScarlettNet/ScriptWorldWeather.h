// SPDX-License-Identifier: Apache-2.0
// The weather, for the resources of FiveM: their names are the ones of GTA V, and here each one gets the one of this game that looks most
// like it. While a resource says what weather there is, the one of the server waits, and the same with the time. Part of ScriptWorld.h.
#pragma once

#include "GameWeather.h"

namespace scarlett::script {

/// Now and for good, or over some seconds.
inline void World::PutWeather(Resource& r, const char* name, double seconds) {
    mp::Writer w;
    w.Array(7).Int(int64_t(weather::HashOf(name))).Bool(true).Bool(true).Bool(seconds > 0).Number(seconds).Bool(false).Bool(false);
    Ask(r, "SetWeatherType", w.Data());
}

inline void World::DefineWeather() {
    const auto meant = [this](Resource& r, const char* who, const std::vector<detail::Given>& g) -> const char* {
        if (g.empty() || g[0].type == detail::Given::Nil) throw mp::Error(std::string(who) + ": the name of a weather");
        const bool text = g[0].type == detail::Given::Text;
        const char* name = text ? weather::Of(g[0].s) : weather::Of(uint32_t(g[0].AsInt()));
        if (!name && r.idle.insert("weather " + detail::TextOf(g[0])).second) Say(r, 1, std::string(who) + ": this game has no weather called " + detail::TextOf(g[0]));
        return name;
    };
    for (const char* name : {"SetWeatherTypeNow", "SetWeatherTypeNowPersist", "SetWeatherTypePersist", "SetWeatherTypeOverTime", "SetWeatherTypeOvertimePersist"})
        DefineFiveM(name, [this, meant, name](Resource& r, mp::Reader& a, mp::Writer& out) {
            const std::vector<detail::Given> g = detail::Flatten(a);
            out.Array(0);
            const char* weather = meant(r, name, g);
            if (!weather) return;
            const double seconds = std::strstr(name, "Over") != nullptr ? std::clamp(detail::NumberAt(g, 1), 0.0, 600.0) : 0.0;
            if (weatherOf_ == 0) game_.HoldWeather(true);
            weatherOf_ = r.instance;
            // The game leaves the one that came little by little when it likes: at the end it is asked for again, for good.
            weatherNext_ = seconds > 0 ? weather : nullptr;
            weatherAt_ = now_ + uint64_t(seconds * 1000);
            PutWeather(r, weather, seconds);
        });
    DefineFiveM("NetworkOverrideClockTime", [this](Resource& r, mp::Reader& a, mp::Writer& out) {
        const std::vector<detail::Given> g = detail::Flatten(a);
        const auto part = [&](size_t i, double most) { return int64_t(std::clamp(detail::NumberAt(g, i), 0.0, most)); };
        if (clockOf_ == 0) game_.HoldClock(true);
        clockOf_ = r.instance;
        Ask(r, "SetClockTime", mp::Writer().Array(4).Int(part(0, 23)).Int(part(1, 59)).Int(part(2, 59)).Bool(false).Data());
        out.Array(0);
    });
    DefineFiveM("NetworkClearClockTimeOverride", [this](Resource&, mp::Reader&, mp::Writer& out) { LeaveClock(clockOf_); out.Array(0); });
    for (const char* name : {"GetPrevWeatherTypeHashName", "GetNextWeatherTypeHashName"})
        DefineFiveM(name, [this, name](Resource& r, mp::Reader&, mp::Writer& out) {
            const Bytes got = Ask(r, name, mp::Writer().Array(0).Take());
            mp::Reader a(got);
            out.Array(1).Int(int32_t(a.Array() != 0 ? weather::ForGtaV(uint32_t(a.Int())) : 0));
        });
}

inline void World::StepWeather() {
    if (!weatherNext_ || now_ < weatherAt_) return;
    const char* name = std::exchange(weatherNext_, nullptr);
    if (Resource* r = Find(weatherOf_)) PutWeather(*r, name, 0);
}

inline void World::LeaveClock(uint32_t instance) {
    if (clockOf_ == 0 || clockOf_ != instance) return;
    clockOf_ = 0;
    game_.HoldClock(false);
}

/// The server says again what weather there is, and what time.
inline void World::ForgetWeather(uint32_t instance) {
    LeaveClock(instance);
    if (weatherOf_ == 0 || weatherOf_ != instance) return;
    weatherOf_ = 0;
    weatherNext_ = nullptr;
    game_.HoldWeather(false);
}

}  // namespace scarlett::script
