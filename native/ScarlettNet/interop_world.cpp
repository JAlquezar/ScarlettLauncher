// SPDX-License-Identifier: Apache-2.0
// Development tool: several players with an invented world each, joined by the real EntitySync, the real SNET2 client and a
// running ScarlettServer. It drives, swaps cars, fights for a wheel, breaks things, travels and loses the network, and checks
// that all the worlds agree.
// Usage: interop_world <dir with one folder per player> <host:port> <loss %> <delay ms> <cars> <peds> <id:token>...
// Build: cl /nologo /O2 /EHsc /MT /std:c++17 interop_world.cpp ws2_32.lib bcrypt.lib winmm.lib winhttp.lib
#define SCARLETT_FAKE_GAME
#define _CRT_SECURE_NO_WARNINGS
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <mmsystem.h>

#include "EntitySync.h"
#include "HttpDownload.h"
#include "ScriptWorld.h"
#include "Snet2Protocol.h"

#include <cstdio>
#include <cstdlib>
#include <deque>
#include <memory>

using namespace scarlett;
using abi::H;

namespace {

struct Link {
    double loss = 0.0, delayMs = 0.0;
    bool cut = false;
};

double g_now = 0.0;

/// What the scripts see of an invented world. Only the functions that the test resource uses.
struct ScriptLink final : script::GameLink {
    ScriptLink(abi::World& w, ent::EntitySync& s) : world(w), sync(s) {}
    uintptr_t Base() { return reinterpret_cast<uintptr_t>(&world); }
    abi::NativeHandle LocalPed() override { return H(world.player); }
    abi::NativeHandle PedOf(const std::string&) override { return {}; }
    uint32_t NetIdOf(abi::NativeHandle h) override { return sync.Active() ? sync.NetIdOf(h, 0) : 0; }
    abi::NativeHandle EntityOf(uint32_t netId) override { abi::NativeHandle h{}; sync.ResolveVehicle(netId, h); return h; }
    bool Simulates(uint32_t netId) override { return sync.Active() && sync.Simulates(netId); }
    bool Call(const script::Native& n, const script::Cells& cells, uint64_t ret[4]) override {
        const abi::NativeHandle h{cells.at[0], cells.at[1]};
        if (std::strcmp(n.name, "DoesEntityExist") == 0) { ret[0] = abi::DoesEntityExist(Base(), h) ? 1 : 0; return true; }
        if (std::strcmp(n.name, "GetEntityCoords") != 0) return false;
        const abi::Vec3 at = abi::GetEntityCoords(Base(), h);
        const float place[4] = {at.x, at.y, at.z, 0};
        std::memcpy(ret, place, sizeof(place));
        return true;
    }
    void Log(int level, const std::string& who, const std::string& text) override {
        char at[16];
        std::snprintf(at, sizeof(at), " %.1f ", g_now);
        log.push_back(std::to_string(level) + at + "[" + who + "] " + text);
    }

    void Chat(const std::string& text) override { Log(0, "chat", text); }

    abi::World& world;
    ent::EntitySync& sync;
    std::vector<std::string> log;
};
script::Engine g_engine;

struct Player {
    std::string id;
    abi::World world;
    ent::EntitySync sync;
    ScriptLink link{world, sync};
    script::World scripts{link, g_engine};
    bool runsScripts = true;
    std::unique_ptr<backend::IGameBackend> backend;
    net::Snet2ClientSession session;
    SOCKET sock = INVALID_SOCKET;
    std::deque<std::pair<double, std::vector<uint8_t>>> toServer, fromServer;
    uint32_t moveSeq = 0;
    uint64_t firstCar = 0;
    double speed = 0.0, turn = 0.0, x = 0.0, y = 0.0;
    double nextSlow = 0.0, nextMove = 0.0;
    std::vector<std::string> logs;

