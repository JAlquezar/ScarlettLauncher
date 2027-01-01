// SPDX-License-Identifier: Apache-2.0
// Development tool: runs the client side of the resources of a real server, with the engine and the network of the plugin and an
// invented game that answers something sensible to every function. It walks, drives, dies, presses every key and calls every
// command, and prints what went wrong. ResourceBench.cs of ScarlettServer starts it: see interop_resources.ps1.
// Usage: interop_resources <folder> <host:port> <id> <token> <seconds> [guided]
// Guided, it presses nothing by itself. Each line of its input is an order, and it prints all that the pages get:
//   CALL <resource> <name> <json>   what the page of that resource posts. The answer comes as ANSWER <number> <status> <body>
//   COMMAND <text>   KEY <code>   PLACE <x> <y> <z>   DEAD <0|1>   END
#include "interop_player.h"
#include "ScriptSpawner.h"

#include <iostream>
#include <mutex>
#include <set>
#include <sstream>
#include <thread>

namespace {

struct BenchPages final : script::PageLink {
    std::set<int> down;
    std::set<std::string> opened;
    nui::Hold hold;
    bool loading = true, tells = false;
    std::vector<nui::PageCall> calls;
    int64_t lastCall = 0;

    void OpenPage(const std::string& r, const std::string& page, std::shared_ptr<const script::Package> package) override {
        opened.insert(r);
        const bool web = page.compare(0, 4, "http") == 0;
        std::printf("PAGE %s %s\n", r.c_str(), page.c_str());
        if (!web && (!package || !package->Find(page.substr(0, page.find_first_of("?#"))))) std::printf("PROBLEM %s its page '%s' is not among its files\n", r.c_str(), page.c_str());
    }
    void ClosePage(const std::string& r) override { opened.erase(r); }
    void SayToPage(const std::string& r, const std::string& json) override { if (tells) std::printf("SAY %s %s\n", r.c_str(), json.c_str()); }
    void AnswerPage(int64_t number, int status, const std::string&, const std::string& body) override {
        if (tells) std::printf("ANSWER %lld %d %s\n", static_cast<long long>(number), status, body.c_str());
    }
    void PageLayer(const std::string&, int) override {}
    void HoldInput(const nui::Hold& h) override {
        if (tells && !(h == hold)) std::printf("HOLD %d %d %s\n", h.keyboard, h.pointer, h.resource.c_str());
        hold = h;
    }
    bool TakeReleased() override { return false; }
    std::vector<nui::PageCall> TakeCalls() override { return std::exchange(calls, {}); }
    void PageSession(const std::string&) override {}
    bool LoadingShown() override { return loading; }
    void EndLoading(const std::string&, bool) override { loading = false; }
    bool KeyDown(int code) override { return down.count(code) != 0; }
    bool KeysForGame() override { return true; }
    bool PointerAt(int& x, int& y) override { x = 960; y = 540; return true; }
    void MovePointer(double, double) override {}
};

/// A game that answers with the invented world what it knows, and the rest by the name of the question.
struct BenchLink final : ScriptLink {
    using ScriptLink::ScriptLink;
    script::Spawner spawner;
    script::Spawner::Made made;
    bool dead = false, still = false;  // still: it was frozen
    uint64_t model = 0;
    static constexpr float kGround = 4;  // everywhere: nothing of Los Santos is at its height
    std::map<std::string, int> used;

