// SPDX-License-Identifier: Apache-2.0
// What each player chooses about the voice, and stays from one day to the next: which microphone, whether its noise goes away, and how
// loud each of the others is. In a file of text that can be read and changed by hand, next to the plugin.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <sstream>
#include <string>

namespace scarlett::voice {

struct VoiceChoices {
    std::string mic;                       // the identifier that Windows gives to it. Empty: the one that Windows has for talking
    bool clean = true;
    std::map<std::string, float> volumes;  // player, in small letters, and from 0 to 2

    static constexpr size_t kMost = 500;

    float VolumeOf(const std::string& id) const { const auto it = volumes.find(id); return it == volumes.end() ? 1.0f : it->second; }
    void SetVolume(const std::string& id, float v) {
        v = std::isfinite(v) ? (std::max)(0.0f, (std::min)(2.0f, v)) : 1.0f;
        if (std::fabs(v - 1.0f) < 0.005f) volumes.erase(id);
        else if (volumes.count(id) != 0 || volumes.size() < kMost) volumes[id] = v;
    }

    static VoiceChoices Read(const std::string& text) {
        VoiceChoices c;
        std::istringstream lines(text);
        for (std::string line; std::getline(lines, line);) {
            while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
            const size_t cut = line.find(' ');
            if (line.empty() || line[0] == '#' || cut == std::string::npos) continue;
            const std::string what = line.substr(0, cut), value = line.substr(cut + 1);
            if (what == "mic") c.mic = value;
            else if (what == "clean") c.clean = value != "off";
            else if (what == "volume") {
                const size_t at = value.rfind(' ');
                if (at != std::string::npos && at > 0) c.SetVolume(value.substr(0, at), static_cast<float>(std::atof(value.c_str() + at + 1)) / 100.0f);
            }
        }
        return c;
    }

    std::string Text() const {
        std::string t = "# Scarlett: your voice. In the game, /mic, /clean and /volume change it.\nclean ";
        t += clean ? "on\n" : "off\n";
        if (!mic.empty()) t += "mic " + mic + "\n";
        for (const auto& v : volumes) t += "volume " + v.first + " " + std::to_string(static_cast<int>(std::lround(v.second * 100.0f))) + "\n";
        return t;
    }
};

}  // namespace scarlett::voice
