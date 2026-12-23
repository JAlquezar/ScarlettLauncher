// SPDX-License-Identifier: Apache-2.0
// Development tool: the full synchronization between three players through a real ScarlettServer. What the first one does, and what
// the police of the first one does, has to be seen in the other two worlds once, in time and without hurting anybody twice.
// Usage: interop_live <dir with one folder per player> <host:port> <loss %> <delay ms> <cars> <peds> <id:token>...
#include "interop_player.h"

namespace {

int g_failed = 0;
void Expect(bool ok, const char* what) {
    std::printf("%s [%.1f] %s\n", ok ? "OK  " : "FAIL", g_now, what);
    if (!ok) ++g_failed;
}

uint64_t EntOf(Player& p, uint32_t id) {
    for (const auto& k : p.sync.List()) if (k.netId == id) return k.handle.lo;
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    if (argc < 10) { std::printf("three players are needed\n"); return 1; }
    WSADATA wsa{};
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) return 2;
    const std::string dir = argv[1], endpoint = argv[2];
    Link net;
    net.loss = std::atof(argv[3]) / 100.0;
    net.delayMs = std::atof(argv[4]);
    sockaddr_in to{};
    to.sin_family = AF_INET;
    to.sin_port = htons(static_cast<u_short>(std::atoi(endpoint.substr(endpoint.rfind(':') + 1).c_str())));
    inet_pton(AF_INET, endpoint.substr(0, endpoint.rfind(':')).c_str(), &to.sin_addr);

    std::vector<std::unique_ptr<Player>> all;
    uint64_t posts[3]{};
    for (int i = 7; i < argc && i < 10; ++i) {
        const std::string arg = argv[i];
        auto p = std::make_unique<Player>(static_cast<uint32_t>(i * 977));
        p->id = arg.substr(0, arg.find(':'));
        p->backend = std::make_unique<backend::IGameBackend>(p->Base());
        p->sync.Configure(p->backend.get(), {}, {});
        p->sync.SetSelf(p->id);
        p->makesBodies = true;
        abi::Ent& me = p->world.ents[p->world.player];
        me.x = static_cast<float>((i - 7) * 25);
        me.weapon = 50;
        p->sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
        u_long nonBlocking = 1;
        ioctlsocket(p->sock, FIONBIO, &nonBlocking);
        const std::string mods = dir + "\\" + p->id;
        p->session.Configure(std::wstring(mods.begin(), mods.end()), endpoint, p->id, arg.substr(arg.find(':') + 1));
        posts[i - 7] = p->world.Add(false, 0x9999, 20, 20, 0);
        p->world.Get(posts[i - 7])->object = true;
        all.push_back(std::move(p));
    }
    Player& a = *all[0];
    Player& b = *all[1];
    Player& c = *all[2];
    const auto me = [&]() -> abi::Ent& { return a.world.ents[a.world.player]; };
    const auto orders = [&](Player& p, const char* name) { return p.world.Count(name, p.bodies[a.id]); };