    /// Some models that are in this game. Whatever a resource of GTA V asks for besides them is not there, as when somebody plays.
    static bool Known(uint64_t model) {
        static const std::set<uint64_t> all = [] {
            std::set<uint64_t> s(std::begin(abi::kPeopleOfTheStreet), std::end(abi::kPeopleOfTheStreet));
            for (const char* n : {"mp_m_freemode_01", "mp_f_freemode_01"}) s.insert(script::PlayerModelOf(abi::ModelFromText(n)));
            for (const char* n : {"banshee", "cheetah2", "infernus2", "coquette4", "coquette", "dominator9", "gauntlet4", "buffalo6", "elegy", "sultan", "comet", "sanchez", "bmx", "buzzard", "polmav", "fbi", "riot", "ambulance", "insurgent"}) s.insert(abi::ModelFromText(n));
            for (const uint64_t m : abi::kFakeCars) s.insert(m);
            return s;
        }();
        return all.count(model) != 0;
    }
    static bool Starts(const std::string& s, const char* with) { return s.compare(0, std::strlen(with), with) == 0; }
    static void Number(uint64_t* ret, float v) { ret[0] = 0; std::memcpy(ret, &v, sizeof(v)); }
    static void Handle(uint64_t* ret, abi::NativeHandle h) { ret[0] = h.lo; ret[1] = h.hi; }

    bool Call(const script::Native& n, const script::Cells& cells, uint64_t ret[4]) override {
        const std::string name = n.name;
        ++used[name];
        const abi::NativeHandle h{cells.at[0], cells.at[1]};
        const abi::Ent* e = world.Get(h.lo);
        const abi::Ent* me = world.Get(world.player);
        std::memset(ret, 0, 4 * sizeof(uint64_t));
        if (ScriptLink::Call(n, cells, ret)) return true;
        if ((name == "SetEntityCoords" || name == "SetEntityCoordsNoOffset") && h == H(world.player) && me->in == 0) {
            abi::Ent* own = world.Get(world.player);
            const uint32_t high = uint32_t(cells.at[2] >> 32), low = uint32_t(cells.at[2]), z = uint32_t(cells.at[3]);
            std::memcpy(&own->x, &low, 4); std::memcpy(&own->y, &high, 4); std::memcpy(&own->z, &z, 4);
        } else if (name == "FreezeEntityPosition") { if (h == H(world.player)) still = cells.at[2] != 0; }
        else if (name == "GetGroundZFor_3dCoord") {
            float from = 0;
            const uint32_t z = uint32_t(cells.at[1]);
            std::memcpy(&from, &z, 4);
            ret[0] = from >= kGround;
            Number(reinterpret_cast<uint64_t*>(cells.at[2]), kGround);
        } else if (name == "PlayerPedId" || name == "GetPlayerPed") Handle(ret, H(world.player));
        else if (name == "GetVehiclePedIsIn" || name == "GetVehiclePedIsUsing") Handle(ret, H(me->in));
        else if (name == "GetPedInVehicleSeat") Handle(ret, H(world.player));
        else if (name == "IsPedInAnyVehicle" || name == "IsPedInVehicle" || name == "IsPedSittingInAnyVehicle") ret[0] = me->in != 0;
        else if (name == "IsEntityDead" || name == "IsPedDeadOrDying" || name == "IsPlayerDead" || name == "IsPedFatallyInjured") ret[0] = dead;
        else if (name == "IsEntityAVehicle") ret[0] = e != nullptr && e->vehicle;
        else if (name == "IsEntityAPed") ret[0] = e != nullptr && !e->vehicle && !e->object;
        else if (name == "GetEntityType") ret[0] = e == nullptr ? 0u : e->vehicle ? 2u : e->object ? 3u : 1u;
        else if (name == "GetEntityModel") ret[0] = e == nullptr ? 0 : e->model;
        else if (name == "GetEntityHeading") Number(ret, e == nullptr ? 0.0f : e->yaw);
        else if (name == "GetEntitySpeed") Number(ret, e == nullptr ? 0.0f : std::hypot(e->vx, e->vy));
        else if (name == "GetEntityHealth") ret[0] = dead ? 0u : 200u;
        else if (name == "GetEntityMaxHealth" || name == "GetPedMaxHealth") ret[0] = 200;
        else if (name == "IsModelInCdimage" || name == "IsModelValid") ret[0] = Known(cells.at[0]);
        else if (n.result == 'b') ret[0] = Starts(name, "Has") || Starts(name, "Does") || name == "IsScreenFadedIn"  || name == "IsModelAVehicle" || name == "IsPlayerPlaying" || name == "IsVehicleDriveable" || name == "NetworkIsSessionStarted" || name == "NetworkIsPlayerActive";
        else if (n.result == 'e' && Starts(name, "Create")) Handle(ret, H(world.player));
        else if (n.result == 'f' || n.result == 'n') Number(ret, Starts(name, "GetGroundZ") ? 0.0f : 1.0f);
        else if (n.result == 'i' || n.result == 'h' || n.result == 'm') ret[0] = Starts(name, "Create") || Starts(name, "Start") || Starts(name, "Add") ? 1u : 0u;
        return true;
    }

