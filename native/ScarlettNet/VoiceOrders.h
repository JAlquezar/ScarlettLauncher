// SPDX-License-Identifier: Apache-2.0
// What a player writes about their own voice: /mic and /clean. They work in any server, also in one without resources.
#pragma once

#include "NativeI18n.h"
#include "VoiceEngine.h"

#include <cstdlib>
#include <string>
#include <vector>

namespace scarlett::voice {

/// @param answer what to tell them, line by line
/// @returns false when it is not one of these
inline bool VoiceOrder(VoiceEngine& voice, const std::string& line, std::vector<std::string>& answer) {
    const size_t cut = line.find(' ');
    const std::string order = line.substr(0, cut);
    std::string what = cut == std::string::npos ? "" : line.substr(line.find_first_not_of(' ', cut) == std::string::npos ? line.size() : line.find_first_not_of(' ', cut));
    while (!what.empty() && what.back() == ' ') what.pop_back();
    if (order == "/clean") {
        if (what == "on" || what == "off") {
            if (!voice.SetClean(what == "on") && what == "on") answer.push_back(i18n::Tr("This copy of scarlett_opus.dll cannot take the noise away. Update the launcher", "Esta copia de scarlett_opus.dll no sabe quitar el ruido. Actualiza el launcher"));
            else answer.push_back(what == "on" ? i18n::Tr("The noise of your microphone goes away", "Se quita el ruido de tu micr\xC3\xB3""fono") : i18n::Tr("Your microphone goes as it is, with its noise", "Tu micr\xC3\xB3""fono va tal cual, con su ruido"));
        } else answer.push_back(std::string(voice.Clean() ? i18n::Tr("The noise of your microphone goes away", "Se quita el ruido de tu micr\xC3\xB3""fono") : i18n::Tr("Your microphone goes as it is, with its noise", "Tu micr\xC3\xB3""fono va tal cual, con su ruido")) + "  (/clean on, /clean off)");
        return true;
    }
    if (order != "/mic") return false;
    const std::vector<Microphone> all = voice.Microphones();
    if (what == "default" || what == "0") {
        voice.ChooseMicrophone("");
        answer.push_back(i18n::Tr("Microphone: the one of Windows", "Micr\xC3\xB3""fono: el de Windows"));
        return true;
    }
    if (!what.empty()) {
        const int n = std::atoi(what.c_str());
        if (n >= 1 && n <= int(all.size())) {
            voice.ChooseMicrophone(all[size_t(n) - 1].id);
            answer.push_back(i18n::Tr("Microphone: ", "Micr\xC3\xB3""fono: ") + all[size_t(n) - 1].name);
            return true;
        }
    }
    if (all.empty()) { answer.push_back(i18n::Tr("Windows does not see any microphone", "Windows no ve ning\xC3\xBAn micr\xC3\xB3""fono")); return true; }
    bool some = false;
    for (const Microphone& m : all) some = some || m.chosen;
    answer.push_back(std::string("0. ") + i18n::Tr("The one of Windows", "El de Windows") + (some ? "" : " <"));
    for (size_t i = 0; i < all.size(); ++i) answer.push_back(std::to_string(i + 1) + ". " + all[i].name + (all[i].chosen ? " <" : ""));
    answer.push_back(i18n::Tr("Write /mic and its number", "Escribe /mic y su n\xC3\xBAmero"));
    return true;
}

}  // namespace scarlett::voice