    uint64_t cop = 0, second = 0, car = 0;
    uint32_t copId = 0, carId = 0;
    int stage = 0, wasHurt = 0, wasShot = 0;
    const ULONGLONG start = ent::EntitySync::Clock();
    double previous = 0.0;
    timeBeginPeriod(1);
    const auto at = [&](double t, int s) { return g_now >= t && stage == s && ++stage != 0; };
    while (g_now < 41.0) {
        g_now = static_cast<double>(ent::EntitySync::Clock() - start) / 1000.0;
        const double dt = (std::min)(0.1, g_now - previous);
        previous = g_now;

        if (at(4.0, 0)) {
            Expect(a.live.On() && b.live.On() && c.live.On(), "the three of them agreed with the server");
            Expect(b.bodies.size() == 2 && c.bodies.size() == 2, "everybody has the copies of the rest");
            me().says["IsPedJumping"] = 1;
        }
        if (at(4.3, 1)) me().says.erase("IsPedJumping");
        if (at(5.5, 2)) {
            Expect(orders(b, "TaskJumpTo") == 1 && orders(c, "TaskJumpTo") == 1, "one jump is one jump in the other two worlds");
            me().says["GetIsTaskActive"] = 1;
        }
        if (at(6.5, 3)) {
            Expect(orders(b, "TaskIntoCover") == 1 && orders(c, "TaskIntoCover") == 1, "taking cover");
            me().says["IsPedReloading"] = 1;
        }
        if (at(9.0, 4)) {
            Expect(orders(b, "TaskReloadWeapon") == 1 && orders(c, "TaskReloadWeapon") == 1, "reloading behind it");
            Expect(orders(b, "TaskIntoCover") == 2 && orders(c, "TaskIntoCover") == 2 && b.live.DoingOf(a.id) == live::Move::Cover, "and still there afterwards");
            me().says.clear();
            // The police comes for the first one.
            a.world.wantedLevel = 2;
        }
        if (at(9.5, 5)) {
            cop = a.world.Add(false, abi::kFakePeds[1], -12, 0, 0);
            abi::Ent& e = *a.world.Get(cop);
            e.native = true;
            e.weapon = 50;
            e.says["IsPedInCombat"] = 1;
        }
        if (at(13.5, 6)) {
            copId = a.sync.NetIdOf(H(cop), 0);
            const uint64_t there = EntOf(b, copId), also = EntOf(c, copId);
            Expect(copId != 0 && there != 0 && also != 0, "the police of the first one exists in the three worlds");
            const abi::Ent* e = b.world.Get(there);
            Expect(e != nullptr && e->weapon == 50 && b.world.Count("Aim", there) > 0 && b.world.Count("Shoot", there) == 0, "it carries its weapon and aims");
            a.world.Get(cop)->shooting = true;
            wasShot = b.world.ents[b.world.player].health;
        }
        if (at(15.5, 7)) {
            const uint64_t there = EntOf(b, copId), also = EntOf(c, copId);
            Expect(b.world.Count("Shoot", there) > 3 && c.world.Count("Shoot", also) > 3, "everybody sees it shoot");
            const abi::Ent* victim = b.world.Get(b.bodies[a.id]);
            Expect(victim != nullptr && victim->health < 200 && b.world.ents[b.world.player].health == wasShot, "at the first one, and not at whoever is looking");
            Expect(me().health == 200, "what happens in the other worlds does not hurt the first one");
            // Another one goes for the second player, in the game of the first one.
            second = a.world.Add(false, abi::kFakePeds[1], 23, 3, 0);
            abi::Ent& e = *a.world.Get(second);
            e.native = true;
            e.weapon = 50;
            e.says["IsPedInCombat"] = 1;
        }
        if (at(19.0, 8)) {
            wasHurt = b.world.ents[b.world.player].health;
            abi::Ent& body = *a.world.Get(a.bodies[b.id]);
            body.health -= 30;
            body.hurtBy = second;
        }
        if (at(20.5, 9)) {
            Expect(b.world.ents[b.world.player].health == wasHurt - 30 && b.wounds == 30, "a policeman of one game hurts the player of another one, once");
            Expect(a.world.Get(a.bodies[b.id])->health == 200 && c.wounds == 0, "and only that player");
            a.world.Get(cop)->says.clear();
            a.world.Get(cop)->shooting = false;
            a.world.Get(second)->says.clear();
            a.world.wantedLevel = 0;
            a.world.Explode(5, 30, 40, 0);
        }
        if (at(22.0, 10)) {
            const auto one = [](Player& p) { return p.world.blasts.size() == 1 && p.world.blasts[0].type == 5 && std::hypot(p.world.blasts[0].x - 30, p.world.blasts[0].y - 40) < 1.5; };
            Expect(one(a) && one(b) && one(c), "an explosion is one explosion everywhere, in the same place");
            a.world.Get(posts[0])->broken = true;
            car = a.world.Add(true, abi::kFakeCars[0], me().x, me().y, 0);
            a.world.Sit(a.world.player, car, -1);
        }
        if (at(27.0, 11)) {
            Expect(b.world.Get(posts[1])->broken && c.world.Get(posts[2])->broken, "a broken lamp post is broken for everybody");
            carId = a.sync.NetIdOf(H(car), 0);
            abi::Ent& e = *a.world.Get(car);
            e.door[0] = 1;
            e.windows = 0x0803;
            e.marks = {game::kMarkLeft, game::kMarkRight};
            e.says["GetVehicleDirt"] = abi::World::Bits(0.7f);
            e.says["GetPetrolTankHealth"] = abi::World::Bits(300.0f);
        }
        if (at(30.0, 12)) {
            bool same = carId != 0;
            for (Player* p : {&b, &c}) {
                const abi::Ent* e = p->world.Get(EntOf(*p, carId));
                const abi::Ent& real = *a.world.Get(car);
                same = same && e != nullptr && e->door[0] > 0.9f && e->windows == real.windows && e->marks == real.marks &&
                    std::fabs(abi::World::Num(e->says.at("GetVehicleDirt")) - 0.7f) < 0.02f && std::fabs(abi::World::Num(e->says.at("GetPetrolTankHealth")) - 300) < 6;
            }
            Expect(same, "doors, windows, indicators, dirt and tank of a car are the same in the three worlds");
            a.world.Leave(a.world.player);
            a.world.Get(car)->health = 0;
            a.world.Get(car)->dead = true;
        }
        if (at(33.0, 13)) {
            bool wreck = true;
            for (Player* p : {&b, &c}) { const uint64_t e = EntOf(*p, carId); wreck = wreck && p->world.Get(e) != nullptr && p->world.Get(e)->dead && p->world.Count("ExplodeVehicle", e) == 1; }
            Expect(wreck, "a car that blows up is a wreck for everybody");
        }
        // The server switches it off at 34 and on again at 37.
        if (at(36.0, 14)) {
            Expect(!a.live.On() && !b.live.On() && !c.live.On(), "off with everybody inside");
            Expect(b.lived.holds.empty() && a.sync.Active(), "and the rest goes on as before");
        }
        if (at(40.0, 15)) Expect(a.live.On() && b.live.On() && c.live.On(), "on again");

        for (auto& one : all) {
            Player& p = *one;
            p.world.wantedCars = p.world.wantedPeds = 0;
            p.world.Step(dt);
            Network(p, net, to);
            p.sync.Create(p.Base(), 1);
            p.Live();
            p.sync.Fast(p.Frame());
            if (g_now >= p.nextSlow) {
                p.nextSlow = g_now + 0.033;
                p.sync.Slow(p.Frame(), false, p.BodyHandles(), p.logs);
            }
        }
        Sleep(12);
    }
    if (std::getenv("SCARLETT_WORLD_LOG") != nullptr) for (auto& p : all) for (const auto& l : p->logs) std::printf("    %s: %s\n", p->id.c_str(), l.c_str());
    std::printf("WORLD live failed=%d\n", g_failed);
    return g_failed == 0 ? 0 : 4;
}