    explicit Player(uint32_t seed) : world(seed) {}
    uintptr_t Base() { return reinterpret_cast<uintptr_t>(&world); }
    uint64_t Car() { return world.Get(world.player)->in; }
    int Seat() {
        if (const abi::Ent* car = world.Get(Car())) for (const auto& s : car->seats) if (s.second == world.player) return s.first;
        return -99;
    }

    ent::EntitySync::Frame Frame() {
        ent::EntitySync::Frame f;
        f.base = Base();
        f.now = ent::EntitySync::Clock();
        f.ped = H(world.player);
        f.vehicle = H(Car());
        f.nativeSeat = Seat();
        f.pos = abi::GetEntityCoords(Base(), f.ped);
        f.weapon = 1;
        return f;
    }

    void Drive(double dt) {
        abi::Ent* car = world.Get(Car());
        if (car == nullptr || Seat() != -1) return;
        car->native = false;
        car->engineOn = true;
        car->yaw += static_cast<float>(turn * dt);
        car->vx = static_cast<float>(-std::sin(car->yaw) * speed);
        car->vy = static_cast<float>(std::cos(car->yaw) * speed);
        ent::EntitySync::Driving d;
        d.flags = peers::kVehFlagEngineOn;
        d.forward = static_cast<float>(speed);
        sync.SetDriving(d);
    }
};

std::mt19937 g_rng(7);
double Chance() { return std::uniform_real_distribution<double>(0, 1)(g_rng); }

void Queue(std::deque<std::pair<double, std::vector<uint8_t>>>& q, const Link& l, std::vector<uint8_t> d) {
    if (d.empty() || l.cut || Chance() < l.loss) return;
    q.emplace_back(g_now + l.delayMs / 1000.0 * (0.5 + Chance()), std::move(d));
}

void Network(Player& p, const Link& l, const sockaddr_in& to) {
    const ULONGLONG now = GetTickCount64();
    char buf[2048];
    int r = 0;
    while ((r = recvfrom(p.sock, buf, sizeof(buf), 0, nullptr, nullptr)) > 0)
        Queue(p.fromServer, l, std::vector<uint8_t>(buf, buf + r));
    for (auto it = p.fromServer.begin(); it != p.fromServer.end();) {
        if (it->first > g_now) { ++it; continue; }
        net::Snet2InboundResults res{};
        std::vector<std::vector<uint8_t>> replies;
        p.session.OnReceiveDatagram(it->second.data(), it->second.size(), now, res, replies);
        it = p.fromServer.erase(it);
        for (auto& rep : replies) Queue(p.toServer, l, std::move(rep));
        if (res.handshakeCompletedNow) { p.sync.OnNewSession(); p.scripts.OnNewSession("interop"); }
        if (p.runsScripts) for (auto& m : res.scriptMessages) p.scripts.OnMessage(m.tag, std::move(m.payload));
        for (auto& m : res.entityMessages) p.sync.OnMessage(m.tag, std::move(m.payload));
    }
    p.session.SetEntityTraffic(p.sync.Active());
    for (auto& d : p.session.StepHandshakeAndMaintenance(now)) Queue(p.toServer, l, std::move(d));
    auto out = p.sync.TakeOutgoing();
    if (p.session.IsConnected()) {
        std::vector<net::Tlv> poses;
        for (auto& o : out) {
            if (o.reliable) p.session.SendReliable(o.tag, std::move(o.payload));
            else poses.push_back(net::Tlv{o.tag, std::move(o.payload)});
        }
        for (auto& d : p.session.SealMessages(poses)) Queue(p.toServer, l, std::move(d));
        for (auto& o : p.scripts.TakeOutgoing()) {
            if (o.hello) p.session.SendReliable(script::kTagHello, std::move(o.bytes));
            else p.session.SendScript(o.bytes);
        }
        if (g_now >= p.nextMove) {
            p.nextMove = g_now + 0.03;
            const auto f = p.Frame();
            const abi::Ent* body = p.world.Get(p.Car() != 0 ? p.Car() : p.world.player);
            net::MovementNode mv{};
            mv.playerId = p.id;
            mv.displayName = p.id;
            mv.sequence = ++p.moveSeq;
            mv.x = f.pos.x; mv.y = f.pos.y; mv.z = f.pos.z;
            mv.headingRad = body->yaw;
            mv.velX = body->vx; mv.velY = body->vy;
            mv.seat = f.vehicle.IsValid() ? f.nativeSeat + 1 : -1;
            mv.vehNetId = p.sync.NetIdOf(f.vehicle, 0x12340001u);
            mv.vehModel = f.vehicle.IsValid() ? body->model : 0;
            mv.health = 200;
            Queue(p.toServer, l, p.session.SealMovementPacket(mv));
        }
    }
    for (auto it = p.toServer.begin(); it != p.toServer.end();) {
        if (it->first > g_now) { ++it; continue; }
        sendto(p.sock, reinterpret_cast<const char*>(it->second.data()), static_cast<int>(it->second.size()), 0, reinterpret_cast<const sockaddr*>(&to), sizeof(to));
        it = p.toServer.erase(it);
    }
}

/// Watches all the worlds at once. Differences are normal for a moment and wrong when they last.
class Judge {
public:
    void Forget() { since_.clear(); }

