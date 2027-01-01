// SPDX-License-Identifier: Apache-2.0
// The workshops of FiveM: colours, parts, tint, neon, livery and power, with the functions that their resources call. GTA V gives numbers to
// its paints and to its kinds of part. This game gives each vehicle a kit: places, and the parts that fit in each one. So a colour becomes
// the paint of the kit that looks most like it, and a kind of part, the place with that name when the vehicle has it.
// What is asked for is done at the end of the frame, once for each place, and asked for again until the vehicle has it.
// Part of ScriptWorld.h.
#pragma once

namespace scarlett::script {

namespace detail {

/// How the paints of GTA V look, by their number: red, green and blue.
inline constexpr uint32_t kPaints[] = {
    0x0D1116, 0x1C1D21, 0x32383D, 0x454B4F, 0x999DA0, 0xC2C4C6, 0x979A97, 0x637380, 0x63625C, 0x3C3F47, 0x444E54, 0x1D2129, 0x13181F, 0x26282A, 0x515554, 0x151921,
    0x1E2429, 0x333A3C, 0x8C9095, 0x39434D, 0x506272, 0x1E232F, 0x363A3F, 0xA0A199, 0xD3D3D3, 0xB7BFCA, 0x778794, 0xC00E1A, 0xDA1918, 0xB6111B, 0xA51E23, 0x7B1A22,
    0x8E1B1F, 0x6F1818, 0x49111D, 0xB60F25, 0xD44A17, 0xC2944F, 0xF78616, 0xCF1F21, 0x732021, 0xF27D20, 0xFFC91F, 0x9C1016, 0xDE0F18, 0x8F1E17, 0xA94744, 0xB16C51,
    0x371C25, 0x132428, 0x122E2B, 0x12383C, 0x31423F, 0x155C2D, 0x1B6770, 0x66B81F, 0x22383E, 0x1D5A3F, 0x2D423F, 0x45594B, 0x65867F, 0x222E46, 0x233155, 0x304C7E,
    0x47578F, 0x637BA7, 0x394762, 0xD6E7F1, 0x76AFBE, 0x345E72, 0x0B9CF1, 0x2F2D52, 0x282C4D, 0x2354A1, 0x6EA3C6, 0x112552, 0x1B203E, 0x275190, 0x608592, 0x2446A8,
    0x4271E1, 0x3B39E0, 0x1F2852, 0x253AA7, 0x1C3551, 0x4C5F81, 0x58688E, 0x74B5D8, 0xFFCF20, 0xFBE212, 0x916532, 0xE0E13D, 0x98D223, 0x9B8C78, 0x503218, 0x473F2B,
    0x221B19, 0x653F23, 0x775C3E, 0xAC9975, 0x6C6B4B, 0x402E2B, 0xA4965F, 0x46231A, 0x752B19, 0xBFAE7B, 0xDFD5B2, 0xF7EDD5, 0x3A2A1B, 0x785F33, 0xB5A079, 0xFFFFF6,
    0xEAEAEA, 0xB0AB94, 0x453831, 0x2A282B, 0x726C57, 0x6A747C, 0x354158, 0x9BA0A8, 0x5870A1, 0xEAE6DE, 0xDFDDD0, 0xF2AD2E, 0xF9A458, 0x83C566, 0xF1CC40, 0x4CC3DA,
    0x4E6443, 0xBCAC8F, 0xF8B658, 0xFCF9F1, 0xFFFFFB, 0x81844C, 0xFFFFFF, 0xF21F99, 0xFDD6CD, 0xDF5891, 0xF6AE20, 0xB0EE6E, 0x08E9FA, 0x0A0C17, 0x0C0D18, 0x0E0D14,
    0x9F9E8A, 0x621276, 0x0B1421, 0x11141A, 0x6B1F7B, 0x1E1D22, 0xBC1917, 0x2D362A, 0x696748, 0x7A6C55, 0xC3B492, 0x5A6352, 0x81827F, 0xAFD6E4, 0x7A6440, 0x7F6A48};

inline constexpr const char* kPaintPlaces[2] = {"paint1_colour", "paint2_colour"};
inline constexpr int kLivery = 48, kTint = 1001, kNeon = 1002;

/// The kinds of part of GTA V by their number, and how their place may be called here. Only a place that the kit of the vehicle has is used.
struct PartKind { int number; const char* places; };
inline constexpr PartKind kPartKinds[] = {
    {0, "spoiler spoilers rear_spoiler wing"}, {1, "front_bumper bumper_front bumper_f"}, {2, "rear_bumper bumper_rear bumper_r"}, {3, "side_skirt side_skirts sideskirt skirt skirts"},
    {4, "exhaust exhausts"}, {5, "chassis roll_cage rollcage frame"}, {6, "grille grill"}, {7, "hood bonnet"}, {8, "fender fenders left_fender fender_left"},
    {9, "right_fender fender_right"}, {10, "roof"}, {11, "engine"}, {12, "brakes brake"}, {13, "transmission gearbox"}, {14, "horn horns"}, {15, "suspension"}, {16, "armor armour"},
    {23, "wheels wheel rims rim front_wheels"}, {24, "rear_wheels back_wheels"}, {25, "plate_holder"}, {26, "plate vanity_plate license_plate"}, {27, "interior trim"},
    {28, "interior_accessories ornaments ornament"}, {29, "dashboard"}, {30, "dial dials"}, {31, "door_speakers"}, {32, "seats seat"}, {33, "steering_wheel"}, {34, "shifter gear_shifter"},
    {35, "plaques plaque"}, {36, "speakers"}, {37, "trunk boot"}, {38, "hydraulics"}, {39, "engine_block"}, {40, "air_filter"}, {41, "struts strut"}, {42, "arch_cover"},
    {43, "antenna antennas aerials"}, {44, "trim_b"}, {45, "fuel_tank tank"}, {46, "windows"}, {kLivery, "livery sticker"},
    {kTint, "window_tint window_tints windows_tint tint tints glass_tint"}, {kNeon, "neon neons neon_lights neon_kit underglow"}};

/// How different two colours look: the eye sees green better, and blue or red depending on how much red there is.
inline int64_t Unlike(uint32_t a, uint32_t b) {
    const auto part = [](uint32_t c, int shift) { return int64_t(c >> shift & 0xFF); };
    const int64_t red = (part(a, 16) + part(b, 16)) / 2, r = part(a, 16) - part(b, 16), g = part(a, 8) - part(b, 8), l = part(a, 0) - part(b, 0);
    return (512 + red) * r * r / 256 + 4 * g * g + (767 - red) * l * l / 256;
}
inline uint32_t Mixed(const std::vector<Given>& g, size_t from) {
    uint32_t c = 0;
    for (size_t i = 0; i < 3; ++i) c = c << 8 | uint32_t(std::clamp(NumberAt(g, from + i), 0.0, 255.0));
    return c;
}

}  // namespace detail

// ---------------------------------------------------------------- what the vehicle has

/// One of the functions of the game about that vehicle, whose answer is one number.
inline uint32_t World::AskCar(const char* name, abi::NativeHandle car, int64_t with) {
    mp::Writer w;
    w.Array(with < 0 ? 1 : 2).Int(HandleOf(car));
    if (with >= 0) w.Int(with);
    const Bytes got = Ask(server_side_, name, w.Data());
    mp::Reader a(got);
    const uint32_t n = a.Array() != 0 && !a.NextIsNil() ? uint32_t(a.Int()) : 0;
    return n == UINT32_MAX ? 0 : n;
}

inline const World::Kit* World::KitOf(abi::NativeHandle car) {
    const uint32_t number = AskCar("GetVehicleKit", car);
    if (number == 0) return nullptr;
    Kit& kit = kits_[number];
    if (!kit.places.empty()) return &kit;
    kit.number = number;
    kit.places = game_.CarSlots(car);
    if (kit.places.empty()) return nullptr;
    // The names of most places are not known: with this line of the log of somebody who plays, they can be found.
    std::string text;
    for (const uint32_t place : kit.places) {
        char t[32];
        std::snprintf(t, sizeof(t), " %08X=%zu", place, (kit.parts[place] = game_.CarParts(car, place)).size());
        text += t;
    }
    char head[48];
    std::snprintf(head, sizeof(head), "kit %08X, its places and how many parts:", number);
    game_.Log(0, "vehicles", head + text);
    return &kit;
}

inline uint32_t World::PlaceFor(const Kit& kit, int kind) {
    for (const detail::PartKind& k : detail::kPartKinds) {
        if (k.number != kind) continue;
        std::istringstream names(k.places);
        for (std::string name; names >> name;) {
            const uint32_t place = detail::Joaat(name);
            if (std::find(kit.places.begin(), kit.places.end(), place) != kit.places.end()) return place;
        }
    }
    return 0;
}

inline const std::vector<uint32_t>& World::PartsIn(const Kit& kit, uint32_t place) {
    static const std::vector<uint32_t> kNone;
    const auto it = kit.parts.find(place);
    return it == kit.parts.end() ? kNone : it->second;
}

/// Red, green and blue of a part that has a colour, or -1.
inline int64_t World::ColourOf(uint32_t part) {
    if (part == 0) return -1;
    const auto known = partColours_.find(part);
    if (known != partColours_.end()) return known->second;
    int64_t colour = -1;
    const Bytes got = Ask(server_side_, "GetVehiclePartColor", mp::Writer().Array(1).Int(int32_t(part)).Take());
    mp::Reader a(got);
    if (a.Array() >= 4 && a.Truth()) {
        colour = 0;
        for (int i = 0; i < 3; ++i) colour = colour << 8 | (a.Int() & 0xFF);
    }
    return partColours_[part] = colour;
}

/// The paint for that place that looks most like a colour. A kit that does not say which ones it takes can have any of the game.
inline uint32_t World::PaintLike(const Kit& kit, uint32_t place, uint32_t colour) {
    const auto best = [&](const std::vector<uint32_t>& parts) {
        uint32_t part = 0;
        int64_t least = INT64_MAX;
        for (const uint32_t p : parts) {
            const int64_t c = ColourOf(p);
            if (c < 0) continue;
            const int64_t d = detail::Unlike(uint32_t(c), colour);
            if (d < least) { least = d; part = p; }
        }
        return part;
    };
    if (const uint32_t part = best(PartsIn(kit, place))) return part;
    auto all = paints_.find(place);
    if (all == paints_.end()) all = paints_.emplace(place, game_.PartsFor(place)).first;
    return best(all->second);
}

/// The part in that place, or the one that is on its way.
inline uint32_t World::PartNow(const Tuned* t, abi::NativeHandle car, uint32_t place) {
    if (t != nullptr) if (const auto w = t->want.find(place); w != t->want.end()) return w->second.part;
    return AskCar("GetVehiclePart", car, place);
}

inline World::Tuned* World::TunedOf(abi::NativeHandle car, bool make) {
    const Key key{car.lo, car.hi};
    const auto it = tuned_.find(key);
    if (it != tuned_.end()) return &it->second;
    return make && car.IsValid() && game_.Exists(car) && tuned_.size() < 1024 ? &tuned_[key] : nullptr;
}

// ---------------------------------------------------------------- once per frame

inline void World::WantPart(Tuned& t, abi::NativeHandle car, uint32_t place, int64_t part) {
    const auto first = t.factory.emplace(place, 0);
    if (first.second) first.first->second = AskCar("GetVehiclePart", car, place);
    t.want[place] = Tuned::Want{part < 0 ? first.first->second : uint32_t(part)};
}

/// A vehicle that was just made has no kit for a moment: until then, what was asked for waits.
inline void World::Resolve(Tuned& t, abi::NativeHandle car) {
    const Kit* kit = KitOf(car);
    if (kit == nullptr) {
        if (now_ - t.askedAt > 10000) { t.paint[0] = t.paint[1] = t.neon = false; t.parts.clear(); }
        return;
    }
    for (int i = 0; i < 2; ++i) {
        if (!std::exchange(t.paint[i], false)) continue;
        const uint32_t place = detail::Joaat(detail::kPaintPlaces[i]);
        const int64_t colour = t.own[i] >= 0 ? t.own[i] : t.number[i] >= 0 ? int64_t(detail::kPaints[t.number[i]]) : -1;
        const uint32_t part = colour < 0 ? 0 : PaintLike(*kit, place, uint32_t(colour));
        if (colour < 0 || part != 0) WantPart(t, car, place, colour < 0 ? -1 : int64_t(part));
    }
    for (const auto& p : std::exchange(t.parts, {})) {
        const uint32_t place = PlaceFor(*kit, p.first);
        if (place == 0) continue;
        const std::vector<uint32_t>& parts = PartsIn(*kit, place);
        if (p.second < int64_t(parts.size())) WantPart(t, car, place, p.second < 0 ? -1 : int64_t(parts[size_t(p.second)]));
    }
    if (!std::exchange(t.neon, false)) return;
    const uint32_t place = PlaceFor(*kit, detail::kNeon);
    if (place == 0) return;
    const uint32_t on = PartNow(&t, car, place);
    const uint32_t like = t.neonColour >= 0 ? PaintLike(*kit, place, uint32_t(t.neonColour)) : 0;
    const std::vector<uint32_t>& parts = PartsIn(*kit, place);
    const uint32_t part = like != 0 ? like : on != 0 || parts.empty() ? on : parts[0];
    if (t.tubes > 0 && part != on) WantPart(t, car, place, part);
    Ask(server_side_, "SuppressNeonsOnVehicle", mp::Writer().Array(2).Int(HandleOf(car)).Bool(t.tubes == 0).Take());
}

inline void World::StepParts(Tuned& t, abi::NativeHandle car) {
    for (auto it = t.want.begin(); it != t.want.end();) {
        Tuned::Want& w = it->second;
        const uint32_t on = AskCar("GetVehiclePart", car, it->first);
        if (on == w.part) { it = t.want.erase(it); continue; }
        if (w.times != 0 && now_ - w.at < 400) { ++it; continue; }
        if (++w.times > 8) {
            char text[96];
            std::snprintf(text, sizeof(text), "the part %08X does not stay in the place %08X", w.part, it->first);
            game_.Log(1, "vehicles", text);
            it = t.want.erase(it);
            continue;
        }
        w.at = now_;
        AskCar(w.part != 0 ? "SetVehiclePart" : "RemoveVehiclePart", car, w.part != 0 ? w.part : on);
        ++it;
    }
}

/// The game adds this to what the engine gives, so zero is the engine as it came. Measured with cars: others are left as they are.
inline void World::StepPower(Tuned& t, abi::NativeHandle car) {
    if (t.torque != 0 && now_ - t.torqueAt > 1000) t.torque = 0;  // in GTA V it only lasts while the script asks for it in each frame
    const double want = std::clamp((1 + t.power) * (1 + t.torque), 0.5, 3.0) - 1;
    const bool changed = std::fabs(want - t.powered) > 0.001;
    if (!changed && (want == 0 || now_ - t.poweredAt < 1000)) return;
    if (t.wheels < 0) { const std::string kind = KindOfCar(car); t.wheels = kind == "automobile" || kind == "bike"; }
    t.powered = want;
    t.poweredAt = now_;
    if (t.wheels == 0) return;
    Ask(server_side_, "SetVehicleCheatPowerIncrease", mp::Writer().Array(2).Int(HandleOf(car)).Number(want).Take());
}

inline void World::StepWorkshop() {
    if (tuned_.empty()) return;
    const bool look = now_ >= tunedLook_;
    if (look) tunedLook_ = now_ + 5000;
    for (auto it = tuned_.begin(); it != tuned_.end();) {
        Tuned& t = it->second;
        const abi::NativeHandle car{it->first.first, it->first.second};
        const bool busy = t.paint[0] || t.paint[1] || t.neon || !t.parts.empty() || !t.want.empty() || t.power != 0 || t.torque != 0 || t.powered != 0;
        if ((busy || look) && !game_.Exists(car)) { it = tuned_.erase(it); continue; }
        if (busy) {
            if (t.paint[0] || t.paint[1] || t.neon || !t.parts.empty()) Resolve(t, car);
            StepParts(t, car);
            StepPower(t, car);
        }
        ++it;
    }
}

// ---------------------------------------------------------------- what the scripts call

/// The names of FiveM for what a vehicle is, or nothing if it is not one.
inline std::string World::KindOfCar(abi::NativeHandle car) {
    const auto yes = [this](const char* name, int64_t of) { const Bytes got = Ask(server_side_, name, mp::Writer().Array(1).Int(of).Take()); mp::Reader a(got); return a.Array() != 0 && a.Truth(); };
    if (!car.IsValid() || !yes("IsEntityAVehicle", HandleOf(car))) return {};
    const Bytes got = Ask(server_side_, "GetEntityModel", mp::Writer().Array(1).Int(HandleOf(car)).Take());
    mp::Reader a(got);
    const int64_t model = a.Array() != 0 ? a.Int() : 0;
    static constexpr const char* kKinds[][2] = {{"IsThisModelACar", "automobile"}, {"IsThisModelABike", "bike"}, {"IsThisModelABoat", "boat"}, {"IsThisModelAHeli", "heli"},
        {"IsThisModelAPlane", "plane"}, {"IsThisModelATrailer", "trailer"}, {"IsThisModelATrain", "train"}};
    for (const auto& k : kKinds) if (yes(k[0], model)) return k[1];
    return "automobile";
}

/// The number of GTA V for the paint of one side: the one that a script gave while the vehicle still has it, or the one that looks most like it.
inline int World::PaintNumber(const Tuned* t, abi::NativeHandle car, int side, bool* exact) {
    if (exact != nullptr) *exact = true;
    if (t != nullptr && t->paint[side] && t->number[side] >= 0) return t->number[side];
    const Kit* kit = KitOf(car);
    const uint32_t place = detail::Joaat(detail::kPaintPlaces[side]), on = kit != nullptr ? PartNow(t, car, place) : 0;
    const int64_t colour = ColourOf(on);
    const auto is = [&](int n) { return PaintLike(*kit, place, detail::kPaints[n]) == on; };
    if (t != nullptr && t->number[side] >= 0 && (colour < 0 || t->own[side] >= 0 || is(t->number[side]))) return t->number[side];
    if (colour < 0) return 0;
    int best = 0;
    for (int n = 1; n < int(std::size(detail::kPaints)); ++n)
        if (detail::Unlike(detail::kPaints[n], uint32_t(colour)) < detail::Unlike(detail::kPaints[best], uint32_t(colour))) best = n;
    if (exact != nullptr) *exact = is(best);
    return best;
}

/// Which one of the parts of that kind the vehicle has, or -1.
inline int World::PartNumber(const Tuned* t, abi::NativeHandle car, int kind) {
    if (t != nullptr) if (const auto p = t->parts.find(kind); p != t->parts.end()) return p->second;
    const Kit* kit = KitOf(car);
    const uint32_t place = kit != nullptr ? PlaceFor(*kit, kind) : 0;
    if (place == 0) return -1;
    const std::vector<uint32_t>& parts = PartsIn(*kit, place);
    const auto it = std::find(parts.begin(), parts.end(), PartNow(t, car, place));
    return it == parts.end() ? -1 : int(it - parts.begin());
}

inline void World::DefineWorkshop() {
    const auto car = [this](const std::vector<detail::Given>& g) { return g.empty() || g[0].type == detail::Given::Nil ? abi::NativeHandle{} : EntityAt(g[0].AsInt()); };
    // ---- for every resource, with the places of this game
    Define("GetVehicleSlots", [this, car](Resource&, mp::Reader& a, mp::Writer& out) {
        const Kit* kit = KitOf(car(detail::Flatten(a)));
        out.Array(1).Array(kit != nullptr ? kit->places.size() : 0);
        if (kit != nullptr) for (const uint32_t place : kit->places) out.Int(int32_t(place));
    });
    Define("GetVehicleSlotParts", [this, car](Resource&, mp::Reader& a, mp::Writer& out) {
        const auto g = detail::Flatten(a);
        if (g.size() < 2) throw mp::Error("GetVehicleSlotParts: a vehicle, and the name or the number of one of its slots");
        const Kit* kit = KitOf(car(g));
        static const std::vector<uint32_t> kNone;
        const std::vector<uint32_t>& parts = kit == nullptr ? kNone : PartsIn(*kit, g[1].type == detail::Given::Text ? detail::Joaat(g[1].s) : uint32_t(g[1].AsInt()));
        out.Array(1).Array(parts.size());
        for (const uint32_t part : parts) out.Int(int32_t(part));
    });

    using List = std::vector<detail::Given>;
    const auto order = [this, car](const char* name, std::function<void(Tuned&, const List&)> f) {
        DefineFiveM(name, [this, car, f](Resource&, mp::Reader& a, mp::Writer& out) {
            const List g = detail::Flatten(a);
            out.Array(0);
            Tuned* t = TunedOf(car(g), true);
            if (t == nullptr) return;
            t->askedAt = now_;
            f(*t, g);
        });
    };
    const auto ask = [this, car](const char* name, std::function<void(const Tuned*, abi::NativeHandle, const List&, mp::Writer&)> f) {
        DefineFiveM(name, [this, car, f](Resource&, mp::Reader& a, mp::Writer& out) { const List g = detail::Flatten(a); const abi::NativeHandle h = car(g); f(TunedOf(h, false), h, g, out); });
    };
    const auto whole = [](const List& g, size_t i, int fallback = 0) { return int(std::clamp(detail::NumberAt(g, i, fallback), -1.0e6, 1.0e6)); };
    const auto yes = [](const List& g, size_t i) { return g.size() > i && g[i].type != detail::Given::Nil && (g[i].type == detail::Given::Text || g[i].AsNumber() != 0); };
    const auto three = [](mp::Writer& out, int64_t c) { out.Array(3).Int(c >> 16 & 0xFF).Int(c >> 8 & 0xFF).Int(c & 0xFF); };

    // ---- colours. One of its own goes over the number until it is taken away, as in GTA V.
    order("SetVehicleColours", [whole](Tuned& t, const List& g) {
        for (int i = 0; i < 2; ++i) {
            const int n = whole(g, size_t(i) + 1, -1);
            if (n < 0 || n >= int(std::size(detail::kPaints))) continue;
            t.number[i] = n;
            if (t.own[i] < 0) t.paint[i] = true;
        }
    });
    ask("GetVehicleColours", [this](const Tuned* t, abi::NativeHandle h, const List&, mp::Writer& out) { out.Array(2).Int(PaintNumber(t, h, 0)).Int(PaintNumber(t, h, 1)); });
    static constexpr const char* kSides[2][4] = {{"SetVehicleCustomPrimaryColour", "ClearVehicleCustomPrimaryColour", "GetVehicleCustomPrimaryColour", "GetIsVehiclePrimaryColourCustom"},
        {"SetVehicleCustomSecondaryColour", "ClearVehicleCustomSecondaryColour", "GetVehicleCustomSecondaryColour", "GetIsVehicleSecondaryColourCustom"}};
    for (int i = 0; i < 2; ++i) {
        order(kSides[i][0], [i](Tuned& t, const List& g) { t.own[i] = detail::Mixed(g, 1); t.paint[i] = true; });
        order(kSides[i][1], [i](Tuned& t, const List&) { if (std::exchange(t.own[i], -1) >= 0) t.paint[i] = true; });
        const auto colour = [this, i, three](const Tuned* t, abi::NativeHandle h, const List&, mp::Writer& out) {
            three(out, t != nullptr && t->own[i] >= 0 ? t->own[i] : (std::max)(int64_t(0), ColourOf(PartNow(t, h, detail::Joaat(detail::kPaintPlaces[i])))));
        };
        ask(kSides[i][2], colour);
        if (i == 0) ask("GetVehicleColor", colour);
        // A paint without a number is a colour of its own too: whoever keeps the vehicle keeps its red, green and blue, and it comes back the same.
        ask(kSides[i][3], [this, i](const Tuned* t, abi::NativeHandle h, const List&, mp::Writer& out) {
            bool exact = true;
            if (t == nullptr || t->own[i] < 0) PaintNumber(t, h, i, &exact);
            out.Array(1).Bool((t != nullptr && t->own[i] >= 0) || !exact);
        });
    }

    // ---- parts. Each one is its place in the list of the kit, the one that it came with among them. -1 is that one again.
    order("SetVehicleMod", [whole](Tuned& t, const List& g) { if (g.size() > 2) t.parts[whole(g, 1)] = (std::max)(-1, whole(g, 2)); });
    order("RemoveVehicleMod", [whole](Tuned& t, const List& g) { if (g.size() > 1) t.parts[whole(g, 1)] = -1; });
    order("SetVehicleLivery", [whole](Tuned& t, const List& g) { t.parts[detail::kLivery] = (std::max)(-1, whole(g, 1)); });
    order("SetVehicleWindowTint", [whole](Tuned& t, const List& g) { t.parts[detail::kTint] = (std::max)(-1, whole(g, 1) - 1); });
    const auto count = [this](abi::NativeHandle h, int kind) { const Kit* kit = KitOf(h); const uint32_t place = kit != nullptr ? PlaceFor(*kit, kind) : 0; return place != 0 ? int64_t(PartsIn(*kit, place).size()) : 0; };
    ask("GetVehicleMod", [this, whole](const Tuned* t, abi::NativeHandle h, const List& g, mp::Writer& out) { out.Array(1).Int(PartNumber(t, h, whole(g, 1))); });
    ask("GetNumVehicleMods", [count, whole](const Tuned*, abi::NativeHandle h, const List& g, mp::Writer& out) { out.Array(1).Int(count(h, whole(g, 1))); });
    ask("GetVehicleLivery", [this](const Tuned* t, abi::NativeHandle h, const List&, mp::Writer& out) { out.Array(1).Int(PartNumber(t, h, detail::kLivery)); });
    ask("GetVehicleLiveryCount", [count](const Tuned*, abi::NativeHandle h, const List&, mp::Writer& out) { const int64_t n = count(h, detail::kLivery); out.Array(1).Int(n != 0 ? n : -1); });
    ask("GetVehicleWindowTint", [this](const Tuned* t, abi::NativeHandle h, const List&, mp::Writer& out) { const int n = PartNumber(t, h, detail::kTint); out.Array(1).Int(n < 0 ? -1 : n + 1); });

    // ---- neon: here it is one part with its colour, and the four tubes go together.
    order("SetVehicleNeonLightEnabled", [whole, yes](Tuned& t, const List& g) {
        const int bit = 1 << std::clamp(whole(g, 1), 0, 3), before = (std::max)(0, t.tubes);
        t.tubes = yes(g, 2) ? before | bit : before & ~bit;
        t.neon = true;
    });
    for (const char* name : {"SetVehicleNeonLightsColour", "SetVehicleNeonLightsColor"}) order(name, [](Tuned& t, const List& g) { t.neonColour = detail::Mixed(g, 1); t.neon = t.tubes > 0; });
    ask("IsVehicleNeonLightEnabled", [this, whole](const Tuned* t, abi::NativeHandle h, const List& g, mp::Writer& out) {
        const Kit* kit = KitOf(h);
        const uint32_t place = kit != nullptr ? PlaceFor(*kit, detail::kNeon) : 0;
        const bool lit = place != 0 && (t != nullptr && t->tubes >= 0 ? (t->tubes >> std::clamp(whole(g, 1), 0, 3) & 1) != 0 : PartNow(t, h, place) != 0);
        out.Array(1).Bool(lit);
    });
    for (const char* name : {"GetVehicleNeonLightsColour", "GetVehicleNeonLightsColor"})
        ask(name, [this, three](const Tuned* t, abi::NativeHandle h, const List&, mp::Writer& out) {
            const Kit* kit = KitOf(h);
            const uint32_t place = kit != nullptr ? PlaceFor(*kit, detail::kNeon) : 0;
            const int64_t c = t != nullptr && t->neonColour >= 0 ? t->neonColour : place != 0 ? ColourOf(PartNow(t, h, place)) : -1;
            three(out, c < 0 ? 0xFFFFFF : c);
        });

    // ---- power: a percentage that stays, and how many times the normal while the script asks for it
    order("SetVehicleEnginePowerMultiplier", [](Tuned& t, const List& g) { t.power = std::clamp(detail::NumberAt(g, 1), -50.0, 200.0) / 100; });
    for (const char* name : {"SetVehicleEngineTorqueMultiplier", "SetVehicleCheatPowerIncrease"})
        order(name, [this](Tuned& t, const List& g) { t.torque = std::clamp(detail::NumberAt(g, 1, 1), 0.5, 3.0) - 1; t.torqueAt = now_; });

    ask("GetVehicleType", [this](const Tuned*, abi::NativeHandle h, const List&, mp::Writer& out) { const std::string kind = KindOfCar(h); if (kind.empty()) out.Array(1).Nil(); else out.Array(1).Text(kind); });
}

}  // namespace scarlett::script
