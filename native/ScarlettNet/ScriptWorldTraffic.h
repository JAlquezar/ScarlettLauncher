// SPDX-License-Identifier: Apache-2.0
// The cars and the people of the street that a resource of the server has something to do with: to the side of the street, waiting there, and on
// their way again. What they are told arrives as the list of any other character, with a mark. Part of ScriptWorldTasks.h.
#pragma once

namespace scarlett::script {

namespace detail {
/// How it goes to the edge, how much room it leaves there for its own width, and from which one it is the other side of the street.
constexpr double kAsidePace = 7, kAsideRoom = 1.3, kAsideWide = 12, kAsideNear = 5, kBrakes = 6, kStill = 0.6;
constexpr uint64_t kAsideMs = 12000, kAsideStillMs = 4000, kHaltAgainMs = 1500, kHaltedMs = 300;
/// The game holds it for so long. It is asked again before that, so without this plugin nobody stays there for good.
constexpr int64_t kHaltSeconds = 4;
constexpr double kHaltLeast = 3, kWayPace = 14;
}  // namespace detail

/// The edge on its right, where it still has time to stop. The game gives the one of the nearest point of the street, which may be behind it or
/// belong to another street.
inline bool World::EdgeAhead(abi::NativeHandle car, const mp::Vec& at, double speed, mp::Vec& out) {
    const Bytes way = Ask(server_side_, "GetEntityForwardVector", mp::Writer().Array(1).Int(HandleOf(car)).Take());
    mp::Reader w(way);
    if (w.Array() == 0 || !w.NextIsVector()) return false;
    const mp::Vec front = w.Vector();
    const double length = std::hypot(front.x, front.y);
    if (!(length > 0.1)) return false;
    const double fx = front.x / length, fy = front.y / length, least = 6 + speed * speed / detail::kBrakes;
    for (double ahead = least; ahead <= least + 50; ahead += 10) {
        const mp::Vec from{at.x + fx * ahead + fy * 3, at.y + fy * ahead - fx * 3, at.z};
        const Bytes got = Ask(server_side_, "GetPointOnRoadSide", mp::Writer().Array(2).Vector(from).Int(-1).Take());
        mp::Reader a(got);
        if (a.Array() < 2 || !a.Truth() || !a.NextIsVector()) continue;
        const mp::Vec edge = a.Vector();
        const double x = edge.x - at.x, y = edge.y - at.y, front_of = x * fx + y * fy, right = x * fy - y * fx;
        if (front_of < least || right < detail::kAsideRoom || right > detail::kAsideWide || std::abs(edge.z - at.z) > 6) continue;
        out = {edge.x - fy * detail::kAsideRoom, edge.y + fx * detail::kAsideRoom, edge.z};
        return true;
    }
    return false;
}

/// It stays where it is for as long as this is called.
inline void World::HoldCar(Tasking& t, abi::NativeHandle car) {
    if (t.haltAt != 0 && now_ < t.haltAt + detail::kHaltAgainMs) return;
    if (t.haltAt == 0) t.heldAt = now_;
    t.haltAt = now_;
    const double speed = Much("GetEntitySpeed", mp::Writer().Array(1).Int(HandleOf(car)).Take());
    Ask(server_side_, "BringVehicleToHalt", mp::Writer().Array(5).Int(HandleOf(car)).Number((std::max)(detail::kHaltLeast, speed * 0.8)).Int(detail::kHaltSeconds).Bool(false).Bool(false).Take());
}

/// To the side of the street, and there it stops. If there is no side that it can reach, where it is.
inline void World::PullOver(Tasking& t, abi::NativeHandle car) {
    mp::Vec at;
    if (!WhereIs(car, at)) return;
    const int64_t c = HandleOf(car);
    const double speed = Much("GetEntitySpeed", mp::Writer().Array(1).Int(c).Take());
    if (t.order.empty() && t.haltAt == 0) {
        mp::Vec edge;
        t.startAt = now_;
        t.aside = EdgeAhead(car, at, speed, edge);
        if (t.aside) t.to = edge; else Ask(server_side_, "SetBlockingOfNonTemporaryEvents", mp::Writer().Array(2).Int(HandleOf(t.body)).Bool(true).Take());
    }
    if (t.aside) {
        const mp::Vec to = t.to;
        t.aside = detail::Gap(at, to) > detail::kAsideNear && now_ < t.startAt + detail::kAsideMs &&
            Keep(t, "aside", detail::kIsDrive, to, 1, detail::kAsideStillMs, [&](int64_t h) {
                Ask(server_side_, "TaskVehicleDriveToCoord", mp::Writer().Array(9).Int(h).Int(c).Vector(to).Number(detail::kAsidePace).Int(0).Int(0).Int(detail::kDriveAsTraffic).Number(2).Number(-1).Take());
            });
        if (t.aside) return;
    }
    HoldCar(t, car);
    if (speed < detail::kStill && now_ >= t.heldAt + detail::kHaltedMs) t.ended = Tasking::Well;
}

/// The game does not take away somebody who waits. What another script of the game already keeps is not touched, neither now nor afterwards.
inline void World::KeepStreet(uint32_t id, const Tasking& t) {
    Street& s = street_[id];
    const auto keep = [this](abi::NativeHandle& has, abi::NativeHandle now) {
        if (has == now || !game_.Exists(now)) return;
        const int64_t h = HandleOf(now);
        if (Yes("IsEntityAMissionEntity", mp::Writer().Array(1).Int(h).Take())) return;
        Ask(server_side_, "SetEntityAsMissionEntity", mp::Writer().Array(3).Int(h).Bool(true).Bool(true).Take());
        has = now;
    };
    keep(s.body, t.body);
    const abi::NativeHandle ride = EntityAt(Which("GetVehiclePedIsIn", mp::Writer().Array(1).Int(HandleOf(t.body)).Take()));
    if (ride.IsValid()) { s.ride = ride; if (!s.car.IsValid()) keep(s.car, ride); }
}

/// Like any other again. This game sends them on their way if it still moves them: otherwise they would stay there.
inline void World::DropStreet(uint32_t id, const Tasking& t) {
    const auto it = street_.find(id);
    if (it == street_.end()) return;
    const Street s = it->second;
    street_.erase(it);
    const auto one = [this](abi::NativeHandle h) { return mp::Writer().Array(1).Int(HandleOf(h)).Take(); };
    if (game_.Exists(s.ride)) Ask(server_side_, "StopBringingVehicleToHalt", one(s.ride));
    if (game_.Simulates(id) && game_.Exists(t.body) && !Yes("IsEntityDead", one(t.body))) {
        const abi::NativeHandle ride = EntityAt(Which("GetVehiclePedIsIn", one(t.body)));
        const int64_t h = HandleOf(t.body);
        if (!ride.IsValid()) Ask(server_side_, "TaskWanderStandard", mp::Writer().Array(3).Int(h).Number(10).Int(10).Take());
        else if (Which("GetPedInVehicleSeat", mp::Writer().Array(2).Int(HandleOf(ride)).Int(-1).Take()) == h) {
            Ask(server_side_, "SetVehicleEngineOn", mp::Writer().Array(4).Int(HandleOf(ride)).Bool(true).Bool(true).Bool(false).Take());
            Ask(server_side_, "TaskVehicleDriveWander", mp::Writer().Array(5).Int(h).Int(HandleOf(ride)).Number(detail::kWayPace).Int(detail::kDriveAsTraffic).Bool(false).Take());
        }
    }
    for (const abi::NativeHandle h : {s.body, s.car}) if (game_.Exists(h)) Ask(server_side_, "SetEntityAsNoLongerNeeded", one(h));
}

}  // namespace scarlett::script