    void Look(std::vector<std::unique_ptr<Player>>& all, double dt) {
        std::map<uint32_t, std::vector<std::pair<Player*, ent::EntitySync::Known>>> byId;
        std::map<std::pair<Player*, ent::Kind>, int> own, others;  // ambient, by player
        for (auto& p : all) {
            std::set<uint64_t> known;
            std::vector<ent::NativeHandle> handles;
            p->sync.CollectHandles(handles);
            for (const auto& h : handles) known.insert(h.lo);
            for (const auto& k : p->sync.List()) {
                byId[k.netId].emplace_back(p.get(), k);
                if (k.origin == ent::Origin::Ambient) ++(k.mine ? own : others)[{p.get(), k.kind}];
            }
            for (const auto& kv : p->world.ents)
                Count(kv.second.mission && known.count(kv.first) == 0, "leak " + p->id + " " + std::to_string(kv.first), dt, 3.0);
        }
        peak = (std::max)(peak, byId.size());
        for (const auto& kv : byId) {
            int owners = 0;
            Player* owner = nullptr;
            const abi::Ent* truth = nullptr;
            for (const auto& c : kv.second) if (c.second.mine) { ++owners; owner = c.first; truth = c.first->world.Get(c.second.handle.lo); }
            const std::string name = Hex(kv.first);
            Count(owners > 1, "two owners " + name, dt, 1.0);
            if (owners != 1 || truth == nullptr) continue;
            const abi::Vec3 at = abi::GetEntityCoords(owner->Base(), c_handle(kv.second, owner));
            const double speed = std::hypot(truth->vx, truth->vy);
            for (auto& p : all) {
                if (p.get() == owner) continue;
                const abi::Vec3 me = abi::GetEntityCoords(p->Base(), H(p->world.player));
                const bool close = std::hypot(at.x - me.x, at.y - me.y) < 120.0;
                const abi::Ent* copy = nullptr;
                for (const auto& c : kv.second) if (c.first == p.get()) copy = p->world.Get(c.second.handle.lo);
                const std::pair<Player*, ent::Kind> key{p.get(), truth->vehicle ? ent::Kind::Vehicle : ent::Kind::Ped};
                const int have = others[key];
                const bool full = have >= 14 && have + own[key] >= 30;  // the server shows up to 32, and at least 16 of the others
                std::snprintf(detail_, sizeof(detail_), " %s at %.0f m, copies of its kind=%d", truth->vehicle ? "car" : "ped", std::hypot(at.x - me.x, at.y - me.y), have);
                Count(close && copy == nullptr && !full, "missing " + name + " in " + p->id, dt, 8.0);
                if (!close || copy == nullptr || copy->in != 0) continue;
                const double error = std::hypot(copy->x - at.x, copy->y - at.y);
                // The copy lives a little in the past: up to 0.45 s with this network.
                const bool off = error > (truth->vehicle ? 1.0 : 2.0) + speed * 0.45;
                std::snprintf(detail_, sizeof(detail_), " error=%.1f speed=%.1f walk=%.1f owner_in=%llx real=(%.0f %.0f) copy=(%.0f %.0f) v=(%.1f %.1f)", error, speed,
                    copy->walkSpeed, static_cast<unsigned long long>(truth->in), at.x, at.y, copy->x, copy->y, copy->vx, copy->vy);
                Count(off, "far " + name + (truth->vehicle ? " car" : " ped") + " in " + p->id + " of " + owner->id, dt, 4.0);
                if (truth->vehicle) { ++samples; if (off) { ++offSamples; ++offAt[static_cast<int>(g_now / 4) * 4]; } }
            }
        }
    }
    static ent::NativeHandle c_handle(const std::vector<std::pair<Player*, ent::EntitySync::Known>>& v, const Player* owner) {
        for (const auto& c : v) if (c.first == owner) return c.second.handle;
        return {};
    }
    static std::string Hex(uint32_t v) { char b[16]; std::snprintf(b, sizeof(b), "%08X", v); return b; }

