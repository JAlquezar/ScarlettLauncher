// SPDX-License-Identifier: Apache-2.0
// What a resource gives to a vehicle: its plate, a lock with keys, and its fuel. The first two are states of the vehicle, so whoever arrives
// later has them too, and a vehicle that was made again gets them again. Part of ScriptWorld.h.
#pragma once

namespace scarlett::script {

/// {closed = true, keys = {3, 7}}, written by the server: the doors open only for those players.
inline bool World::ShutForMe(const Bytes& state) const {
    bool closed = false, mine = false;
    try {
        mp::Reader a(state);
        if (!a.NextIsMap()) return false;
        for (size_t n = a.Map(); n > 0; --n) {
            const std::string key = a.Text();
            if (key == "closed") closed = a.Truth();
            else if (key == "keys" && a.NextIsList()) for (size_t k = a.Array(); k > 0; --k) mine = a.Int() == int64_t(self_) || mine;
            else a.Raw();
        }
    } catch (const mp::Error&) { return false; }
    return closed && !mine;
}

inline void World::StepCars() {
    if (now_ < carsAt_) return;
    carsAt_ = now_ + 500;
    std::set<uint32_t> shut;
    const bool papers = game_.Part(live::kPartPapers);
    for (auto b = bags_.lower_bound(kEntityBag); b != bags_.end() && b->first.compare(0, std::strlen(kEntityBag), kEntityBag) == 0; ++b) {
        uint32_t number = 0;
        const auto plate = b->second.find("scarlett:plate"), lock = b->second.find("scarlett:lock");
        if ((plate == b->second.end() && lock == b->second.end()) || !NumberAfter(b->first, kEntityBag, number)) continue;
        const abi::NativeHandle car = game_.EntityOf(number);
        if (!car.IsValid() || !game_.Exists(car)) continue;
        if (plate != b->second.end()) {
            mp::Reader text(plate->second);
            try { if (text.NextIsText()) game_.GivePlate(car, text.Text()); } catch (const mp::Error&) {}
        }
        if (lock == b->second.end() || !papers) continue;
        const bool closed = ShutForMe(lock->second);
        game_.LockCar(car, closed);
        if (closed) shut.insert(number);
    }
    // The state went away with its resource, or that part was switched off: the doors open again.
    for (const uint32_t number : shut) shut_.erase(number);
    OpenCars();
    shut_ = std::move(shut);
}

inline void World::OpenCars() {
    for (const uint32_t number : shut_) if (const abi::NativeHandle car = game_.EntityOf(number); car.IsValid()) game_.LockCar(car, false);
    shut_.clear();
}

inline void World::DefineCars() {
    const auto car = [](const std::vector<detail::Given>& g) { return g.empty() ? int64_t(0) : g[0].AsInt(); };
    // A hundred is full, whatever its tank holds.
    DefineFiveM("GetVehicleFuelLevel", [this, car](Resource&, mp::Reader& a, mp::Writer& out) {
        const double share = game_.FuelOf(EntityAt(car(detail::Flatten(a))));
        out.Array(1).Number(share < 0 ? 0.0 : share * 100.0);
    });
    DefineFiveM("SetVehicleFuelLevel", [this, car](Resource&, mp::Reader& a, mp::Writer& out) {
        const auto g = detail::Flatten(a);
        if (g.size() < 2) throw mp::Error("SetVehicleFuelLevel: a vehicle and how much, from 0 to 100");
        game_.GiveFuel(EntityAt(car(g)), detail::NumberAt(g, 1) / 100.0);
        out.Array(0);
    });
    // The one that the game gave it, for GetVehicleNumberPlateText.
    Define("ScarlettPlateOf", [this, car](Resource&, mp::Reader& a, mp::Writer& out) { out.Array(1).Text(game_.PlateOf(EntityAt(car(detail::Flatten(a))))); });
}

}  // namespace scarlett::script
