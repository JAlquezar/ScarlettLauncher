// SPDX-License-Identifier: Apache-2.0
// /pad: whether the gamepads of PlayStation and Switch are read for our menus, and which one is there. Turned off, they are only for the game.
#pragma once

#include "NativeI18n.h"
#include "PadHid.h"

#include <string>

namespace scarlett::pads {

/// @param changed what was asked for, when it was something
/// @returns false when the line is another thing
inline bool PadOrder(const std::string& line, bool& on, bool& changed, std::string& answer) {
    if (line != "/pad" && line.rfind("/pad ", 0) != 0) return false;
    const std::string what = line.size() > 5 ? line.substr(5) : "";
    if (what == "on" || what == "off") { changed = on != (what == "on"); on = what == "on"; }
    answer = on ? i18n::Tr("The PlayStation and Switch gamepads work in our menus", "Los mandos de PlayStation y Switch sirven en nuestros men\xC3\xBAs")
                : i18n::Tr("The PlayStation and Switch gamepads are only for the game", "Los mandos de PlayStation y Switch solo son para el juego");
    if (on) {
        State now;
        uint64_t used = 0;
        Kind kind = Kind::None;
        const bool here = PadHid::The().Newest(GetTickCount64(), now, used, &kind);
        answer += std::string(". ") + (here ? std::string(i18n::Tr("Now: ", "Ahora: ")) + NameOf(kind) : std::string(i18n::Tr("None of them is connected", "Ahora no hay ninguno conectado")));
    }
    answer += ". /pad on|off";
    return true;
}

}  // namespace scarlett::pads