    void Count(bool wrong, const std::string& what, double dt, double limit) {
        if (!wrong) { since_.erase(what); return; }
        double& t = since_[what];
        const bool before = t > limit;
        t += dt;
        if (!before && t > limit) { ++problems; if (problems <= 25) std::printf("  [%.1f] PROBLEM %s%s\n", g_now, what.c_str(), what[0] == 'f' || what[0] == 'm' ? detail_ : ""); }
    }

    size_t peak = 0;
    int problems = 0, samples = 0, offSamples = 0;
    std::map<int, int> offAt;

private:
    std::map<std::string, double> since_;
    char detail_[200]{};
};

int g_failed = 0;
void Expect(bool ok, const char* what) {
    std::printf("%s [%.1f] %s\n", ok ? "OK  " : "FAIL", g_now, what);
    if (!ok) ++g_failed;
}

/// Since the last look, every client that runs scripts got its answer and found the car of the server, and nobody saw an error.
bool ScriptsAnswered(std::vector<std::unique_ptr<Player>>& all) {
    bool ok = true;
    for (auto& p : all) {
        int answers = 0, cars = 0, errors = 0;
        for (const std::string& l : p->link.log) {
            answers += l.find("PROBE answer\ttrue\ttrue\ttrue") != std::string::npos;
            cars += l.find("PROBE car\tprobe\ttrue") != std::string::npos;
            errors += l[0] == '2';
        }
        const int want = p->runsScripts ? 1 : 0;
        const bool good = p->scripts.Active() == p->runsScripts && answers == want && cars == want && errors == 0;
        if (!good) for (const std::string& l : p->link.log) std::printf("  %s: %s\n", p->id.c_str(), l.c_str());
        ok = ok && good;
        p->link.log.clear();
    }
    return ok;
}

uint32_t IdOf(Player& p, uint64_t ent) { return p.sync.NetIdOf(H(ent), 0); }
uint64_t EntOf(Player& p, uint32_t id) {
    for (const auto& k : p.sync.List()) if (k.netId == id) return k.handle.lo;
    return 0;
}
void Enter(Player& p, uint64_t car) {
    if (abi::Ent* c = p.world.Get(car)) { p.world.ents[p.world.player].x = c->x; p.world.ents[p.world.player].y = c->y; p.world.Sit(p.world.player, car, -1); }
}

}  // namespace

/// This player acts as a client from before AES-GCM, among the new ones.
constexpr int kOldClient = 2;

