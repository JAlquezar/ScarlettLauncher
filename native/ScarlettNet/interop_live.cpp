// SPDX-License-Identifier: Apache-2.0
// Development tool: the full synchronization between three players through a real ScarlettServer. What the first one does, and what
// the police of the first one does, has to be seen in the other two worlds once, in time and without hurting anybody twice.
// Usage: interop_live <dir with one folder per player> <host:port> <loss %> <delay ms> <cars> <peds> <id:token>...
#include "interop_player.h"
#include "fake_doll.h"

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
    uint64_t posts[3]{}, bins[3]{};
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
        p->KeepDiary(mods);
        posts[i - 7] = p->world.Add(false, 0x9999, 20, 20, 0);
        p->world.Get(posts[i - 7])->object = true;
        bins[i - 7] = p->world.Add(false, 0x5555, 52, 0, 0);
        p->world.Get(bins[i - 7])->object = true;
        all.push_back(std::move(p));
    }
    Player& a = *all[0];
    Player& b = *all[1];
    Player& c = *all[2];
    const auto me = [&]() -> abi::Ent& { return a.world.ents[a.world.player]; };
    const auto orders = [&](Player& p, const char* name) { return p.world.Count(name, p.bodies[a.id]); };

    // The policeman has a skeleton in the three worlds, and only the first one moves it.
    static body::Stage stages[3];
    for (int i = 0; i < 3; ++i) all[static_cast<size_t>(i)]->live.Bodies().SetStage(stages[i]);
    body::Doll copBody, copCopy[2];
    std::deque<std::vector<body::Spot>> film;
    double apart = 0;
    int frames = 0, posed[2]{};

    uint64_t cop = 0, second = 0, car = 0, other = 0;
    uint32_t copId = 0, carId = 0, otherId = 0;
    double nickAt = 0, lastNick = 0.0;
    int nicks = 0;
    size_t heard[2]{};
    int stage = 0, wasHurt = 0, wasShot = 0;
    double onAt[3]{}, heardAt[2]{};
    double hitAt = 0, blastAt = 0, hitTook = 0, blastTook[2]{};
    double ruinAt = 0, ruinTook[2]{}, longest = 0;  // the car of another player: until it blows up for its owner, and until the rest sees it
    const ULONGLONG start = ent::EntitySync::Clock();
    double previous = 0.0;
    timeBeginPeriod(1);
    // The first seconds are to connect: with much loss that takes a while, and the first second of a player tells no jumps.
    const auto at = [&](double t, int s) { return g_now >= t && stage == s && ++stage != 0; };
    while (g_now < 47.0) {
        g_now = static_cast<double>(ent::EntitySync::Clock() - start) / 1000.0;
        const double dt = (std::min)(0.1, g_now - previous);
        longest = (std::max)(longest, g_now - previous);
        previous = g_now;

        if (at(7.0, 0)) {
            Expect(a.live.On() && b.live.On() && c.live.On(), "the three of them agreed with the server");
            Expect(b.bodies.size() == 2 && c.bodies.size() == 2, "everybody has the copies of the rest");
            me().says["IsPedJumping"] = 1;
        }
        if (at(7.3, 1)) me().says.erase("IsPedJumping");
        if (at(8.5, 2)) {
            // A copy tries more than one order until it finds the one that works in this game: what counts is how often it goes up.
            const auto leaps = [&](Player& p) { return p.world.ents[p.bodies[a.id]].leaps; };
            const bool once = leaps(b) == 1 && leaps(c) == 1;
            Expect(once, "one jump is one jump in the other two worlds");
            if (!once) std::printf("     native: jumps=%d/%d on since %.1f/%.1f/%.1f heard since %.1f/%.1f\n", orders(b, "TaskJumpTo"), orders(c, "TaskJumpTo"), onAt[0], onAt[1], onAt[2], heardAt[0], heardAt[1]);
            me().says["GetIsTaskActive"] = 1;
        }
        if (at(9.5, 3)) {
            Expect(orders(b, "TaskIntoCover") == 1 && orders(c, "TaskIntoCover") == 1, "taking cover");
            me().says["IsPedReloading"] = 1;
        }
        if (at(12.0, 4)) {
            Expect(orders(b, "TaskReloadWeapon") == 1 && orders(c, "TaskReloadWeapon") == 1, "reloading behind it");
            Expect(orders(b, "TaskIntoCover") == 2 && orders(c, "TaskIntoCover") == 2 && b.live.DoingOf(a.id) == live::Move::Cover, "and still there afterwards");
            if (orders(b, "TaskIntoCover") != 2 || orders(c, "TaskIntoCover") != 2) std::printf("     native: cover=%d/%d doing=%d longest_frame=%.0fms\n", orders(b, "TaskIntoCover"), orders(c, "TaskIntoCover"), int(b.live.DoingOf(a.id)), longest * 1000);
            me().says.clear();
            // The police comes for the first one.
            a.world.wantedLevel = 2;
        }
        if (at(12.5, 5)) {
            cop = a.world.Add(false, abi::kFakePeds[1], -12, 0, 0);
            abi::Ent& e = *a.world.Get(cop);
            e.native = true;
            e.weapon = 50;
            e.skeleton = copBody.Skeleton();
            e.says["IsPedInCombat"] = 1;
        }
        if (at(16.5, 6)) {
            copId = a.sync.NetIdOf(H(cop), 0);
            const uint64_t there = EntOf(b, copId), also = EntOf(c, copId);
            Expect(copId != 0 && there != 0 && also != 0, "the police of the first one exists in the three worlds");
            const abi::Ent* e = b.world.Get(there);
            Expect(e != nullptr && e->weapon == 50 && b.world.Count("Aim", there) > 0 && b.world.Count("Shoot", there) == 0, "it carries its weapon and aims");
            a.world.Get(cop)->shooting = true;
            wasShot = b.world.ents[b.world.player].health;
        }
        if (at(18.5, 7)) {
            const uint64_t there = EntOf(b, copId), also = EntOf(c, copId);
            Expect(b.world.Count("Shoot", there) > 3 && c.world.Count("Shoot", also) > 3, "everybody sees it shoot");
            bool aimed = true;
            for (Player* p : {&b, &c})
                for (const auto& o : p->world.orders)
                    if (o.name == "Shoot" && o.ent == EntOf(*p, copId)) aimed = aimed && std::hypot(abi::World::Num(o.cells[0]) - me().x, abi::World::Num(o.cells[1]) - me().y) < 1.5;
            Expect(aimed && b.world.ents[b.world.player].health == wasShot, "at the first one, and not at whoever is looking");
            Expect(me().health == 200, "what happens in the other worlds does not hurt the first one");
            // Another one goes for the second player, in the game of the first one.
            second = a.world.Add(false, abi::kFakePeds[1], 23, 3, 0);
            abi::Ent& e = *a.world.Get(second);
            e.native = true;
            e.weapon = 50;
            e.says["IsPedInCombat"] = 1;
            // The copy of the second one hits a policeman of the first one, only in the world of the first one.
            abi::Ent& hit = *a.world.Get(cop);
            hit.health -= 15;
            hit.hurtBy = a.bodies[b.id];
        }
        if (at(22.0, 8)) {
            Expect(a.world.Get(cop)->health == 200, "the blow of a copy does not count where it is only a copy");
            wasHurt = b.world.ents[b.world.player].health;
            abi::Ent& body = *a.world.Get(a.bodies[b.id]);
            body.health -= 30;
            body.hurtBy = second;
            hitAt = g_now;
        }
        if (at(25.0, 9)) {
            Expect(b.world.ents[b.world.player].health == wasHurt - 30 && b.wounds == 30, "a policeman of one game hurts the player of another one, once");
            Expect(a.world.Get(a.bodies[b.id])->health == 200 && c.wounds == 0, "and only that player");
            a.world.Get(cop)->says.clear();
            a.world.Get(cop)->shooting = false;
            a.world.Get(second)->says.clear();
            a.world.wantedLevel = 0;
            a.world.Explode(5, 30, 40, 0);
            blastAt = g_now;
        }
        if (at(28.0, 10)) {
            Expect(posed[0] > 100 && frames > 0 && apart / frames < 0.03 && posed[1] == 0, "the policeman has in the second world the body that he has in the first one, and not where he is far away");
            std::printf("     %d frames, %.1f mm on average; in the third one %d\n", posed[0], frames > 0 ? 1000 * apart / frames : 0.0, posed[1]);
            const auto one = [](Player& p) { return p.world.blasts.size() == 1 && p.world.blasts[0].type == 5 && std::hypot(p.world.blasts[0].x - 30, p.world.blasts[0].y - 40) < 1.5; };
            const bool same = one(a) && one(b) && one(c);
            Expect(same, "an explosion is one explosion everywhere, in the same place");
            if (!same) for (Player* p : {&a, &b, &c}) for (const auto& x : p->world.blasts) std::printf("     %s: type=%u at %.1f %.1f, second %.2f of its world\n", p->id.c_str(), x.type, x.x, x.y, x.at);
            a.world.Get(posts[0])->broken = true;
            car = a.world.Add(true, abi::kFakeCars[0], me().x, me().y, 0);
            a.world.Sit(a.world.player, car, -1);
            const abi::Ent& him = b.world.ents[b.world.player];
            other = b.world.Add(true, abi::kFakeCars[1], him.x, him.y + 30, 0);
            b.world.Sit(b.world.player, other, -1);
        }
        // The third one pushes a bin along the pavement, two metres.
        if (g_now > 29.0 && g_now < 31.0) c.world.Get(bins[2])->x = 52.0f + static_cast<float>(g_now - 29.0);
        // And then gets onto the car of the first one.
        if (carId == 0 && g_now > 31.5) carId = a.sync.NetIdOf(H(car), 0);
        if (g_now > 31.5 && g_now < 33.5) {
            abi::Ent& he = c.world.ents[c.world.player];
            if (const abi::Ent* under = c.world.Get(EntOf(c, carId))) { he.on = EntOf(c, carId); he.x = under->x; he.y = under->y - 1; he.z = 1; }
        } else if (c.world.ents[c.world.player].on != 0) { abi::Ent& he = c.world.ents[c.world.player]; he.on = 0; he.x = 50; he.y = he.z = 0; }
        if (at(33.0, 11)) {
            const float left = c.world.Get(bins[2])->x;
            Expect(left > 53.9f && std::fabs(a.world.Get(bins[0])->x - left) < 0.02f && std::fabs(b.world.Get(bins[1])->x - left) < 0.02f, "a bin that somebody pushes ends in the same place for everybody");
            Expect(b.world.Get(b.bodies[c.id])->on != 0 && b.world.Get(b.bodies[c.id])->on == EntOf(b, carId) && a.world.Get(a.bodies[c.id])->on == car, "somebody who stands on a car goes on it for everybody");
            Expect(b.world.Get(posts[1])->broken && c.world.Get(posts[2])->broken, "a broken lamp post is broken for everybody");
            otherId = b.sync.NetIdOf(H(other), 0);
            // Something ruins the copy of a car, only in the world of the first one.
            heard[0] = b.world.blasts.size();
            heard[1] = c.world.blasts.size();
            abi::Ent* copy = a.world.Get(EntOf(a, otherId));
            Expect(copy != nullptr && copy->tank > 0.9f && !copy->dead, "the car of the second one exists for the first one");
            if (copy != nullptr) copy->tank = 0;
            abi::Ent& e = *a.world.Get(car);
            e.door[0] = 1;
            e.windows = 0x0803;
            e.marks = {game::kMarkLeft, game::kMarkRight};
            e.says["GetVehicleDirt"] = abi::World::Bits(0.7f);
            e.tank = 0.3f;
            e.engine = 0.6f;
            e.body = 0.97f;
            for (int i = 0; i < 160; ++i) e.bent.push_back({0.01f * i, 0.9f, -0.4f});
            e.loose = {0x5EA70001u};
        }
        // Many small hits before the last one: none of them is worth a message by itself.
        if (g_now > nickAt && nicks < 10 && otherId != 0 && g_now > 33.0) {
            lastNick = g_now;
            nickAt = 33.0 + 0.25 * (nicks + 1);  // by the clock: in a slow computer, the delays of one are not added to the next
            if (abi::Ent* e = c.world.Get(EntOf(c, otherId))) { ++nicks; e->engine -= 0.017f; e->body -= 0.017f; e->hurtBy = c.world.player; }
        }
        // The sum is looked at once the last hit got there, and if it does not, two seconds later.
        const auto whole = [&] { const abi::Ent* e = b.world.Get(other); return e != nullptr && std::fabs(e->engine - 0.83f) < 0.02f; };
        const bool onItsWay = g_now < 38.0 && (nicks < 10 || g_now - lastNick < (whole() ? 0.7 : 2.0));
        if (!onItsWay && at(36.0, 12)) {
            bool same = carId != 0;
            for (Player* p : {&b, &c}) {
                const abi::Ent* e = p->world.Get(EntOf(*p, carId));
                const abi::Ent& real = *a.world.Get(car);
                same = same && e != nullptr && e->door[0] > 0.9f && e->windows == real.windows && e->marks == real.marks &&
                    std::fabs(abi::World::Num(e->says.at("GetVehicleDirt")) - 0.7f) < 0.02f && std::fabs(e->tank - 0.3f) < 0.01f &&
                    std::fabs(e->engine - 0.6f) < 0.03f && std::fabs(e->body - 0.97f) < 0.03f && !e->dead;
            }
            Expect(same, "doors, windows, indicators, dirt, tank, engine and body of a car are the same in the three worlds");
            bool bent = true;
            for (Player* p : {&b, &c}) {
                const abi::Ent* e = p->world.Get(EntOf(*p, carId));
                bent = bent && e != nullptr && e->bent.size() == 160 && std::fabs(e->bent[100][0] - 1.0f) < 0.002f && e->loose.size() == 1;
            }
            Expect(bent, "and its dents and the part that came off");
            Expect(b.world.Get(b.bodies[c.id])->on == 0 && a.world.Get(a.bodies[c.id])->on == 0, "whoever gets off the car gets off it for everybody");
            const abi::Ent& real = *b.world.Get(other);
            Expect(a.world.burst == 1 && !real.dead && b.world.blasts.size() == heard[0] && c.world.blasts.size() == heard[1],
                "a copy that breaks where it is only a copy breaks nothing else, and nobody hears it");
            char told[160];
            std::snprintf(told, sizeof told, "many small hits of another player add up on the car of its owner (%d, the last one %.2f s ago: %.3f, and %.3f in its copy)", nicks, g_now - lastNick, real.engine, c.world.Get(EntOf(c, otherId)) ? c.world.Get(EntOf(c, otherId))->engine : -1.0f);
            Expect(nicks == 10 && std::fabs(real.engine - 0.83f) < 0.02f, told);
            b.world.Leave(b.world.player);
            abi::Ent* copy = c.world.Get(EntOf(c, otherId));
            if (copy != nullptr) { copy->health = 0; copy->dead = true; copy->engine = copy->body = 0; copy->hurtBy = c.world.player; }
            ruinAt = g_now;
            a.world.Leave(a.world.player);
            a.world.Get(car)->health = 0;
            a.world.Get(car)->dead = true;
        }
        if (at(39.0, 13)) {
            bool wreck = true;
            for (Player* p : {&b, &c}) { const uint64_t e = EntOf(*p, carId); wreck = wreck && p->world.Get(e) != nullptr && p->world.Get(e)->dead && p->world.Count("ExplodeVehicle", e) == 1; }
            Expect(wreck, "a car that blows up is a wreck for everybody");
            bool ruined = b.world.Get(other)->dead && b.world.Count("ExplodeVehicle", other) == 1;
            for (Player* p : {&a, &c}) { const abi::Ent* e = p->world.Get(EntOf(*p, otherId)); ruined = ruined && e != nullptr && e->dead; }
            Expect(ruined, "whoever blows up the car of another player blows it up for everybody, once");
            if (!ruined) for (Player* p : {&a, &b, &c}) {
                const uint64_t is = p == &b ? other : EntOf(*p, otherId);
                const abi::Ent* e = p->world.Get(is);
                std::printf("     %s: there=%d dead=%d engine=%.2f mine=%d blown=%d\n", p->id.c_str(), e != nullptr, e != nullptr && e->dead, e != nullptr ? e->engine : -1.0f, p->sync.NetIdOf(H(is), 0) == otherId, int(p->world.Count("ExplodeVehicle", is)));
            }
        }
        // The server switches it off at 40 and on again at 43.
        if (at(42.0, 14)) {
            Expect(!a.live.On() && !b.live.On() && !c.live.On(), "off with everybody inside");
            Expect(b.lived.holds.empty() && a.sync.Active(), "and the rest goes on as before");
        }
        if (at(46.0, 15)) Expect(a.live.On() && b.live.On() && c.live.On(), "on again");

        for (int i = 0; i < 3; ++i) if (onAt[i] == 0 && all[i]->live.On()) onAt[i] = g_now;
        if (heardAt[0] == 0 && b.live.Knows(a.id)) heardAt[0] = g_now;
        if (heardAt[1] == 0 && c.live.Knows(a.id)) heardAt[1] = g_now;
        // A lost message arrives later, and with much loss it may be lost twice: how late is part of the result.
        if (ruinAt != 0 && ruinTook[0] == 0 && b.world.Get(other)->dead) ruinTook[0] = g_now - ruinAt;
        if (ruinAt != 0 && ruinTook[1] == 0) { const abi::Ent* e = a.world.Get(EntOf(a, otherId)); if (e != nullptr && e->dead) ruinTook[1] = g_now - ruinAt; }
        if (hitTook == 0 && b.wounds > 0) hitTook = g_now - hitAt;
        if (blastTook[0] == 0 && !b.world.blasts.empty()) blastTook[0] = g_now - blastAt;
        if (blastTook[1] == 0 && !c.world.blasts.empty()) blastTook[1] = g_now - blastAt;

        for (auto& one : all) {
            Player& p = *one;
            p.world.wantedCars = p.world.wantedPeds = 0;
            p.world.Step(dt);
            Network(p, net, to);
            p.sync.Create(p.Base(), 1);
            const size_t who = static_cast<size_t>(&one - all.data());
            if (who == 0) {
                copBody.Frame(g_now, 1.0f, stages[0]);
                std::vector<body::Spot> now;
                for (int k = 0; k < body::Doll::kTotal; ++k) now.push_back(copBody.slotOf[static_cast<size_t>(k)] >= 0 ? copBody.Placed(k) : body::Spot{});
                film.push_back(std::move(now));
                if (film.size() > 90) film.pop_front();
            } else if (abi::Ent* e = copId != 0 ? p.world.Get(EntOf(p, copId)) : nullptr) e->skeleton = copCopy[who - 1].Skeleton();
            p.Live();
            if (who != 0 && copId != 0 && g_now > 20 && g_now < 28) {
                body::Doll& doll = copCopy[who - 1];
                doll.Frame(g_now * 1.3 + 2, 0.4f, stages[who]);
                if (stages[who].Taken() != 0) ++posed[who - 1];
                if (who == 1 && stages[1].Taken() != 0) {
                    double best = 9;
                    for (const auto& then : film) {
                        double sum = 0; int n = 0;
                        for (int k = 0; k < body::Doll::kTotal; ++k) if (doll.slotOf[static_cast<size_t>(k)] >= 0) { sum += body::Apart(doll.Placed(k), then[static_cast<size_t>(k)]); ++n; }
                        best = (std::min)(best, sum / n);
                    }
                    apart += best;
                    ++frames;
                }
            }
            p.sync.Fast(p.Frame());
            if (g_now >= p.nextSlow) {
                p.nextSlow = g_now + 0.033;
                p.sync.Slow(p.Frame(), false, p.BodyHandles(), p.logs);
            }
        }
        Sleep(12);
    }
    if (std::getenv("SCARLETT_WORLD_LOG") != nullptr) for (auto& p : all) for (const auto& l : p->logs) std::printf("    %s: %s\n", p->id.c_str(), l.c_str());
    std::printf("WORLD live failed=%d hit=%.0fms explosion=%.0f/%.0fms wreck=%.0f/%.0fms longest_frame=%.0fms\n", g_failed, hitTook * 1000, blastTook[0] * 1000, blastTook[1] * 1000, ruinTook[0] * 1000, ruinTook[1] * 1000, longest * 1000);
    return g_failed == 0 ? 0 : 4;
}
