// SPDX-License-Identifier: Apache-2.0
// Which names are drawn over the heads of the others: not the ones of who is behind a wall, and as the player likes them. A few lines of
// sight in each frame, taking turns. Something has to be in front for a moment before a name goes away, so that a lamp post does not make
// it blink; it comes back at once.
#pragma once

#include "NativeI18n.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <map>
#include <sstream>
#include <string>
#include <vector>

namespace scarlett::sight {

/// What each player chooses, in a file of text next to the plugin.
struct NameChoices {
    bool on = true;
    bool walls = true;   // a wall hides them
    int metres = 0;      // 0: what is usual, 80 on foot and 120 in a car
    static constexpr int kLeast = 10, kMost = 300;

    static NameChoices Read(const std::string& text) {
        NameChoices c;
        std::istringstream lines(text);
        for (std::string what, value; lines >> what;) {
            if (what[0] == '#') { std::getline(lines, value); continue; }
            if (!(lines >> value)) break;
            if (what == "names") c.on = value != "off";
            else if (what == "walls") c.walls = value != "off";
            else if (what == "metres") c.metres = Metres(std::atoi(value.c_str()));
        }
        return c;
    }
    std::string Text() const {
        return std::string("# Scarlett: the names over the heads. In the game, /names changes it.\nnames ") + (on ? "on" : "off") + "\nwalls " + (walls ? "on" : "off") + "\nmetres " + std::to_string(metres) + "\n";
    }
    static int Metres(int m) { return m <= 0 ? 0 : (std::max)(kLeast, (std::min)(kMost, m)); }
    bool operator==(const NameChoices& o) const { return on == o.on && walls == o.walls && metres == o.metres; }
};

/// What a line from the camera to a head meets.
enum class Line : uint8_t { Unknown, Clear, Blocked };

/// The end of the line counts as the head itself: hair, a hat, or the glass of their car.
inline constexpr float kHeadRoom = 0.6f;

class NameSight {
public:
    static constexpr int kLooksAFrame = 2;
    static constexpr uint64_t kLookEveryMs = 150, kHideAfterMs = 200, kForgetMs = 2000;

    const NameChoices& Choices() const { return choices_; }
    void Choose(const NameChoices& c) { choices_ = c; if (!c.walls) seen_.clear(); }

    bool InRange(float metres, bool inCar) const {
        return choices_.on && metres <= (choices_.metres > 0 ? static_cast<float>(choices_.metres) : inCar ? 120.0f : 80.0f);
    }

    /// Asks for a name and says whether it is drawn now. Who is not asked for any more is forgotten.
    bool Shows(const std::string& id, uint64_t nowMs) {
        if (!choices_.on) return false;
        if (!choices_.walls) return true;
        Seen& s = seen_[id];
        s.askedMs = nowMs;
        return s.looked && !s.hidden;
    }

    /// @param look (id) -> Line, which costs: at most two in each frame, first who has waited the longest
    template <class Look>
    int Tick(uint64_t nowMs, Look&& look) {
        for (auto it = seen_.begin(); it != seen_.end();) it = nowMs - it->second.askedMs > kForgetMs ? seen_.erase(it) : std::next(it);
        int done = 0;
        for (; done < kLooksAFrame; ++done) {
            auto next = seen_.end();
            for (auto it = seen_.begin(); it != seen_.end(); ++it) {
                const Seen& s = it->second;
                if (s.askedMs != nowMs && nowMs - s.askedMs > kLookEveryMs) continue;  // not on the screen now
                if (s.looked && nowMs - s.lookedMs < kLookEveryMs) continue;
                if (next == seen_.end() || !s.looked && next->second.looked || s.looked == next->second.looked && s.lookedMs < next->second.lookedMs) next = it;
            }
            if (next == seen_.end()) break;
            Note(next->second, nowMs, look(next->first));
        }
        return done;
    }

private:
    struct Seen { uint64_t askedMs = 0, lookedMs = 0, blockedMs = 0; bool looked = false, hidden = false; };

    static void Note(Seen& s, uint64_t nowMs, Line line) {
        const bool first = !s.looked;
        s.looked = true;
        s.lookedMs = nowMs;
        if (line == Line::Clear) { s.blockedMs = 0; s.hidden = false; }
        else if (line == Line::Blocked) {
            if (s.blockedMs == 0) s.blockedMs = nowMs;
            s.hidden = s.hidden || first || nowMs - s.blockedMs >= kHideAfterMs;
        }
    }

    NameChoices choices_;
    std::map<std::string, Seen> seen_;
};

/// /names: on, off, walls on, walls off, a number of metres, or nothing to know how they are.
/// @returns false when the line is another thing
inline bool NameOrder(NameChoices& c, const std::string& line, std::string& answer) {
    std::istringstream words(line);
    std::string order, what, value;
    words >> order >> what >> value;
    if (order != "/names") return false;
    if (what == "on" || what == "off") c.on = what == "on";
    else if (what == "walls" && (value == "on" || value == "off")) c.walls = value == "on";
    else if (what == "usual") c.metres = 0;
    else if (std::atoi(what.c_str()) > 0) { c.metres = NameChoices::Metres(std::atoi(what.c_str())); c.on = true; }
    answer = !c.on ? i18n::Tr("Names over the heads: no", "Nombres sobre las cabezas: no")
                   : std::string(i18n::Tr("Names over the heads: up to ", "Nombres sobre las cabezas: hasta ")) + (c.metres > 0 ? std::to_string(c.metres) : std::string("80")) + " m, "
                         + (c.walls ? i18n::Tr("not through walls", "no a trav\xC3\xA9s de las paredes") : i18n::Tr("also through walls", "tambi\xC3\xA9n a trav\xC3\xA9s de las paredes"));
    if (what.empty()) answer += i18n::Tr(". Change it with /names on, off, walls on, walls off or a number of metres", ". C\xC3\xA1mbialo con /names on, off, walls on, walls off o un n\xC3\xBAmero de metros");
    return true;
}

}  // namespace scarlett::sight
