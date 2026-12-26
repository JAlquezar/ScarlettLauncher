// SPDX-License-Identifier: Apache-2.0
// The functions that a client script calls by name. Names and results follow FiveM. Part of ScriptWorld.h.
#pragma once

namespace scarlett::script {

inline void World::DefineAll() {
    DefineNatives();
    DefinePlayers();  // what follows replaces a function of the game with the same name
    DefineEntities();
    DefineResources();
    DefineStorage();
    DefinePages();
}

inline void World::DefineNatives() {
    for (const Native& n : kNatives)
        Define(n.name, [this, &n](Resource&, mp::Reader& a, mp::Writer& out) {
            Cells cells;
            uint64_t ret[4]{};
            const bool there = PackCells(n, a, [this](int64_t number, uint64_t half[2]) {
                const abi::NativeHandle h = number == kOwnPed ? game_.LocalPed() : EntityAt(number);
                half[0] = h.lo;
                half[1] = h.hi;
                return h.IsValid();
            }, cells);
            // An entity that is gone gives zero, false or nothing, as in FiveM. The game never sees it.
            if (there && !game_.Call(n, cells, ret)) throw mp::Error(std::string(n.name) + " is not available in this game");
            UnpackResult(n, ret, cells, [this](uint64_t lo, uint64_t hi) { return HandleOf(abi::NativeHandle{lo, hi}); }, out);
        });
}

/// A player is its number of the server, also where FiveM uses an index: that way both are always the same. -1 is oneself.
inline bool World::PlayerAt(mp::Reader& a, uint32_t& number) {
    const Bytes raw = a.Raw();
    if (raw[0] == mp::kNil) return false;
    mp::Reader one(raw);
    const int64_t n = one.NextIsText() ? std::strtoll(one.Text().c_str(), nullptr, 10) : one.Int();
    number = n == -1 ? self_ : uint32_t(n);
    return players_.count(number) != 0;
}

inline void World::DefinePlayers() {
    const auto ped = [this](uint32_t number) { return number == self_ ? game_.LocalPed() : game_.PedOf(players_[number].id); };
    Define("PlayerId", [this](Resource&, mp::Reader&, mp::Writer& out) { out.Array(1).Int(self_); });
    Define("PlayerPedId", [this](Resource&, mp::Reader&, mp::Writer& out) { out.Array(1).Int(HandleOf(game_.LocalPed())); });
    Define("GetPlayerPed", [this, ped](Resource&, mp::Reader& a, mp::Writer& out) { uint32_t n = 0; out.Array(1).Int(PlayerAt(a, n) ? HandleOf(ped(n)) : 0); });
    Define("GetPlayerServerId", [this](Resource&, mp::Reader& a, mp::Writer& out) { uint32_t n = 0; out.Array(1).Int(PlayerAt(a, n) ? int64_t(n) : 0); });
    Define("GetPlayerFromServerId", [this](Resource&, mp::Reader& a, mp::Writer& out) { uint32_t n = 0; out.Array(1).Int(PlayerAt(a, n) ? int64_t(n) : -1); });
    Define("GetPlayerName", [this](Resource&, mp::Reader& a, mp::Writer& out) { uint32_t n = 0; out.Array(1); if (PlayerAt(a, n)) out.Text(players_[n].name); else out.Nil(); });
    Define("NetworkIsPlayerActive", [this, ped](Resource&, mp::Reader& a, mp::Writer& out) { uint32_t n = 0; out.Array(1).Bool(PlayerAt(a, n) && ped(n).IsValid()); });
    Define("NetworkIsSessionStarted", [](Resource&, mp::Reader&, mp::Writer& out) { out.Array(1).Bool(true); });
    Define("NetworkIsSessionActive", [](Resource&, mp::Reader&, mp::Writer& out) { out.Array(1).Bool(true); });
    // Only those that exist in this game now: the rest are too far away.
    Define("GetActivePlayers", [this, ped](Resource&, mp::Reader&, mp::Writer& out) {
        std::vector<uint32_t> here;
        for (const auto& kv : players_) if (ped(kv.first).IsValid()) here.push_back(kv.first);
        out.Array(1).Array(here.size());
        for (uint32_t n : here) out.Int(n);
    });
    // The game only knows about its own player.
    const auto playerOf = [this, ped](abi::NativeHandle h) -> int64_t {
        if (h.IsValid()) for (const auto& kv : players_) if (ped(kv.first) == h) return kv.first;
        return -1;
    };
    Define("NetworkGetPlayerIndexFromPed", [this, playerOf](Resource&, mp::Reader& a, mp::Writer& out) { out.Array(1).Int(playerOf(EntityAt(a.Int()))); });
    Define("IsPedAPlayer", [this, playerOf](Resource&, mp::Reader& a, mp::Writer& out) { out.Array(1).Bool(playerOf(EntityAt(a.Int())) >= 0); });
    // Resources call them when they start, and here the game has loaded long before.
    for (const char* name : {"ShutdownLoadingScreen", "ShutdownLoadingScreenNui"}) Define(name, [](Resource&, mp::Reader&, mp::Writer& out) { out.Array(0); });
    Define("GetPlayerFromStateBagName", [this](Resource&, mp::Reader& a, mp::Writer& out) {
        uint32_t n = 0;
        out.Array(1).Int(NumberAfter(a.Text(), kPlayerBag, n) && players_.count(n) != 0 ? n : 0);
    });
}

inline void World::DefineEntities() {
    const auto idOf = [this](mp::Reader& a) { const abi::NativeHandle h = EntityAt(a.Int()); return h.IsValid() ? game_.NetIdOf(h) : 0u; };
    const auto entityOf = [this](mp::Reader& a) { const int64_t id = a.Int(); return id > 0 && id <= UINT32_MAX ? game_.EntityOf(uint32_t(id)) : abi::NativeHandle{}; };
    for (const char* name : {"NetworkGetNetworkIdFromEntity", "ObjToNet", "PedToNet", "VehToNet"})
        Define(name, [idOf](Resource&, mp::Reader& a, mp::Writer& out) { out.Array(1).Int(idOf(a)); });
    for (const char* name : {"NetworkGetEntityFromNetworkId", "NetToEnt", "NetToObj", "NetToPed", "NetToVeh"})
        Define(name, [this, entityOf](Resource&, mp::Reader& a, mp::Writer& out) { out.Array(1).Int(HandleOf(entityOf(a))); });
    for (const char* name : {"NetworkDoesNetworkIdExist", "NetworkDoesEntityExistWithNetworkId"})
        Define(name, [entityOf](Resource&, mp::Reader& a, mp::Writer& out) { out.Array(1).Bool(entityOf(a).IsValid()); });
    Define("NetworkGetEntityIsNetworked", [idOf](Resource&, mp::Reader& a, mp::Writer& out) { out.Array(1).Bool(idOf(a) != 0); });
    // What nobody else sees belongs to this computer too.
    Define("NetworkHasControlOfEntity", [this](Resource&, mp::Reader& a, mp::Writer& out) {
        const abi::NativeHandle h = EntityAt(a.Int());
        const uint32_t id = h.IsValid() ? game_.NetIdOf(h) : 0;
        out.Array(1).Bool(h.IsValid() && (id == 0 || game_.Simulates(id)));
    });
    Define("GetStateBagNameForEntity", [this](Resource&, mp::Reader& a, mp::Writer& out) {
        const int64_t number = a.Int();
        const abi::NativeHandle h = EntityAt(number);
        std::string bag = kLocalBag + std::to_string(number);
        if (h.IsValid()) {
            if (h == game_.LocalPed()) bag = kPlayerBag + std::to_string(self_);
            else if (const uint32_t id = game_.NetIdOf(h)) bag = kEntityBag + std::to_string(id);
            else for (const auto& kv : players_) if (kv.first != self_ && game_.PedOf(kv.second.id) == h) bag = kPlayerBag + std::to_string(kv.first);
        }
        out.Array(1).Text(bag);
    });
    Define("GetEntityFromStateBagName", [this](Resource&, mp::Reader& a, mp::Writer& out) {
        const std::string bag = a.Text();
        uint32_t n = 0;
        int64_t handle = 0;
        if (NumberAfter(bag, kEntityBag, n)) handle = HandleOf(game_.EntityOf(n));
        else if (NumberAfter(bag, kLocalBag, n) && EntityAt(n).IsValid()) handle = n;
        out.Array(1).Int(handle);
    });
}

inline void World::DefineResources() {
    Define("CancelEvent", [this](Resource&, mp::Reader&, mp::Writer& out) { if (!cancelled_.empty()) cancelled_.back() = true; out.Array(0); });
    Define("WasEventCanceled", [this](Resource&, mp::Reader&, mp::Writer& out) { out.Array(1).Bool(lastCancelled_); });
    Define("GetInvokingResource", [this](Resource&, mp::Reader&, mp::Writer& out) { out.Array(1); if (invoking_.empty()) out.Nil(); else out.Text(invoking_.back()); });
    Define("ExecuteCommand", [this](Resource&, mp::Reader& a, mp::Writer& out) {
        const std::string line = a.Text();
        Typed(!line.empty() && line[0] == '/' ? line.substr(1) : line);
        out.Array(0);
    });
    Define("GetNumResources", [this](Resource&, mp::Reader&, mp::Writer& out) { out.Array(1).Int(int64_t(resources_.size())); });
    Define("GetResourceByFindIndex", [this](Resource&, mp::Reader& a, mp::Writer& out) {
        const uint64_t i = uint64_t(a.Int());
        out.Array(1);
        if (i < resources_.size()) out.Text(resources_[size_t(i)]->id); else out.Nil();
    });
    Define("GetResourceState", [this](Resource&, mp::Reader& a, mp::Writer& out) {
        const std::string id = a.Text();
        const bool coming = std::any_of(waiting_.begin(), waiting_.end(), [&](const Waiting& w) { return w.id == id; });
        out.Array(1).Text(Find(id) ? "started" : coming ? "starting" : "missing");
    });
    Define("GetResourceMetadata", [this](Resource&, mp::Reader& a, mp::Writer& out) {
        Resource* r = Find(a.Text());
        const std::string key = a.Text();
        const int64_t index = a.NextIsNil() ? 0 : a.Int();
        const auto it = r ? r->package->metadata.find(key) : std::map<std::string, std::string>::const_iterator();
        out.Array(1);
        if (r && index == 0 && it != r->package->metadata.end()) out.Text(it->second); else out.Nil();
    });
    Define("GetNumResourceMetadata", [this](Resource&, mp::Reader& a, mp::Writer& out) {
        Resource* r = Find(a.Text());
        out.Array(1).Int(r && r->package->metadata.count(a.Text()) != 0 ? 1 : 0);
    });
    // Only what the server declared for the client, by the name that it has there.
    Define("LoadResourceFile", [this](Resource&, mp::Reader& a, mp::Writer& out) {
        Resource* r = Find(a.Text());
        std::string path = a.Text();
        std::replace(path.begin(), path.end(), '\\', '/');
        const PackageFile* f = r ? r->package->Find(path) : nullptr;
        Bytes data;
        out.Array(1);
        if (f && f->bytes <= kMaxReadBytes && store_.ReadCached(f->sha, f->bytes, data)) out.Text(data); else out.Nil();
    });
    Define("GetConvar", [this](Resource&, mp::Reader& a, mp::Writer& out) {
        const auto it = convars_.find(Lower(a.Text()));
        out.Array(1);
        if (it != convars_.end()) out.Text(it->second); else out.Raw(a.Raw());
    });
    Define("GetConvarInt", [this](Resource&, mp::Reader& a, mp::Writer& out) {
        const auto it = convars_.find(Lower(a.Text()));
        char* end = nullptr;
        const int64_t n = it == convars_.end() ? 0 : std::strtoll(it->second.c_str(), &end, 10);
        out.Array(1);
        if (end && end != it->second.c_str() && *end == 0) out.Int(n); else out.Raw(a.Raw());
    });
}

inline void World::DefineStorage() {
    Define("GetResourceKvpString", [this](Resource& r, mp::Reader& a, mp::Writer& out) {
        const std::string* v = kvp_.Get(r.id, a.Text());
        out.Array(1);
        if (v) out.Text(*v); else out.Nil();
    });
    Define("GetResourceKvpInt", [this](Resource& r, mp::Reader& a, mp::Writer& out) { const std::string* v = kvp_.Get(r.id, a.Text()); out.Array(1).Int(v ? std::strtoll(v->c_str(), nullptr, 10) : 0); });
    Define("GetResourceKvpFloat", [this](Resource& r, mp::Reader& a, mp::Writer& out) { const std::string* v = kvp_.Get(r.id, a.Text()); out.Array(1).Number(v ? std::strtod(v->c_str(), nullptr) : 0.0); });
    Define("SetResourceKvp", [this](Resource& r, mp::Reader& a, mp::Writer& out) { const std::string key = a.Text(); kvp_.Set(r.id, key, a.Text()); out.Array(0); });
    Define("SetResourceKvpInt", [this](Resource& r, mp::Reader& a, mp::Writer& out) { const std::string key = a.Text(); kvp_.Set(r.id, key, std::to_string(a.Int())); out.Array(0); });
    Define("SetResourceKvpFloat", [this](Resource& r, mp::Reader& a, mp::Writer& out) {
        const std::string key = a.Text();
        char text[40];
        std::snprintf(text, sizeof(text), "%.17g", a.Number());
        kvp_.Set(r.id, key, text);
        out.Array(0);
    });
    Define("DeleteResourceKvp", [this](Resource& r, mp::Reader& a, mp::Writer& out) { kvp_.Erase(r.id, a.Text()); out.Array(0); });
    Define("StartFindKvp", [this](Resource& r, mp::Reader& a, mp::Writer& out) {
        if (finds_.size() >= 64) throw mp::Error("too many searches left open: EndFindKvp closes them");
        const std::vector<std::string> keys = kvp_.Find(r.id, a.Text());
        finds_[++lastFind_] = std::deque<std::string>(keys.begin(), keys.end());
        out.Array(1).Int(lastFind_);
    });
    Define("FindKvp", [this](Resource&, mp::Reader& a, mp::Writer& out) {
        const auto it = finds_.find(a.Int());
        out.Array(1);
        if (it == finds_.end() || it->second.empty()) { out.Nil(); return; }
        out.Text(it->second.front());
        it->second.pop_front();
    });
    Define("EndFindKvp", [this](Resource&, mp::Reader& a, mp::Writer& out) { finds_.erase(a.Int()); out.Array(0); });
}

}  // namespace scarlett::script