    std::vector<script::Seen> Around(bool objects) override {
        std::vector<script::Seen> out;
        for (const auto& kv : world.ents)
            if (kv.second.object == objects) out.push_back({H(kv.first), kv.second.vehicle || objects ? 0 : 1, kv.second.x, kv.second.y, kv.second.z});
        return out;
    }
    bool Exists(abi::NativeHandle h) override { return world.Get(h.lo) != nullptr; }
    std::string Language() override { return "en"; }
    uint64_t Make(const script::SpawnOrder& o) override { return spawner.Ask(o, ent::EntitySync::Clock()); }
    script::SpawnAnswer MadeNow(uint64_t t) override { return spawner.Answer(t); }
    void DropMade(uint64_t t) override { spawner.Drop(t); }
    bool Arm(abi::NativeHandle, uint32_t, int32_t, bool) override { return true; }
    bool ChangeModel(uint64_t m) override { model = m; return true; }
    /// Some clothes of each kind, for the menus. Number 2 of the trousers is 0x4002, and WEARS says what is on after each change.
    std::vector<uint64_t> worn{0x5, 0x6, 0x7};
    static const clothes::Found& Shop() {
        static const clothes::Found all = [] {
            clothes::Found f;
            uint32_t from = 0x1000;
            for (const char* kind : {"masks", "hats", "shades", "pants", "shoes", "tshirts", "shirts", "jackets"}) {
                for (uint32_t n = 1; n <= 4; ++n) f.pieces.push_back({from + n, clothes::HashOf(kind), clothes::kMale | clothes::kFemale, {clothes::kBase}});
                from += 0x1000;
            }
            return f;
        }();
        return all;
    }
    std::vector<uint64_t> Worn() override { return worn; }
    const clothes::Found* Clothes(bool) override { return &Shop(); }
    std::vector<uint32_t> KindsOf(const std::vector<uint64_t>& keys) override {
        std::vector<uint32_t> out;
        for (const uint64_t key : keys) {
            const uint32_t item = uint32_t(key);
            uint32_t kind = item == 0x5 ? clothes::HashOf("shirts") : item == 0x6 ? clothes::HashOf("pants") : item == 0x7 ? clothes::HashOf("shoes") : 0;
            for (const clothes::Piece& p : Shop().pieces) if (p.item == item) kind = p.category;
            out.push_back(kind);
        }
        return out;
    }
    bool Wear(const std::vector<uint64_t>& keys, bool whole) override {
        if (whole) worn.clear();
        for (const uint64_t key : keys) {
            const uint32_t kind = KindsOf({key})[0];
            worn.erase(std::remove_if(worn.begin(), worn.end(), [&](uint64_t w) { return KindsOf({w})[0] == kind; }), worn.end());
            worn.push_back(key);
        }
        std::printf("WEARS");
        for (const uint64_t key : worn) std::printf(" %X", uint32_t(key));
        std::printf("\n");
        return true;
    }
    script::VoiceNow Voice() override { script::VoiceNow v; v.on = true; v.key = "N"; return v; }
    void Log(int level, const std::string& who, const std::string& text) override {
        std::string one = text;
        std::replace(one.begin(), one.end(), '\n', ' ');
        const std::string id = who.compare(0, 7, "script:") == 0 ? who.substr(7) : who;
        std::printf("%s %s %s\n", level > 0 ? "PROBLEM" : "SAID", id.c_str(), one.c_str());
    }
    void Chat(const std::string& text) override { Log(0, "chat", text); }
};

/// The orders of a guided run. They arrive in a thread of their own, because the input of Windows cannot be asked without waiting.
struct Orders {
    std::mutex gate;
    std::deque<std::string> lines;
    std::thread reader;

