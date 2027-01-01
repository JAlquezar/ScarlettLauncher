// SPDX-License-Identifier: Apache-2.0
// The clothes that the resources of FiveM ask for by number, on the player of this computer. Wardrobe.h says which piece of this game each
// number is. All that is asked for in a frame is one change of clothes, which waits for the one before and is looked at afterwards; the
// questions are answered at once with what was asked for. The server turns it off with setr scarlett_clothes off, and with "short" the
// numbers come from the list that the plugin carries. Part of ScriptWorld.h.
#pragma once

namespace scarlett::script {

namespace detail {

inline std::string PieceText(uint64_t key) {
    char text[32];
    const uint32_t look = uint32_t(key >> 32);
    std::snprintf(text, sizeof(text), look == 0 || look == clothes::kBase ? "0x%08X" : "0x%08X in 0x%08X", uint32_t(key), look);
    return text;
}
inline std::string PlaceText(size_t place) { return place < clothes::kComponents ? "component " + std::to_string(place) : "prop " + std::to_string(place - clothes::kComponents); }

/// The table of ScarlettSetClothesNumbers. What is wrong says where it is, and then nothing of it is used.
class ChosenReader {
public:
    static clothes::Chosen Read(mp::Reader& a) {
        ChosenReader r;
        r.Top(a, clothes::kMale | clothes::kFemale, "");
        return std::move(r.out_);
    }

private:
    /// A list of Lua is a table whose numbers begin in 1.
    template <class Use>
    static void Each(mp::Reader& a, const std::string& where, Use&& use) {
        if (a.NextIsList()) {
            const size_t n = a.Array();
            for (size_t i = 1; i <= n; ++i) if (a.NextIsNil()) a.Skip(); else use(std::to_string(i), a);
        } else if (a.NextIsMap()) {
            for (size_t n = a.Map(); n > 0; --n) { const std::string key = a.Text(); use(key, a); }
        } else throw mp::Error(where + " must be a table");
    }
    static int Number(const std::string& key, int most, const std::string& where) {
        if (key.empty() || key.size() > 5 || key.find_first_not_of("0123456789") != std::string::npos || std::stoi(key) > most)
            throw mp::Error(where + ": '" + key.substr(0, 40) + "' is not a number from 0 to " + std::to_string(most));
        return std::stoi(key);
    }
    void Top(mp::Reader& a, int bodies, const std::string& before) {
        std::map<std::string, Bytes> bodiesApart;  // what is said of one body counts more, wherever it was written
        Each(a, before.empty() ? "argument 1" : before, [&](const std::string& key, mp::Reader& v) {
            const std::string where = before.empty() ? key : before + "." + key;
            if (key == "components") Places(v, bodies, where, 0, clothes::kComponents);
            else if (key == "props") Places(v, bodies, where, clothes::kComponents, clothes::kProps);
            else if (before.empty() && (key == "male" || key == "female")) bodiesApart[key] = v.Raw();
            else throw mp::Error("'" + where.substr(0, 60) + "' is not known: the table has components and props, and it can have them again inside of male and female");
        });
        for (const auto& one : bodiesApart) { mp::Reader v(one.second); Top(v, one.first == "male" ? clothes::kMale : clothes::kFemale, one.first); }
    }
    void Places(mp::Reader& a, int bodies, const std::string& where, size_t from, size_t count) {
        Each(a, where, [&](const std::string& key, mp::Reader& v) {
            const int place = Number(key, int(count) - 1, where);
            const std::string in = where + "[" + key + "]";
            Each(v, in, [&](const std::string& number, mp::Reader& one) {
                const int drawable = Number(number, clothes::Chosen::kMostNumber, in);
                const std::string at = in + "[" + number + "]";
                const Bytes raw = one.Raw();
                mp::Reader piece(raw);
                if (!piece.NextIsList() && (!piece.NextIsMap() || HasItem(raw))) { Put(from + size_t(place), bodies, drawable, 0, raw, at); return; }
                Each(piece, at, [&](const std::string& texture, mp::Reader& last) { Put(from + size_t(place), bodies, drawable, Number(texture, clothes::Chosen::kMostTexture, at), last.Raw(), at + "[" + texture + "]"); });
            });
        });
    }
    static bool HasItem(const Bytes& raw) {
        mp::Reader a(raw);
        if (!a.NextIsMap()) return false;
        for (size_t n = a.Map(); n > 0; --n) { if (a.Text() == "item") return true; a.Skip(); }
        return false;
    }
    static uint32_t Hash(mp::Reader& a, const std::string& where) {
        const Bytes raw = a.Raw();
        mp::Reader one(raw);
        const bool table = one.NextIsList() || one.NextIsMap() || one.NextIsVector() || one.NextIsNil();
        const auto g = table ? std::vector<Given>{} : Flatten(one);
        const bool number = !g.empty() && (g[0].type == Given::Int || g[0].type == Given::Num);
        if (g.empty() || (!number && (g[0].type != Given::Text || g[0].s.empty())) || (number && (g[0].AsNumber() < -2147483648.0 || g[0].AsNumber() > 4294967295.0)) || ItemFrom(g[0]) == 0)
            throw mp::Error(where + " must be the hash of a piece, like 0x1A2B3C4D");
        return ItemFrom(g[0]);
    }
    /// A hash, or {item = hash, variant = hash}, or false for nothing in that place.
    void Put(size_t place, int bodies, int drawable, int texture, const Bytes& raw, const std::string& where) {
        if (out_.Size() >= clothes::Chosen::kMost) throw mp::Error("up to " + std::to_string(clothes::Chosen::kMost) + " pieces");
        mp::Reader a(raw);
        uint64_t key = 0;
        if (HasItem(raw)) {
            uint32_t item = 0, look = clothes::kBase;
            for (size_t n = a.Map(); n > 0; --n) {
                const std::string name = a.Text();
                if (name == "item") item = Hash(a, where + ".item");
                else if (name == "variant") look = Hash(a, where + ".variant");
                else throw mp::Error(where + " has '" + name.substr(0, 40) + "': a piece only has item and variant");
            }
            key = clothes::KeyOf(item, look);
        } else if (raw.size() != 1 || raw[0] != 0xC2) key = clothes::KeyOf(Hash(a, where), clothes::kBase);
        out_.Put(place, uint8_t(bodies), drawable, texture, key);
    }

