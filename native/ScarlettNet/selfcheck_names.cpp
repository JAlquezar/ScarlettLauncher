// SPDX-License-Identifier: Apache-2.0
// The names over the heads: who is behind a wall has none, the turns of the lines of sight, and what each player chooses.
#include "NameSight.h"

#include <cstdio>
#include <set>

using namespace scarlett::sight;

static int g_failed = 0;
static void Check(bool ok, const char* what) { std::printf("%s %s\n", ok ? "OK  " : "FAIL", what); if (!ok) ++g_failed; }

int main() {
    {
        NameSight s;
        std::set<std::string> walls;
        auto look = [&](const std::string& id) { return walls.count(id) ? Line::Blocked : Line::Clear; };
        uint64_t t = 1000;
        Check(!s.Shows("a", t) && s.Tick(t, look) == 1 && s.Shows("a", t), "nobody has a name until they have been looked at, and that is in the same frame");
        walls.insert("a");
        bool early = false; uint64_t hidden = 0;
        for (uint64_t from = t; t < from + 1000 && hidden == 0; t += 16) { s.Tick(t, look); if (!s.Shows("a", t)) hidden = t - from; else if (t - from > 500) early = true; }
        Check(!early && hidden >= NameSight::kHideAfterMs && hidden <= 500, "behind a wall the name goes away, a moment later");
        walls.clear();
        uint64_t back = 0;
        for (uint64_t from = t; t < from + 1000 && back == 0; t += 16) { s.Tick(t, look); if (s.Shows("a", t)) back = t - from + 1; }
        Check(back > 0 && back <= 170, "and comes back as soon as it is seen");
        bool blinked = false;
        for (int i = 0; i < 200; ++i, t += 16) {
            if (i % 12 == 0) { if (walls.count("a")) walls.clear(); else if (i % 24 == 0) walls.insert("a"); }
            s.Tick(t, look); blinked = blinked || !s.Shows("a", t);
        }
        Check(!blinked, "a lamp post does not make it blink");
        walls.insert("b");
        s.Shows("b", t); s.Tick(t, look);
        Check(!s.Shows("b", t), "who arrives already behind a wall does not show for a moment");
        s.Shows("c", t); s.Tick(t, [](const std::string&) { return Line::Unknown; });
        Check(s.Shows("c", t), "when the game does not answer, the name stays");
    }
    {
        NameSight s;
        std::map<std::string, int> looks;
        int most = 0;
        uint64_t t = 1;
        for (int frame = 0; frame < 600; ++frame, t += 16) {
            for (int i = 0; i < 20; ++i) s.Shows("p" + std::to_string(i), t);
            most = (std::max)(most, s.Tick(t, [&](const std::string& id) { ++looks[id]; return Line::Clear; }));
        }
        int least = 1 << 30, top = 0;
        for (const auto& l : looks) { least = (std::min)(least, l.second); top = (std::max)(top, l.second); }
        Check(most <= NameSight::kLooksAFrame && looks.size() == 20 && top - least <= 1, "with twenty people near, two lines in each frame and all take turns");
        looks.clear();
        for (int frame = 0; frame < 600; ++frame, t += 16) { s.Shows("p3", t); s.Tick(t, [&](const std::string& id) { ++looks[id]; return Line::Clear; }); }
        Check(looks["p3"] >= 55 && looks["p3"] <= 66, "one alone is looked at six times a second");
        int others = 0; for (const auto& l : looks) if (l.first != "p3") others += l.second;
        Check(others <= 20, "and who is not on the screen costs nothing");
    }
    {
        NameSight s;
        Check(s.InRange(79, false) && !s.InRange(81, false) && s.InRange(119, true) && !s.InRange(121, true), "the distance is the usual one");
        NameChoices c; std::string said;
        Check(NameOrder(c, "/names 40", said) && c.metres == 40 && said.find("40 m") != std::string::npos, "/names 40");
        s.Choose(c);
        Check(s.InRange(39, true) && !s.InRange(41, true), "and then 40 metres, also in a car");
        NameOrder(c, "/names 9000", said); Check(c.metres == NameChoices::kMost, "not further than what is sent");
        NameOrder(c, "/names walls off", said); s.Choose(c);
        int looks = 0;
        Check(!c.walls && s.Shows("a", 5) && s.Tick(5, [&](const std::string&) { ++looks; return Line::Blocked; }) == 0 && looks == 0 && s.Shows("a", 9), "with the walls off, all are seen and no line is made");
        Check(NameChoices::Read(c.Text()) == c && NameChoices::Read("") == NameChoices{}, "what is chosen stays");
        Check(NameChoices::Read("rubbish\nnames\n") == NameChoices{} && NameChoices::Read("metres -5\r\nwalls off\r\n").walls == false, "a file with rubbish does no harm");
        NameOrder(c, "/names off", said); s.Choose(c);
        Check(!s.Shows("a", 9) && !s.InRange(1, false), "and they can be taken away");
        Check(NameOrder(c, "/names", said) && !c.on && said.size() > 20 && !NameOrder(c, "/namesake", said) && !NameOrder(c, "hello", said), "/names alone says how they are, and other lines are not ours");
    }
    std::printf("%s (%d failed)\n", g_failed ? "FAILED" : "ALL OK", g_failed);
    return g_failed ? 1 : 0;
}
