// SPDX-License-Identifier: Apache-2.0
// The functions of the game, for the scripts: the table of ScriptNatives.gen.h by name and by hash, and what the server turns off.
// Part of ScriptWorld.h.
#pragma once

namespace scarlett::script {

namespace detail {
constexpr uint64_t kAttachHash = 0x54F86920946442C7ull, kBoneHash = 0x41A551CEC0BD72F7ull, kLimpHash = 0xA95AB1D54ED7C88Full;  // AttachEntityToEntity, GetPedBoneIndex and SetPedCanRagdoll
constexpr uint64_t kAskModelHash = 0x9DB903CF05D701C5ull, kHasModelHash = 0x622A2E49ED7C4747ull;                            // RequestModel and HasModelLoaded
constexpr uint64_t kModelHereHash = 0x8E930071290C4928ull, kModelValidHash = 0xF848F103C6D37271ull;                          // IsModelInCdimage and IsModelValid
}  // namespace detail

/// The server can close all that nobody has gone over ("checked"), or some by their name, while people play.
inline void World::ChooseNatives() {
    const auto value = [this](const char* name) { const auto it = convars_.find(name); return it == convars_.end() ? std::string() : Lower(it->second); };
    const bool checked = value(kNativesConvar) == "checked";
    std::set<std::string> off;
    std::string word;
    for (char c : value(kNativesOffConvar) + ",") {
        if (c != ',') { if (c != ' ') word += c; continue; }
        if (!word.empty()) off.insert(std::move(word));
        word.clear();
    }
    for (size_t i = 0; i < std::size(kNatives); ++i)
        nativeOff_[i] = (checked && i >= kFirstOfBulk) || (!off.empty() && off.count(Lower(kNatives[i].name)) != 0);
    // The ones of FiveM that are made here, too: one by its name, or all of them with "fivem". Then a resource gets what it got before
    // they were made, that is the one of the game with the same name when there is one.
    closed_.clear();
    off_ = off;
    const bool all = off.count("fivem") != 0;
    if (off.empty()) return;
    for (const auto* names : {&fivemIds_, &idleIds_})
        for (const auto& f : *names) {
            const auto before = all ? functionIds_.find(f.first) : functionIds_.end();
            if (all || off.count(Lower(f.first)) != 0) closed_[f.second] = {f.first, before == functionIds_.end() ? -1 : before->second};
        }
}

/// The function that has to be called for that number: the same one, unless the server turned it off.
inline size_t World::Allowed(size_t number) const {
    if (closed_.empty()) return number;
    const auto it = closed_.find(int64_t(number));
    if (it == closed_.end()) return number;
    if (it->second.second < 0) throw mp::Error(it->second.first + " is turned off in this server");
    return size_t(it->second.second);
}

inline void World::CallNative(size_t i, Resource& r, mp::Reader& a, mp::Writer& out) {
    const Native& n = kNatives[i];
    if (nativeOff_[i]) throw mp::Error(std::string(n.name) + " is turned off in this server");
    if (!n.sure && !nativeTold_[i]) {
        nativeTold_[i] = true;
        game_.Log(0, "script:" + r.id, std::string(n.name) + ": only one public source gives this name. If it does something else, say it to the authors of Scarlett");
    }
    const bool hangs = n.hash == detail::kAttachHash || n.hash == detail::kBoneHash;
    const mp::Reader args = a;
    Cells cells;
    uint64_t ret[4]{};
    bool elsewhere = false;
    const bool there = PackCellsWith(n, a, [this](int64_t number, uint64_t half[2]) {
        const abi::NativeHandle h = number == kOwnPed ? game_.LocalPed() : EntityAt(number);
        half[0] = h.lo;
        half[1] = h.hi;
        return h.IsValid();
    }, [&](const detail::Given& g, bool none) {
        if (r.dialect != Dialect::FiveM) return ModelNumber(g, none);
        const Model m = ModelMeant(g);
        if (m.here || (none && g.type != detail::Given::Text && g.AsInt() == 0)) return m.key;
        elsewhere = true;
        if (std::strcmp(n.name, "RequestModel") == 0) TellModel(r, g, "a person of the street takes the place of a person, and anything else is not made");
        return m.key;
    }, cells, r.dialect);
    if (elsewhere) {
        // The scripts wait in a loop until it has loaded: they go on, and whoever makes something with it finds out.
        if (std::strcmp(n.name, "HasModelLoaded") == 0) { out.Array(1).Bool(true); return; }
        UnpackResult(n, ret, cells, [this](uint64_t lo, uint64_t hi) { return HandleOf(abi::NativeHandle{lo, hi}); }, out, r.dialect);
        return;
    }
    // One of a resource is not asked to the game until it has its own shape: until then it is not loaded. And whether it can be used is known here:
    // the game keeps the name of one that was turned off.
    const bool whether = n.hash == detail::kModelHereHash || n.hash == detail::kModelValidHash, asked = n.hash == detail::kAskModelHash || n.hash == detail::kHasModelHash;
    if ((whether || asked) && there && cells.count > 0 && (whether ? OwnModel(cells.at[0]) != 0 : ModelWaits(cells.at[0], n.hash == detail::kAskModelHash))) {
        ret[0] = whether && OwnModel(cells.at[0]) > 0;
        UnpackResult(n, ret, cells, [this](uint64_t lo, uint64_t hi) { return HandleOf(abi::NativeHandle{lo, hi}); }, out, r.dialect);
        return;
    }
    if (n.hash == detail::kLimpHash && there && WaitsLimp(cells)) { out.Array(0); return; }
    // An entity that is gone gives zero, false or nothing, as in FiveM. The game never sees it.
    if (there && !game_.Call(n, cells, ret)) throw mp::Error(std::string(n.name) + " is not available in this game");
    if (hangs && there) NoteHeld(n, r, args, cells, ret);
    if (n.result == 'm' && there) { out.Array(1).Int(ModelFor(r, ret[0])); return; }
    UnpackResult(n, ret, cells, [this](uint64_t lo, uint64_t hi) { return HandleOf(abi::NativeHandle{lo, hi}); }, out, r.dialect);
}

inline void World::DefineNatives() {
    for (size_t i = 0; i < std::size(kNatives); ++i) {
        const Native& n = kNatives[i];
        nativeByHash_.emplace(n.hash, i);  // the first one with each hash: the reviewed ones go before
        Define(n.name, [this, i](Resource& r, mp::Reader& a, mp::Writer& out) { CallNative(i, r, a, out); });
    }
    // The first argument is the hash, the rest go to the function. What the world itself answers by that name goes first.
    Define("InvokeNative", [this](Resource& r, mp::Reader& a, mp::Writer& out) {
        const uint64_t hash = a.NextIsText() ? std::strtoull(a.Text().c_str(), nullptr, 0) : uint64_t(a.Int());
        // This game keeps the hashes of Red Dead Redemption 2 with the halves swapped and every bit turned over.
        const uint64_t before = ~(hash << 32 | hash >> 32);
        auto it = nativeByHash_.find(hash);
        if (it == nativeByHash_.end()) it = nativeByHash_.find(before);
        if (it == nativeByHash_.end()) {
            char text[160];
            std::snprintf(text, sizeof(text), "0x%016llX is not a function that Scarlett offers. The hashes of GTA V are others: call it by its name", static_cast<unsigned long long>(hash));
            throw mp::Error(text);
        }
        functions_[size_t(functionIds_.at(kNatives[it->second].name))](r, a, out);
    });
}

}  // namespace scarlett::script
