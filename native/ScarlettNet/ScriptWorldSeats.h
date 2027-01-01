// SPDX-License-Identifier: Apache-2.0
// The seats that the city already has: its benches, its chairs, its bars. The game keeps where each one is and which way it looks, so the character
// walks to it and sits as the people of the street do. The server says whose each one is, so that two players do not sit in the same one. The others
// see it as any other scene that somebody does. Part of ScriptWorld.h.
#pragma once

namespace scarlett::script {

namespace detail {
/// The scenes with which the map marks where somebody sits, and where somebody leans. The numbers are of the list of Kerosene (NOTICE.md).
inline constexpr uint32_t kSeats[] = {
    0xD764A948u, 0x4867E9C3u, 0xF78A278Du, 0xF8E3AE4Cu, 0x866C9F36u, 0x051AB0CFu, 0x1A1B46E1u, 0x7CFBB958u, 0x695765E2u, 0xA6268CB2u,
    0x59BAD196u, 0x9A6ED19Fu, 0xFFF5890Du, 0xD7AD7599u, 0xD5927BBCu, 0xDC451547u, 0x3168E410u, 0xCE2530B4u, 0x037D369Fu, 0x27CE4DE8u,
    0x3E5C6B0Du, 0x0B55B37Fu, 0x168CA99Eu, 0xA8D07DD7u, 0x1EDC8D07u, 0x1E0970E9u, 0x84BD61F5u, 0x6AA8ED08u, 0xCAC616B9u, 0x1A751DE6u,
    0xE82C6C29u, 0xEB212A8Au, 0x19F36889u, 0x3A7AD3F6u, 0x669B3160u, 0xBC6C3E39u, 0xCEDDB381u, 0xE6D08502u, 0x6E4D81EEu, 0x29CA37CCu,
    0xDCB81ADDu, 0x966C6544u, 0xE401DEB2u, 0x3934354Au, 0xC0364B35u, 0x780C425Au, 0x8236B885u, 0xEAAF851Au, 0x2FDE02CFu, 0x63B38A36u,
    0x1A57D6C6u, 0x5622E470u, 0x0448E566u, 0x59F60C58u};
inline constexpr uint32_t kLeans[] = {
    0x22244739u, 0xCC6AFF08u, 0x2F3D3F3Fu, 0x81F4EF45u, 0xED4A0E06u, 0xE713B2CAu, 0xD123DC52u, 0xA6E5EC27u, 0xF9AB6F11u, 0xE947F606u,
    0x6BBA8379u, 0xDA9A5D5Du, 0x9543A08Eu, 0xAA84BF09u, 0xA45F2C99u, 0xAAB38CF3u, 0xC5B2C76Au, 0x8B90CC21u, 0xEDFDA589u, 0xCFCF7AA5u,
    0x45E20082u};
constexpr double kSeatUsual = 6, kSeatMost = 15, kSeatSame = 0.45, kSeatStorey = 1.6, kSeatThere = 1.5, kSeatMoves = 0.3;
constexpr uint64_t kSeatLookMs = 100, kSeatAnswerMs = 4000, kSeatGoMs = 25000, kSeatStuckMs = 4000, kSeatLostMs = 1000;
constexpr size_t kSeatScenes = 64;
}  // namespace detail

/// Somebody else has that one: what the server said of each player.
inline bool World::SeatTaken(const mp::Vec& at) {
    const int64_t here = Dimension();
    for (const auto& [bag, values] : bags_) {
        uint32_t number = 0;
        const auto v = values.find("scarlett:seat");
        if (v == values.end() || !NumberAfter(bag, kPlayerBag, number) || number == self_) continue;
        try {
            mp::Reader a(v->second);
            if (a.NextIsNil() || a.Array() != 4) continue;
            a.Int();
            if (!a.Truth()) continue;
            const mp::Vec has = a.Vector();
            if (a.Int() == here && detail::Gap(has, at) < detail::kSeatSame) return true;
        } catch (const mp::Error&) {}
    }
    return false;
}

/// The nearest one of that scene. Zero is any scene, and so is for the game one that it does not know.
inline bool World::SeatAt(uint32_t scene, const mp::Vec& from, double metres, bool free, Seat& out) {
    out.point = Which("FindScenarioOfTypeHash", mp::Writer().Array(5).Vector(from).Int(scene).Number(metres).Bool(free).Bool(false).Take());
    if (out.point == 0) return false;
    const Bytes one = mp::Writer().Array(1).Int(out.point).Take();
    const Bytes where = Ask(server_side_, "GetScenarioPointCoords", one);
    mp::Reader a(where);
    if (a.Array() == 0 || !a.NextIsVector()) return false;
    out.at = a.Vector();
    out.heading = Much("GetScenarioPointHeading", one);
    out.scene = uint32_t(Which("GetScenarioPointType", one));
    return true;
}

/// Whether the game knows that scene: if not, it answers the same as for any.
inline bool World::KnowsSeat(uint32_t scene, const Seat& found) {
    if (found.scene == scene) return true;
    const auto was = seatScenes_.find(scene);
    if (was != seatScenes_.end()) return was->second;
    bool knows = false;
    for (const auto& [x, y] : {std::pair{0, 0}, std::pair{40, 0}, std::pair{-40, 0}, std::pair{0, 40}, std::pair{0, -40}}) {
        const mp::Vec from{found.at.x + x, found.at.y + y, found.at.z};
        Seat one, any;
        const bool is = SeatAt(scene, from, 60, false, one), some = SeatAt(0, from, 60, false, any);
        if (is != some || (is && one.point != any.point) || (is && one.scene == scene)) { knows = true; break; }
    }
    if (seatScenes_.size() > 512) seatScenes_.clear();
    return seatScenes_[scene] = knows;
}

/// The nearest free one. The game only gives one for each search, so behind one that is taken it looks around it.
inline bool World::FindSeat(const mp::Vec& from, double metres, const std::vector<uint32_t>& scenes, Seat& best) {
    Seat any;
    if (!SeatAt(0, from, metres, false, any)) return false;
    double away = metres + 0.01;
    const auto look = [&](uint32_t scene, const mp::Vec& at, double reach, Seat& seen) {
        bool some = false;
        for (const bool free : {true, false}) {
            Seat s;
            if (!SeatAt(scene, at, reach, free, s) || !KnowsSeat(scene, s)) continue;
            seen = s;
            some = true;
            if (std::abs(s.at.z - from.z) > detail::kSeatStorey || SeatTaken(s.at)) continue;
            if (!free) {
                const int64_t who = Which("GetPedUsingScenarioPoint", mp::Writer().Array(1).Int(s.point).Take());
                if (who != 0 && !(EntityAt(who) == game_.LocalPed())) continue;
            }
            if (const double gap = detail::Gap(s.at, from); gap < away) { away = gap; best = s; }
            return std::pair{true, true};
        }
        return std::pair{some, false};
    };
    for (const uint32_t scene : scenes) {
        Seat seen;
        const auto [some, good] = look(scene, from, metres, seen);
        if (!some || good) continue;
        const mp::Vec around = seen.at;
        for (const double reach : {1.4, 4.0}) for (int i = 0; i < 8; ++i) {
            const double turn = i * 0.785398163;
            Seat other;
            look(scene, {around.x + std::cos(turn) * (reach + 0.1), around.y + std::sin(turn) * (reach + 0.1), from.z}, reach, other);
        }
    }
    return away <= metres;
}

inline void World::SayToServer(const char* name, Bytes data) {
    Message m;
    m.kind = MessageKind::ClientEvent;
    m.name = name;
    m.data = std::move(data);
    Send(m);
}

/// It is over, or it could not be: the resources know it, and the server gives the seat to the next one.
inline void World::EndSeat(const char* what, const std::string& why, bool stand, bool quick) {
    if (sits_.is == Sits::No) return;
    const Sits was = std::exchange(sits_, Sits{});
    SayToServer("scarlett:seatAsked", mp::Writer().Array(2).Int(was.number).Bool(false).Take());
    if (stand && was.is != Sits::Asked && game_.Exists(was.body) && was.body == game_.LocalPed())
        Ask(server_side_, "ClearPedTasks", mp::Writer().Array(2).Int(HandleOf(was.body)).Bool(!quick).Take());
    Emit("scarlett:seat", mp::Writer().Array(3).Text(what).Vector(was.seat.at).Text(why).Take());
}

inline void World::StepSeat() {
    if (sits_.is == Sits::No || now_ < seatAt_) return;
    seatAt_ = now_ + detail::kSeatLookMs;
    bool said = false, mine = false;
    std::string why;
    try {
        const Bytes bag = BagGet(kPlayerBag + std::to_string(self_), "scarlett:seat"); if (mp::Reader a(bag); !a.NextIsNil()) {
            const size_t n = a.Array();
            said = a.Int() == sits_.number;
            mine = a.Truth();
            if (!mine && n > 2) why = a.Text();
        }
    } catch (const mp::Error&) { said = false; }
    const abi::NativeHandle me = game_.LocalPed();
    const Bytes body = mp::Writer().Array(1).Int(HandleOf(me)).Take();
    mp::Vec at;
    if (!WhereIs(me, at) || Yes("IsEntityDead", body)) return EndSeat("failed", "dead", false, true);
    const auto start = [&] {
        sits_.body = me;
        sits_.was = at;
        sits_.movedAt = now_;
        Ask(server_side_, "TaskUseScenarioPoint", mp::Writer().Array(11).Int(HandleOf(me)).Int(sits_.seat.point).Int(0).Int(-1).Bool(true).Bool(false).Int(0).Bool(false).Number(-1).Bool(false).Bool(false).Take());
    };
    if (sits_.is == Sits::Asked) {
        if (!said) { if (now_ >= sits_.since + detail::kSeatAnswerMs) EndSeat("failed", "no answer", false, true); return; }
        if (!mine) return EndSeat("failed", why, false, true);
        sits_.is = Sits::Going;
        sits_.since = now_;
        return start();
    }
    if (!said || !mine) return EndSeat("left", "server", true, false);
    if (!(sits_.body == me)) return EndSeat("left", "body", false, true);
    const bool close = detail::Gap(at, sits_.seat.at) < detail::kSeatThere;
    const bool sits = Yes("IsPedUsingThisScenario", mp::Writer().Array(2).Int(HandleOf(me)).Int(sits_.seat.point).Take())
        || (now_ >= sits_.since + detail::kSeatLostMs && Yes("IsPedUsingAnyScenario", mp::Writer().Array(2).Int(HandleOf(me)).Bool(false).Take()));
    if (sits && close) {
        sits_.lostAt = 0;
        if (sits_.is == Sits::There) return;
        sits_.is = Sits::There;
        Emit("scarlett:seat", mp::Writer().Array(3).Text("using").Vector(sits_.seat.at).Text("").Take());
        return;
    }
    if (sits_.is == Sits::There) {
        if (sits_.lostAt == 0) sits_.lostAt = now_;
        else if (now_ >= sits_.lostAt + detail::kSeatLostMs) EndSeat("left", "", false, true);
        return;
    }
    if (detail::Gap(at, sits_.was) > detail::kSeatMoves) { sits_.was = at; sits_.movedAt = now_; }
    if (now_ >= sits_.since + detail::kSeatGoMs) return EndSeat("failed", "time", true, true);
    if (sits_.again || now_ < sits_.movedAt + detail::kSeatStuckMs) return;
    // The other way in which the game sends somebody to a place of these: by where it is.
    sits_.again = true;
    Ask(server_side_, "TaskUseNearestScenarioToCoord", mp::Writer().Array(8).Int(HandleOf(me)).Vector(sits_.seat.at).Number(detail::kSeatSame).Int(-1).Bool(false).Bool(false).Bool(false).Bool(false).Take());
}

/// The resource that had it has stopped.
inline void World::ForgetSeat(uint32_t instance) { if (sits_.is != Sits::No && sits_.owner == instance) EndSeat("left", "stopped", true, true); }

inline void World::DefineSeats() {
    const auto nothing = [](mp::Reader& a) { if (!a.NextIsNil()) return false; if (!a.End()) a.Skip(); return true; };
    // "sit", "lean", the number of a scene or its name, or a list of them. Without it, where somebody sits.
    const auto scenes = [nothing](mp::Reader& a) {
        std::vector<uint32_t> out;
        const auto one = [&](mp::Reader& r) {
            if (!r.NextIsText()) { if (const auto n = uint32_t(r.Int()); n != 0) out.push_back(n); return; }
            const std::string name = Lower(r.Text());
            if (name == "sit") out.insert(out.end(), std::begin(detail::kSeats), std::end(detail::kSeats));
            else if (name == "lean") out.insert(out.end(), std::begin(detail::kLeans), std::end(detail::kLeans));
            else if (!name.empty()) out.push_back(detail::Joaat(name));
        };
        if (nothing(a)) out.assign(std::begin(detail::kSeats), std::end(detail::kSeats));
        else if (a.NextIsList()) for (size_t n = a.Array(); n > 0; --n) one(a);
        else one(a);
        if (out.empty()) throw mp::Error("no scene to look for: 'sit', 'lean' or the numbers of the scenes");
        if (out.size() > detail::kSeatScenes * 2) out.resize(detail::kSeatScenes * 2);
        return out;
    };
    // A vector3, three numbers, or what ScarlettFindSeat gave. False: nothing was said, and it is where the player is.
    const auto place = [nothing](mp::Reader& a, mp::Vec& at, uint32_t& scene) {
        if (nothing(a)) return false;
        if (a.NextIsVector()) { at = a.Vector(); return true; }
        if (!a.NextIsMap()) { at.x = a.Number(); at.y = a.Number(); at.z = a.Number(); return true; }
        bool some = false;
        for (size_t n = a.Map(); n > 0; --n) {
            const std::string key = a.Text();
            if (key == "at" && a.NextIsVector()) { at = a.Vector(); some = true; }
            else if (key == "scene" && !a.NextIsNil()) scene = uint32_t(a.Int());
            else a.Skip();
        }
        if (!some) throw mp::Error("that is not a place of ScarlettFindSeat");
        return true;
    };
    const auto give = [](const Seat& s, double away, mp::Writer& out) { out.Map(4).Text("at").Vector(s.at).Text("heading").Number(s.heading).Text("scene").Int(s.scene).Text("distance").Number(away); };

    // (place, metres, what). The nearest free one: { at, heading, scene, distance }, or nothing.
    Define("ScarlettFindSeat", [=](Resource&, mp::Reader& a, mp::Writer& out) {
        mp::Vec at;
        uint32_t scene = 0;
        const bool said = place(a, at, scene);
        const double metres = nothing(a) ? 0 : a.Number();
        const std::vector<uint32_t> which = scenes(a);
        Seat s;
        if ((!said && !OwnAt(at)) || !FindSeat(at, std::clamp(metres > 0 ? metres : detail::kSeatUsual, 0.1, detail::kSeatMost), which, s)) { out.Array(1).Nil(); return; }
        out.Array(1);
        give(s, detail::Gap(s.at, at), out);
    });
    // (place, what). The character of this player goes there and sits. The place that it will use, or false and why; how it goes is told by 'scarlett:seat'.
    Define("ScarlettUseSeat", [=](Resource& r, mp::Reader& a, mp::Writer& out) {
        mp::Vec at, me;
        uint32_t scene = 0;
        const bool said = place(a, at, scene);
        std::vector<uint32_t> which;
        if (scene != 0 && a.NextIsNil()) which.push_back(scene); else which = scenes(a);
        const auto no = [&](const char* why) { out.Array(2).Bool(false).Text(why); };
        if (!OwnAt(me)) return no("dead");
        const Bytes body = mp::Writer().Array(1).Int(HandleOf(game_.LocalPed())).Take();
        if (Yes("IsEntityDead", body)) return no("dead");
        if (Yes("IsPedInAnyVehicle", body)) return no("vehicle");
        if (!said) at = me;
        Seat s;
        if (!FindSeat(at, said ? detail::kSeatThere : detail::kSeatUsual, which, s)) return no("none");
        if (detail::Gap(s.at, me) > detail::kSeatMost) return no("far");
        // Whoever gets up to sit somewhere else keeps only the last one.
        if (sits_.is != Sits::No) EndSeat("left", "another", false, true);
        sits_ = {};
        sits_.is = Sits::Asked;
        sits_.owner = r.instance;
        sits_.seat = s;
        sits_.number = ++lastSeat_;
        sits_.since = now_;
        SayToServer("scarlett:seatAsked", mp::Writer().Array(3).Int(sits_.number).Bool(true).Vector(s.at).Take());
        out.Array(1);
        give(s, detail::Gap(s.at, me), out);
    });
    // (quick). True if there was something to leave.
    Define("ScarlettLeaveSeat", [this](Resource&, mp::Reader& a, mp::Writer& out) {
        const bool quick = a.Truth(), had = sits_.is != Sits::No;
        EndSeat("left", "asked", true, quick);
        out.Array(1).Bool(had);
    });
}

}  // namespace scarlett::script
