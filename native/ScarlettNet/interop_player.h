// SPDX-License-Identifier: Apache-2.0
// Development tool: one player of the interop programs. It has an invented world, the real EntitySync and LiveSync, the real SNET2
// client and a network with loss and delay.
#pragma once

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
#include "LiveSync.h"
#include "ScriptWorld.h"
#include "Snet2Protocol.h"

#include <cstdio>
#include <cstdlib>
#include <deque>
#include <memory>

using namespace scarlett;
using abi::H;

struct Link {
    double loss = 0.0, delayMs = 0.0;
    bool cut = false;
};

inline double g_now = 0.0;

/// What the scripts see of an invented world. Only the functions that the test resource uses.
struct ScriptLink : script::GameLink {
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
inline script::Engine g_engine;

struct Player {
    std::string id;
    abi::World world;
    scarlett::trace::WorldLog diary;
    ent::EntitySync sync;
    live::LiveSync live{sync};
    live::LiveSync::Result lived;
    std::map<std::string, net::MovementNode> others;  // the last movement of each
    std::map<std::string, uint64_t> bodies;           // the copies of the players, only when the program makes them
    bool makesBodies = false, reloads = false;
    int wounds = 0;
    std::unique_ptr<ScriptLink> linked;
    ScriptLink& link;
    script::World scripts;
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

    explicit Player(uint32_t seed) : world(seed), linked(std::make_unique<ScriptLink>(world, sync)), link(*linked), scripts(link, g_engine) {}
    /// With another game for the scripts, and pages. `make` gets the world and the entities of this player.
    template <class Make>
    Player(uint32_t seed, Make&& make, script::PageLink* pages) : world(seed), linked(make(world, sync)), link(*linked), scripts(link, g_engine, pages) {}
    uintptr_t Base() { return reinterpret_cast<uintptr_t>(&world); }
    uint64_t Car() { return world.Get(world.player)->in; }
    int Seat() {
        if (const abi::Ent* car = world.Get(Car())) for (const auto& s : car->seats) if (s.second == world.player) return s.first;
        return -99;
    }

    /// With SCARLETT_LOGS the log of the world is written like in the game, to compare it with the one of the server.
    void KeepDiary(const std::string& mods) {
        if (std::getenv("SCARLETT_LOGS") == nullptr) return;
        const std::wstring folder(mods.begin(), mods.end());
        CreateDirectoryW(folder.c_str(), nullptr);
        diary.Configure(folder);
        sync.SetLog(&diary);
        live.SetLog(&diary);
    }

    ent::EntitySync::Frame Frame() {
        diary.Flush();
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

    /// What RemotePeers does in the plugin, without its smoothness: a body for each player, where its player is.
    void Bodies() {
        for (const auto& kv : others) {
            uint64_t& body = bodies[kv.first];
            abi::Ent* e = world.Get(body);
            if (e == nullptr) {
                body = world.Add(false, abi::kFakePeds[0], kv.second.x, kv.second.y, 0);
                e = world.Get(body);
                e->mission = true;
            }
            const bool held = std::any_of(lived.holds.begin(), lived.holds.end(), [&](const auto& h) { return h.first == kv.first; });
            if (e->in == 0 && !held) { e->x = static_cast<float>(kv.second.x); e->y = static_cast<float>(kv.second.y); }
        }
    }
    std::vector<ent::NativeHandle> BodyHandles() const {
        std::vector<ent::NativeHandle> out;
        for (const auto& kv : bodies) out.push_back(H(kv.second));
        return out;
    }

    /// The same order as in the plugin: first this, and then the usual passes.
    void Live() {
        std::vector<live::PeerView> peers;
        if (makesBodies) Bodies();
        for (const auto& kv : bodies) {
            const net::MovementNode& m = others[kv.first];
            live::PeerView v;
            v.id = kv.first;
            v.ped = H(kv.second);
            v.alive = m.health > 0;
            v.weapon = m.weaponHash;
            v.x = m.x; v.y = m.y; v.z = m.z; v.heading = m.headingRad; v.vx = m.velX; v.vy = m.velY;
            peers.push_back(v);
        }
        const ent::EntitySync::Frame g = Frame();
        live::LiveSync::Frame f;
        f.base = g.base; f.now = g.now; f.ped = g.ped; f.vehicle = g.vehicle; f.pos = g.pos;
        f.postures = session.Agreed(net::kCapPosture);
        f.people = session.Agreed(net::kCapNpcPosture);
        live.Create(f.base, f.now, 1);
        lived = live.Step(f, peers);
        for (const auto& w : lived.wounds) wounds += w.amount;
        for (auto& l : live.TakeLogs()) logs.push_back(std::move(l));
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

inline void Enter(Player& p, uint64_t car) {
    if (abi::Ent* c = p.world.Get(car)) { p.world.ents[p.world.player].x = c->x; p.world.ents[p.world.player].y = c->y; p.world.Sit(p.world.player, car, -1); }
}
inline std::mt19937 g_rng(7);
inline double Chance() { return std::uniform_real_distribution<double>(0, 1)(g_rng); }

inline void Queue(std::deque<std::pair<double, std::vector<uint8_t>>>& q, const Link& l, std::vector<uint8_t> d) {
    if (d.empty() || l.cut || Chance() < l.loss) return;
    q.emplace_back(g_now + l.delayMs / 1000.0 * (0.5 + Chance()), std::move(d));
}

inline void Network(Player& p, const Link& l, const sockaddr_in& to) {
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
        if (res.handshakeCompletedNow) { p.sync.OnNewSession(); p.live.OnNewSession(); p.scripts.OnNewSession("interop"); }
        if (p.runsScripts) for (auto& m : res.scriptMessages) if (m.tag != script::kTagLoadScreen) p.scripts.OnMessage(m.tag, std::move(m.payload));
        for (auto& m : res.entityMessages) p.sync.OnMessage(m.tag, std::move(m.payload));
        for (auto& m : res.liveMessages) p.live.OnMessage(m.tag, std::move(m.payload));
        for (auto& m : res.movements) if (m.playerId != p.id) p.others[m.playerId] = m;
    }
    p.session.SetEntityTraffic(p.sync.Active());
    for (auto& d : p.session.StepHandshakeAndMaintenance(now)) Queue(p.toServer, l, std::move(d));
    auto out = p.sync.TakeOutgoing();
    auto acts = p.live.TakeOutgoing();
    if (p.session.IsConnected()) {
        std::vector<net::Tlv> poses;
        const auto send = [&](auto& list) {
            for (auto& o : list) {
                if (o.reliable) p.session.SendReliable(o.tag, std::move(o.payload));
                else poses.push_back(net::Tlv{o.tag, std::move(o.payload)});
            }
        };
        send(out);
        send(acts);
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
            mv.health = p.makesBodies ? p.world.ents[p.world.player].health : 200;
            mv.weaponHash = p.world.ents[p.world.player].weapon;
            mv.wantedLevel = static_cast<uint8_t>(p.world.wantedLevel);
            Queue(p.toServer, l, p.session.SealMovementPacket(mv));
        }
    }
    for (auto it = p.toServer.begin(); it != p.toServer.end();) {
        if (it->first > g_now) { ++it; continue; }
        sendto(p.sock, reinterpret_cast<const char*>(it->second.data()), static_cast<int>(it->second.size()), 0, reinterpret_cast<const sockaddr*>(&to), sizeof(to));
        it = p.toServer.erase(it);
    }
}