    void Start() {
        reader = std::thread([this] {
            std::string line;
            while (std::getline(std::cin, line)) {
                if (!line.empty() && line.back() == '\r') line.pop_back();
                const std::lock_guard<std::mutex> one(gate);
                lines.push_back(line);
            }
        });
        reader.detach();
    }
    bool Next(std::string& line) {
        const std::lock_guard<std::mutex> one(gate);
        if (lines.empty()) return false;
        line = std::move(lines.front());
        lines.pop_front();
        return true;
    }
};
Orders g_orders;

/// False when it is time to go.
bool Obey(const std::string& line, Player& p, BenchLink& link, BenchPages& pages, double& keyUntil) {
    std::istringstream in(line);
    std::string what, rest;
    in >> what >> std::ws;
    if (what == "END") return false;
    if (what == "CALL") {
        nui::PageCall c;
        in >> c.resource >> c.name >> std::ws;
        std::getline(in, c.body);
        c.method = "POST";
        c.number = ++pages.lastCall;
        std::printf("CALLED %lld\n", static_cast<long long>(c.number));
        pages.calls.push_back(std::move(c));
    } else if (what == "COMMAND") {
        std::getline(in, rest);
        if (!p.scripts.OfferCommand(rest)) std::printf("PROBLEM bench nobody took %s\n", rest.c_str());
    } else if (what == "KEY") {
        int code = 0;
        in >> code;
        pages.down = {code};
        keyUntil = g_now + 0.15;
    } else if (what == "PLACE") {
        abi::Ent& me = *p.world.Get(p.world.player);
        in >> me.x >> me.y >> me.z;
        link.still = false;
    } else if (what == "WHERE") {
        const abi::Ent& me = *p.world.Get(p.world.player);
        std::printf("STANDS %.1f %.1f %.1f %s\n", me.x, me.y, me.z, link.still ? "still" : "free");
    } else if (what == "DEAD") {
        in >> link.dead;
    } else std::printf("PROBLEM bench it does not know the order %s\n", what.c_str());
    return true;
}

}  // namespace