int main(int argc, char** argv) {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    if (argc < 9) { std::printf("at least two players\n"); return 1; }
    WSADATA wsa{};
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) return 2;
    const std::string dir = argv[1], endpoint = argv[2];
    Link good;
    good.loss = std::atof(argv[3]) / 100.0;
    good.delayMs = std::atof(argv[4]);
    const int cars = std::atoi(argv[5]), peds = std::atoi(argv[6]);
    sockaddr_in to{};
    to.sin_family = AF_INET;
    to.sin_port = htons(static_cast<u_short>(std::atoi(endpoint.substr(endpoint.rfind(':') + 1).c_str())));
    inet_pton(AF_INET, endpoint.substr(0, endpoint.rfind(':')).c_str(), &to.sin_addr);

    // "on": all the time. "gap": the server turns them off at 50 and on again at 62.
    const char* wantScripts = std::getenv("SCARLETT_SCRIPTS");
    const std::string scripts = wantScripts ? wantScripts : "", api = std::getenv("SCARLETT_API") ? std::getenv("SCARLETT_API") : "";
    if (!scripts.empty()) {
        const std::string plugins = std::getenv("SCARLETT_PLUGINS") ? std::getenv("SCARLETT_PLUGINS") : ".";
        std::string why;
        if (!g_engine.Load(std::wstring(plugins.begin(), plugins.end()), why)) { std::printf("FAIL script engine: %s\n", why.c_str()); return 3; }
    }

    std::vector<std::unique_ptr<Player>> all;
    std::vector<Link> links;
    for (int i = 7; i < argc; ++i) {
        const std::string arg = argv[i];
        auto p = std::make_unique<Player>(static_cast<uint32_t>(i * 977));
        p->id = arg.substr(0, arg.find(':'));
        p->backend = std::make_unique<backend::IGameBackend>(p->Base());
        p->sync.Configure(p->backend.get(), {}, {});
        p->sync.SetSelf(p->id);
        p->world.wantedPeds = peds;
        p->world.failRate = 0.05;
        p->world.stubbornRate = 0.05;
        p->world.lateRate = 0.10;
        p->world.physicsMeters = 60;
        p->world.ents[p->world.player].x = static_cast<float>((i - 7) * 25);
        p->sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
        u_long nonBlocking = 1;
        ioctlsocket(p->sock, FIONBIO, &nonBlocking);
        const std::string mods = dir + "\\" + p->id;
        p->session.Configure(std::wstring(mods.begin(), mods.end()), endpoint, p->id, arg.substr(arg.find(':') + 1));
        if (i - 7 == kOldClient) { p->session.SetRequestedCaps(net::kCapsAllImplemented); p->runsScripts = false; }
        CreateDirectoryW(std::wstring(mods.begin(), mods.end()).c_str(), nullptr);
        p->scripts.Open(std::wstring(mods.begin(), mods.end()), [api](const std::string& sha, uint64_t max, std::vector<uint8_t>& out) {
            return transport::HttpDownload(api + "/api/resources/blob/" + sha, max, out);
        });
        all.push_back(std::move(p));
        links.push_back(good);
    }
    Player& a = *all[0];
    Player& b = *all[1];
    Player& last = *all.back();
    const size_t n = all.size();

    Judge judge;
    int stage = 0;
    uint32_t raceId = 0;
    double nextLook = 0.0;
    float hurtBefore = 0.0f;
    const ULONGLONG start = ent::EntitySync::Clock();
    double previous = 0.0;
    timeBeginPeriod(1);
    auto at = [&](double t, int s) { return g_now >= t && stage == s && ++stage != 0; };
    while (g_now < 108.0) {
        g_now = static_cast<double>(ent::EntitySync::Clock() - start) / 1000.0;
        const double dt = (std::min)(0.1, g_now - previous);
        previous = g_now;

        if (at(3.0, 0)) {
            for (auto& p : all) {
                abi::Ent me = *p->world.Get(p->world.player);
                p->firstCar = p->world.Add(true, abi::kFakeCars[0], me.x, me.y, 0);
                p->world.ents[p->firstCar].look = {11, 22, 33};
                Enter(*p, p->firstCar);
                p->speed = 14;
                p->turn = 0.22;
            }
        }
        if (at(12.0, 1)) {
            bool registered = true, dressed = true;
            for (auto& p : all) registered = registered && IdOf(*p, p->firstCar) != 0;
            for (auto& p : all) {
                const uint64_t copy = EntOf(*p, IdOf(a, a.firstCar));
                dressed = dressed && p->world.Get(copy) != nullptr && p->world.Get(copy)->look.size() == 3;
            }
            Expect(registered, "every player drives a registered car");
            Expect(dressed, "everybody sees the car of the first one, with its look");
            for (auto& p : all) p->speed = 0;
            if (!scripts.empty()) Expect(ScriptsAnswered(all), "scripts: downloaded, answered by the server, and they see its car; the old client goes on without them");
        }
        if (at(15.0, 2)) {
            // Everybody gets out and takes the car of the next player.
            std::vector<uint32_t> ids;
            for (auto& p : all) ids.push_back(IdOf(*p, p->Car()));
            for (auto& p : all) p->world.Leave(p->world.player);
            for (size_t i = 0; i < n; ++i) { Enter(*all[i], EntOf(*all[i], ids[(i + 1) % n])); all[i]->speed = 0; }
        }
        if (at(17.0, 3)) {
            bool ok = true;
            for (auto& p : all) {
                bool mine = false;
                for (const auto& k : p->sync.List()) mine = mine || (k.handle == H(p->Car()) && k.mine);
                ok = ok && p->Seat() == -1 && mine;
                p->speed = 14;
            }
            Expect(ok, "the car of another player obeys whoever sits at its wheel");
        }
        if (at(25.0, 4)) for (auto& p : all) p->speed = 0;
        if (at(28.0, 5)) {
            // Two people sit at the same wheel in the same instant.
            raceId = IdOf(a, a.Car());
            a.world.Leave(a.world.player);
            b.world.Leave(b.world.player);
        }
        if (at(29.0, 6)) { Enter(a, EntOf(a, raceId)); Enter(b, EntOf(b, raceId)); }
        if (at(32.0, 7)) {
            const int drivers = (a.Seat() == -1 ? 1 : 0) + (b.Seat() == -1 ? 1 : 0);
            Expect(drivers == 1 && a.Car() != 0 && b.Car() != 0, "one wheel, one driver: the other one travels as a passenger");
            for (auto& p : all) if (p->Seat() == -1) p->speed = 14;
        }
        if (at(38.0, 8)) for (auto& p : all) p->speed = 0;
        if (at(40.0, 9)) {
            // The second one shoots at the car of the last one.
            const uint32_t id = IdOf(last, last.Car());
            hurtBefore = last.world.Get(last.Car())->engine;
            if (abi::Ent* copy = b.world.Get(EntOf(b, id))) { copy->engine -= 300; copy->tyres |= 2; copy->hurtBy = b.world.player; }
        }
        if (at(43.0, 10)) {
            const uint32_t id = IdOf(last, last.Car());
            const abi::Ent* real = last.world.Get(last.Car());
            const abi::Ent* seen = a.world.Get(EntOf(a, id));
            const bool ok = n < 3 || (real->engine <= hurtBefore - 250 && (real->tyres & 2) != 0 && seen != nullptr && seen->engine < hurtBefore - 200 && (seen->tyres & 2) != 0);
            Expect(ok, "the owner applies the damage and the rest see it");
            // One goes far away and comes back.
            for (auto& p : all) p->turn = 0;
            if (last.Seat() == -1) last.speed = 40;
        }
        if (at(56.0, 11)) {
            last.turn = 1.0;
            if (scripts == "gap") {
                bool off = true;
                for (auto& p : all) { off = off && !p->scripts.Active() && p->scripts.RunningCount() == 0; p->link.log.clear(); }
                Expect(off, "scripts: turned off with everybody inside");
            }
        }
        if (at(59.2, 12)) last.turn = 0;
        if (at(70.0, 13)) { last.speed = 0; links[1].cut = true; }
        if (at(80.0, 14)) links[1].cut = false;
        if (g_now > 107.0 && stage == 15) {
            ++stage;
            Expect(b.session.IsConnected() && b.sync.Active(), "back after ten seconds without network");
            bool cars_ok = true;
            for (auto& p : all) {
                if (p->Car() == 0 || IdOf(*p, p->Car()) != 0) continue;
                std::printf("  %s sits at %d in an unregistered car\n", p->id.c_str(), p->Seat());
                // Moving a passenger to the new vehicle belongs to RemotePeers, which is not part of this program.
                cars_ok = cars_ok && p->Seat() != -1;
            }
            Expect(cars_ok, "every car that somebody drives is still registered");
            if (scripts == "gap") Expect(ScriptsAnswered(all), "scripts: on again, and they start from nothing");
            else if (!scripts.empty()) {
                bool on = true;
                for (auto& p : all) on = on && p->scripts.Active() == p->runsScripts && p->scripts.RunningCount() == (p->runsScripts ? 1u : 0u);
                Expect(on, "scripts: still running at the end");
            }
            const char* cipher = std::getenv("SCARLETT_CIPHER");
            const bool aes = cipher != nullptr && std::strcmp(cipher, "aes") == 0;
            bool agreed = true;
            for (size_t i = 0; i < n; ++i)
                agreed = agreed && all[i]->session.IsConnected() && all[i]->session.UsesAes() == (aes && i != static_cast<size_t>(kOldClient));
            Expect(agreed, aes ? "the new clients use AES-GCM and the old one goes on with ChaCha20" : "everybody uses ChaCha20");
        }

        for (size_t i = 0; i < n; ++i) {
            Player& p = *all[i];
            p.Drive(dt);
            p.world.wantedCars = p.sync.SuppressVehicles() ? 0 : cars;
            p.world.wantedPeds = p.sync.SuppressPeds() ? 0 : peds;
            p.world.Step(dt);
            Network(p, links[i], to);
            if (!scripts.empty()) p.scripts.Step(ent::EntitySync::Clock());
            p.sync.Create(p.Base(), 1);
            p.sync.Fast(p.Frame());
            if (g_now >= p.nextSlow) {
                p.nextSlow = g_now + 0.033;
                p.sync.Slow(p.Frame(), false, {}, p.logs);
            }
        }
        if (g_now >= nextLook) {
            // Between 70 and 100 there are cuts and reconnections. What went wrong before does not count afterwards.
            if (nextLook > 0.0 && !links[1].cut && (g_now < 70.0 || g_now > 100.0)) judge.Look(all, 0.25);
            else judge.Forget();
            nextLook = g_now + 0.25;
        }
        Sleep(12);
    }
    for (auto& p : all) {
        p->scripts.Shutdown();
        std::printf("%s ents=%zu created=%d deleted=%d %s\n", p->id.c_str(), p->world.ents.size(), p->world.created, p->world.deleted,
            p->logs.empty() ? "" : p->logs.back().c_str());
        if (std::getenv("SCARLETT_WORLD_LOG") == nullptr) continue;
        for (const auto& l : p->logs) std::printf("    %s\n", l.c_str());
        for (const auto& l : p->link.log) std::printf("  %s: %s\n", p->id.c_str(), l.c_str());
    }
    for (const auto& o : judge.offAt) std::printf("off@%d:%d ", o.first, o.second);
    std::printf("\nWORLD problems=%d entities_peak=%zu car_samples=%d off=%.2f%% failed=%d\n", judge.problems, judge.peak, judge.samples,
        judge.samples == 0 ? 0.0 : 100.0 * judge.offSamples / judge.samples, g_failed);
    return judge.problems == 0 && g_failed == 0 ? 0 : 4;
}