    clothes::Chosen out_;
};

}  // namespace detail

/// Whether a script is going to ask for them: then the clothes of the game begin to be read before it does.
inline bool World::UsesClothes(const Bytes& code) {
    for (const std::string_view name : {"PedComponentVariation", "PedDrawableVariation", "PedPropIndex", "PedPropDrawable", "ScarlettGetClothes", "ScarlettSetClothesNumbers"})
        if (std::search(code.begin(), code.end(), name.begin(), name.end()) != code.end()) return true;
    return false;
}

/// Why it is off, or nothing.
inline std::string World::ClothesOff() const {
    const auto said = convars_.find("scarlett_clothes");
    return said != convars_.end() && Lower(said->second) == "off" ? "this server has the clothes by number off" : std::string();
}

/// @param now all of them, for somebody who asks for a number and cannot wait
inline bool World::HasClothes(bool now) {
    const auto said = convars_.find("scarlett_clothes");
    const bool brief = said != convars_.end() && Lower(said->second) == "short";
    if (wardrobe_.Full() && brief == clothesBrief_) return true;
    static const clothes::Found kShort = clothes::Brief("the server wants it");
    const clothes::Found* const found = brief ? &kShort : game_.Clothes(now);
    if (found == nullptr) return false;
    clothesBrief_ = brief;
    wardrobe_.Fill(*found);
    clothesSettled_.clear();
    for (const std::string& line : clothes::Told(*found, wardrobe_)) game_.Log(0, "clothes", line);
    return true;
}

/// Whether it is the player of this computer, and it is on. If not, the log of the resource says why once.
inline bool World::OwnClothes(Resource& r, int64_t who, const std::string& name) {
    std::string why = ClothesOff();
    if (why.empty() && (!game_.LocalPed().IsValid() || !(EntityAt(who) == game_.LocalPed()))) why = "the clothes by number are only for the player of this computer, and that is somebody else";
    if (why.empty()) { clothesSeen_ = true; return true; }
    if (r.idle.insert(name + why).second) Say(r, 0, name + " does nothing here: " + why);
    return false;
}

inline uint8_t World::BodyNow() {
    if (body_ == 0 || bodyAt_ != now_) { body_ = OwnIs("IsPedMale") ? clothes::kMale : clothes::kFemale; bodyAt_ = now_; }
    return body_;
}

/// The category of each one. The short list knows the ones of its own pieces.
inline std::vector<uint32_t> World::KindsOfClothes(const std::vector<uint64_t>& keys) {
    std::vector<uint32_t> out = game_.KindsOf(keys);
    out.resize(keys.size());
    for (size_t i = 0; i < keys.size(); ++i) if (out[i] == 0) out[i] = wardrobe_.KindOfPiece(uint32_t(keys[i]));
    return out;
}

/// What is worn now. Reading it is not free, and there are resources that ask in every frame.
inline void World::LookAtClothes() {
    if (wornAt_ != 0 && now_ - wornAt_ < 200) return;
    wornAt_ = now_;
    worn_ = game_.Worn();
    wornKinds_ = KindsOfClothes(worn_);
}

inline std::vector<uint64_t> World::WornAt(size_t place) {
    LookAtClothes();
    std::vector<uint64_t> out;
    for (size_t i = 0; i < worn_.size(); ++i) if (wardrobe_.PlaceOf(uint32_t(worn_[i]), wornKinds_[i], BodyNow()) == place) out.push_back(worn_[i]);
    return out;
}

/// What a resource is told that there is in a place: what was asked for, as long as nobody changed it. A piece without a number is -1, which
/// given back changes nothing.
inline World::Garb World::GarbAt(size_t place) {
    if (const auto asked = clothesAsked_.find(place); asked != clothesAsked_.end()) return asked->second;
    Garb g;
    g.drawable = place < clothes::kComponents ? 0 : -1;
    if (place >= clothes::kComponents) g.texture = -1;
    if (!HasClothes(true)) return g;
    const std::vector<uint64_t> there = WornAt(place);
    if (const auto s = clothesSettled_.find(place); s != clothesSettled_.end()) { if (s->second.keys == there) return s->second.said; clothesSettled_.erase(s); }
    for (const uint64_t key : there) if (Garb n; wardrobe_.Find(key, place, BodyNow(), n.drawable, n.texture)) return n;
    if (!there.empty()) g.drawable = -1;
    return g;
}

inline void World::AskClothes(size_t place, Garb g) {
    const auto it = clothesAsked_.find(place);
    if (it != clothesAsked_.end() && it->second.drawable == g.drawable && it->second.texture == g.texture) return;
    clothesAsked_[place] = g;
    clothesTries_ = 0;
}

/// Once per frame.
inline void World::StepClothes() {
    if (!clothesSeen_) return;
    const bool ready = HasClothes(false);
    if (chosenNews_ && ready) { chosenNews_ = false; CheckChosen(); }
    if (clothesAsked_.empty() && !clothesFirst_) return;
    if (!ClothesOff().empty()) { clothesAsked_.clear(); clothesFirst_ = false; return; }
    if (!ready || now_ < dressAt_ || now_ < clothesAt_ || game_.ModelState() == 1 || !game_.LocalPed().IsValid()) return;
    clothesAt_ = now_ + 250;
    // Another body came with its own clothes.
    if (Bytes model = Ask(server_side_, "GetEntityModel", mp::Writer().Array(1).Int(HandleOf(game_.LocalPed())).Take()); model != clothesBody_) {
        clothesBody_ = std::move(model);
        firstLook_.clear();
        clothesSettled_.clear();
        clothesRefused_.clear();
    }
    wornAt_ = 0;
    LookAtClothes();
    if (worn_.empty()) { if (++clothesTries_ > kClothesTries * 10) { clothesAsked_.clear(); clothesFirst_ = false; clothesTries_ = 0; } return; }  // the body is being made
    if (firstLook_.empty()) firstLook_ = worn_;
    const uint8_t body = BodyNow();
    std::map<size_t, uint64_t> want;
    for (auto it = clothesAsked_.begin(); it != clothesAsked_.end();) {
        const size_t place = it->first;
        const Garb g = it->second;
        const auto key = wardrobe_.At(place, body, g.drawable, g.texture);
        const auto no = clothesRefused_.find(place);
        if (key && (no == clothesRefused_.end() || no->second.first != *key || no->second.second < now_)) { want[place] = *key; ++it; continue; }
        if (!key) {
            const int count = wardrobe_.Count(place, body);
            const std::string line = count == 0 ? detail::PlaceText(place) + " has no clothes with a number for this body: ScarlettSetClothesNumbers can give it some"
                                                : detail::PlaceText(place) + " has no number " + std::to_string(g.drawable) + " for this body: the last one is " + std::to_string(count - 1);
            if (clothesTold_.size() < 64 && clothesTold_.insert(line).second) game_.Log(0, "clothes", line);  // usual: they come from GTA V
            if (count == 0) clothesSettled_[place] = {g, WornAt(place)};  // the resource gets back what it wrote
        }
        it = clothesAsked_.erase(it);
    }
    if (want.empty() && !clothesFirst_) return;
    std::vector<uint64_t> fresh;
    for (const auto& w : want) if (w.second != 0) fresh.push_back(w.second);
    const std::vector<uint32_t> kinds = KindsOfClothes(fresh);
    std::map<uint64_t, uint32_t> kindOf;
    for (size_t i = 0; i < fresh.size(); ++i) kindOf[fresh[i]] = kinds[i];
    const bool back = std::exchange(clothesFirst_, false);
    const clothes::Change change = clothes::Plan(wardrobe_, body, back ? firstLook_ : worn_, back ? KindsOfClothes(firstLook_) : wornKinds_, want, kindOf, back);
    if (change.nothing) {
        for (const auto& a : clothesAsked_) clothesSettled_[a.first] = {a.second, WornAt(a.first)};
        clothesAsked_.clear();
        clothesTries_ = 0;
        return;
    }
    if (clothesTries_ >= kClothesTries) {
        std::string lacks;
        for (const auto& w : want) {
            const bool there = w.second != 0 && std::any_of(worn_.begin(), worn_.end(), [&](uint64_t k) { return clothes::SameKey(k, w.second); });
            if (there) { clothesSettled_[w.first] = {clothesAsked_[w.first], WornAt(w.first)}; continue; }
            clothesRefused_[w.first] = {w.second, now_ + 60000};
            lacks += (lacks.empty() ? "" : ", ") + detail::PlaceText(w.first) + (w.second == 0 ? " without anything" : " with " + detail::PieceText(w.second));
        }
        game_.Log(1, "clothes", "the game did not take it after " + std::to_string(kClothesTries) + " times: " + lacks);
        clothesAsked_.clear();
        clothesTries_ = 0;
        return;
    }
    // Pieces that the game had not loaded take a while: each time is waited for a little longer.
    const bool took = game_.Wear(change.keys, change.whole);
    if (took) dressAt_ = now_ + (change.whole ? 1000 : 250);
    wornAt_ = 0;
    ++clothesTries_;
    clothesAt_ = now_ + 500 + 500 * uint64_t(clothesTries_);
}

/// What the owner wrote and this game does not have. It is only said: a model that is not loaded now can bring it.
inline void World::CheckChosen() {
    if (clothesBrief_) return;
    std::vector<uint64_t> items;
    for (const uint32_t item : wardrobe_.Choice().Items()) items.push_back(item);
    const std::vector<uint32_t> kinds = KindsOfClothes(items);
    std::string lacks;
    size_t count = 0;
    for (size_t i = 0; i < items.size(); ++i) if (kinds[i] == 0 && ++count <= 12) lacks += (lacks.empty() ? "" : ", ") + detail::PieceText(items[i]);
    if (count != 0) game_.Log(1, "clothes", std::to_string(count) + " pieces of ScarlettSetClothesNumbers are not in this game now: " + lacks + (count > 12 ? "..." : ""));
}

/// @param instance the resource that stops, or zero for everything when the player leaves
inline void World::ForgetClothes(uint32_t instance) {
    if (chosenBy_ != 0 && (instance == 0 || chosenBy_ == instance)) { wardrobe_.Choose({}); chosenBy_ = 0; clothesSettled_.clear(); }
    if (instance != 0) return;
    clothesAsked_.clear();
    clothesSettled_.clear();
    clothesRefused_.clear();
    clothesTold_.clear();
    firstLook_.clear();
    clothesBody_.clear();
    clothesFirst_ = clothesSeen_ = chosenNews_ = false;
    clothesTries_ = 0;
    clothesAt_ = wornAt_ = bodyAt_ = 0;
}

inline void World::DefineClothes() {
    using Values = std::vector<detail::Given>;
    const auto whole = [](const Values& g, size_t i, int other = 0) { return int(std::clamp(detail::NumberAt(g, i, other), -1.0, 99999.0)); };
    /// @return the place, or kNowhere for a number that FiveM does not have either
    const auto place = [whole](const Values& g, bool prop) {
        const int n = whole(g, 1, -1);
        return n < 0 || size_t(n) >= (prop ? clothes::kProps : clothes::kComponents) ? clothes::kNowhere : prop ? clothes::Prop(size_t(n)) : size_t(n);
    };
    for (const bool prop : {false, true})
        DefineFiveM(prop ? "SetPedPropIndex" : "SetPedComponentVariation", [this, place, whole, prop](Resource& r, mp::Reader& a, mp::Writer& out) {
            const Values g = detail::Flatten(a);
            out.Array(0);
            const size_t at = place(g, prop);
            if (!OwnClothes(r, g.empty() ? 0 : g[0].AsInt(), prop ? "SetPedPropIndex" : "SetPedComponentVariation") || at == clothes::kNowhere) return;
            const Garb n{whole(g, 2), whole(g, 3), prop ? 0 : whole(g, 4)};
            if (n.drawable >= 0 || prop) AskClothes(at, n);  // -1 is the piece that has no number: it stays
        });
    DefineFiveM("ClearPedProp", [this, place](Resource& r, mp::Reader& a, mp::Writer& out) {
        const Values g = detail::Flatten(a);
        out.Array(0);
        const size_t at = place(g, true);
        if (OwnClothes(r, g.empty() ? 0 : g[0].AsInt(), "ClearPedProp") && at != clothes::kNowhere) AskClothes(at, {-1, -1, 0});
    });
    DefineFiveM("ClearAllPedProps", [this](Resource& r, mp::Reader& a, mp::Writer& out) {
        const Values g = detail::Flatten(a);
        out.Array(0);
        if (OwnClothes(r, g.empty() ? 0 : g[0].AsInt(), "ClearAllPedProps")) for (size_t p = 0; p < clothes::kProps; ++p) AskClothes(clothes::Prop(p), {-1, -1, 0});
    });
    // The clothes that the body had before the first number. If nobody asked for one, it has them on.
    DefineFiveM("SetPedDefaultComponentVariation", [this](Resource& r, mp::Reader& a, mp::Writer& out) {
        const Values g = detail::Flatten(a);
        out.Array(0);
        if (!OwnClothes(r, g.empty() ? 0 : g[0].AsInt(), "SetPedDefaultComponentVariation")) return;
        clothesAsked_.clear();
        clothesSettled_.clear();
        clothesFirst_ = !firstLook_.empty();
    });

    struct Question { const char* name; bool prop; int nobody; int (*answer)(World&, size_t, const Values&); };
    static constexpr Question kQuestions[] = {
        {"GetPedDrawableVariation", false, 0, [](World& w, size_t at, const Values&) { return w.GarbAt(at).drawable; }},
        {"GetPedTextureVariation", false, 0, [](World& w, size_t at, const Values&) { return w.GarbAt(at).texture; }},
        {"GetPedPaletteVariation", false, 0, [](World& w, size_t at, const Values&) { return w.GarbAt(at).palette; }},
        {"GetPedPropIndex", true, -1, [](World& w, size_t at, const Values&) { return w.GarbAt(at).drawable; }},
        {"GetPedPropTextureIndex", true, -1, [](World& w, size_t at, const Values&) { return w.GarbAt(at).texture; }},
        {"GetNumberOfPedDrawableVariations", false, 0, [](World& w, size_t at, const Values&) { return w.wardrobe_.Count(at, w.BodyNow()); }},
        {"GetNumberOfPedPropDrawableVariations", true, 0, [](World& w, size_t at, const Values&) { return w.wardrobe_.Count(at, w.BodyNow()); }},
        {"GetNumberOfPedTextureVariations", false, 0, [](World& w, size_t at, const Values& g) { return w.wardrobe_.Textures(at, w.BodyNow(), int(detail::NumberAt(g, 2))); }},
        {"GetNumberOfPedPropTextureVariations", true, 0, [](World& w, size_t at, const Values& g) { return w.wardrobe_.Textures(at, w.BodyNow(), int(detail::NumberAt(g, 2))); }},
    };
    for (const Question& q : kQuestions)
        DefineFiveM(q.name, [this, place, &q](Resource& r, mp::Reader& a, mp::Writer& out) {
            const Values g = detail::Flatten(a);
            const size_t at = place(g, q.prop);
            const bool mine = OwnClothes(r, g.empty() ? 0 : g[0].AsInt(), q.name) && at != clothes::kNowhere && HasClothes(true);
            out.Array(1).Int(mine ? q.answer(*this, at, g) : q.nobody);
        });
    DefineFiveM("IsPedComponentVariationValid", [this, place, whole](Resource& r, mp::Reader& a, mp::Writer& out) {
        const Values g = detail::Flatten(a);
        const size_t at = place(g, false);
        const bool mine = OwnClothes(r, g.empty() ? 0 : g[0].AsInt(), "IsPedComponentVariationValid") && at != clothes::kNowhere && HasClothes(true);
        out.Array(1).Bool(mine && whole(g, 3) >= 0 && whole(g, 3) < wardrobe_.Textures(at, BodyNow(), whole(g, 2)));
    });

    // The owner says which piece some numbers are, once for all the resources. Another table takes the place of the one before, and nil takes it away.
    Define("ScarlettSetClothesNumbers", [this](Resource& r, mp::Reader& a, mp::Writer& out) {
        clothes::Chosen chosen;
        if (!Absent(a)) chosen = detail::ChosenReader::Read(a);
        const size_t count = chosen.Size();
        if (chosenBy_ != 0 && chosenBy_ != r.instance && count != 0) Say(r, 1, "another resource had given the numbers of the clothes: these take their place");
        wardrobe_.Choose(std::move(chosen));
        chosenBy_ = count != 0 ? r.instance : 0;
        clothesSettled_.clear();
        chosenNews_ = clothesSeen_ = true;
        out.Array(1).Int(int64_t(count));
    });
    // Nothing: the categories of this body. The name of one: its pieces. "worn": what the player has on, with the number that each piece has.
    Define("ScarlettGetClothes", [this](Resource&, mp::Reader& a, mp::Writer& out) {
        const std::string which = Absent(a) ? std::string() : Lower(a.Text());
        clothesSeen_ = true;
        if (!HasClothes(true)) { out.Array(2).Nil().Text("the game has not loaded its clothes yet"); return; }
        const uint8_t body = BodyNow();
        const auto where = [&](size_t place) { out.Text(place < clothes::kComponents ? "component" : "prop").Int(int64_t(place < clothes::kComponents ? place : place - clothes::kComponents)); };
        if (which == "worn") {
            wornAt_ = 0;
            LookAtClothes();
            out.Array(1).Array(worn_.size());
            for (size_t i = 0; i < worn_.size(); ++i) {
                const clothes::KindIs kind = clothes::KindOf(wornKinds_[i]);
                const size_t place = wardrobe_.PlaceOf(uint32_t(worn_[i]), wornKinds_[i], body);
                Garb n;
                const bool numbered = place != clothes::kNowhere && wardrobe_.Find(worn_[i], place, body, n.drawable, n.texture);
                out.Map(2 + (kind.kind != clothes::kUnknownKind) + (place != clothes::kNowhere) + (numbered ? 2 : 0)).Text("hash").Int(int64_t(uint32_t(worn_[i]))).Text("variant").Int(int64_t(worn_[i] >> 32));
                if (kind.kind != clothes::kUnknownKind) out.Text("category").Text(clothes::kKinds[kind.kind].name);
                if (place != clothes::kNowhere) where(place);
                if (numbered) out.Text("drawable").Int(n.drawable).Text("texture").Int(n.texture);
            }
            return;
        }
        std::map<std::string, std::vector<std::pair<int, const clothes::Piece*>>> by;
        std::map<std::string, size_t> placeOf;
        for (size_t place = 0; place < clothes::kPlaces; ++place) {
            int n = clothes::Wardrobe::First(place);
            for (const clothes::Piece* p : wardrobe_.Of(place, body)) {
                const std::string name = clothes::kKinds[clothes::KindOf(p->category).kind].name;
                by[name].emplace_back(n++, p);
                placeOf[name] = place;
            }
        }
        if (which.empty()) {
            out.Array(1).Array(by.size());
            for (const auto& k : by) { out.Map(3).Text("category").Text(k.first).Text("count").Int(int64_t(k.second.size())); where(placeOf[k.first]); }
            return;
        }
        const auto it = by.find(which);
        if (it == by.end()) {
            std::string names;
            for (const auto& k : by) names += (names.empty() ? "" : ", ") + k.first;
            throw mp::Error("there are no clothes called '" + which.substr(0, 40) + "' for this body: " + names + ", or worn");
        }
        out.Array(1).Array(it->second.size());
        for (const auto& p : it->second) {
            out.Map(4).Text("hash").Int(int64_t(p.second->item)).Text("drawable").Int(p.first);
            where(placeOf[which]);
            out.Text("variants").Array(p.second->looks.size());
            for (const uint32_t look : p.second->looks) out.Int(int64_t(look));
        }
    });
}

}  // namespace scarlett::script