int main(int argc, char** argv) {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    if (argc < 6) return 2;
    const bool guided = argc > 6 && std::strcmp(argv[6], "guided") == 0;
    const std::string dir = argv[1], endpoint = argv[2], api = std::getenv("SCARLETT_API"), plugins = std::getenv("SCARLETT_PLUGINS");
    const double seconds = std::atof(argv[5]);
    WSADATA wsa{};
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) return 2;
    std::string why;
    if (!g_engine.Load(std::wstring(plugins.begin(), plugins.end()), why)) { std::printf("PROBLEM engine %s\n", why.c_str()); return 3; }
    sockaddr_in to{};
    to.sin_family = AF_INET;
    to.sin_port = htons(static_cast<u_short>(std::atoi(endpoint.substr(endpoint.rfind(':') + 1).c_str())));
    inet_pton(AF_INET, endpoint.substr(0, endpoint.rfind(':')).c_str(), &to.sin_addr);

    BenchPages pages;
    pages.tells = guided;
    if (guided) g_orders.Start();
    Player p(977, [](abi::World& w, ent::EntitySync& s) { return std::make_unique<BenchLink>(w, s); }, &pages);
    BenchLink& link = static_cast<BenchLink&>(p.link);
    p.id = argv[3];
    p.backend = std::make_unique<backend::IGameBackend>(p.Base());
    p.sync.Configure(p.backend.get(), {}, {});
    p.sync.SetSelf(p.id);
    p.world.wantedPeds = 3;
    p.world.wantedCars = 2;
    p.sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    u_long nonBlocking = 1;
    ioctlsocket(p.sock, FIONBIO, &nonBlocking);
    const std::wstring folder(dir.begin(), dir.end());
    p.session.Configure(folder, endpoint, p.id, argv[4]);
    p.scripts.Open(folder, [api](const std::string& sha, uint64_t max, std::vector<uint8_t>& out) { return transport::HttpDownload(api + "/api/resources/blob/" + sha, max, out); });

    const Link good{};
    const ULONGLONG start = ent::EntitySync::Clock();
    double previous = 0.0, ready = -1.0;
    size_t running = 0, key = 0, command = 0;
    std::vector<std::string> commands;
    bool entered = false;
    int stage = 0;
    double keyUntil = 0.0;
    timeBeginPeriod(1);
    while (g_now < seconds) {
        g_now = static_cast<double>(ent::EntitySync::Clock() - start) / 1000.0;
        const double dt = (std::min)(0.1, g_now - previous);
        previous = g_now;
        if (!entered && p.scripts.Active()) { entered = true; std::printf("ENTERED\n"); }
        if (p.scripts.RunningCount() != running) { running = p.scripts.RunningCount(); ready = g_now; }
        // Everything has arrived when nothing new did for a second.
        const double t = ready < 0 ? -1.0 : g_now - ready;
        if (stage == 0 && t > 1.0) { stage = 1; for (const std::string& id : p.scripts.RunningNames()) std::printf("RUNS %s\n", id.c_str()); }
        if (guided && stage > 0) {
            stage = 6;
            if (g_now > keyUntil) pages.down.clear();
            std::string line;
            bool stay = true;
            while (stay && pages.down.empty() && g_orders.Next(line)) stay = Obey(line, p, link, pages, keyUntil);
            if (!stay) break;
        }
        if (stage == 1) {  // every key, one after another
            pages.down.clear();
            if (key < 2 * 0xF0) pages.down.insert(static_cast<int>(8 + key++ / 2));
            else stage = 2;
        }
        if (stage == 2) {
            for (const auto& h : p.scripts.Suggest("/", 4096)) commands.push_back(h.name);
            const abi::Ent me = *p.world.Get(p.world.player);
            p.firstCar = p.world.Add(true, abi::kFakeCars[0], me.x, me.y, 0);
            stage = 3;
        }
        if (stage == 3) {
            if (command < commands.size()) {
                std::printf("COMMAND %s\n", commands[command].c_str());
                if (!p.scripts.OfferCommand(commands[command])) std::printf("PROBLEM bench nobody took %s\n", commands[command].c_str());
                ++command;
            } else {
                Enter(p, p.firstCar);
                p.speed = 14;
                key = 0;
                stage = 4;
                ready = g_now;
            }
        }
        if (stage == 4 && t > 2.0) { p.world.Leave(p.world.player); link.dead = true; stage = 5; }
        if (stage == 5 && t > 4.0) { link.dead = false; stage = 6; }

        p.Drive(dt);
        p.world.Step(dt);
        Network(p, good, to);
        p.scripts.Step(ent::EntitySync::Clock());
        link.spawner.Step(p.Base(), 1, ent::EntitySync::Clock(), [&](abi::NativeHandle h) { return p.sync.NetIdOf(h, 0) != 0; }, link.made);
        p.sync.Create(p.Base(), 1);
        p.sync.Fast(p.Frame());
        if (g_now >= p.nextSlow) { p.nextSlow = g_now + 0.033; p.sync.Slow(p.Frame(), false, {}, p.logs); }
        Sleep(12);
    }
    // As the plugin does when the player goes.
    for (auto& d : p.session.SealMessages({net::Tlv{uint8_t(net::Tag::Goodbye), {}}})) sendto(p.sock, reinterpret_cast<const char*>(d.data()), int(d.size()), 0, reinterpret_cast<const sockaddr*>(&to), sizeof(to));
    std::printf("STAGE %d of 6, %zu resources, %zu commands\n", stage, running, commands.size());
    if (stage < 6) std::printf("PROBLEM bench it did not have time to finish: stage %d\n", stage);
    for (const auto& u : link.used) std::printf("USED %s %d\n", u.first.c_str(), u.second);
    p.scripts.Shutdown();
    return 0;
}
