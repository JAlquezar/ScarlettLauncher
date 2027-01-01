// SPDX-License-Identifier: Apache-2.0
// /wheel: whether the steering wheel drives, which one there is and how strong its motor pushes.
#pragma once

#include "NativeI18n.h"
#include "WheelDesk.h"

#include <string>

namespace scarlett::wheel {

/// @param changed what was asked for, when it was something
/// @returns false when the line is another thing
inline bool WheelOrder(const std::string& line, bool& on, bool& changed, Desk& desk, std::string& answer) {
    if (line != "/wheel" && line.rfind("/wheel ", 0) != 0) return false;
    const std::string what = line.size() > 7 ? line.substr(7) : "";
    if (what == "on" || what == "off") { changed = on != (what == "on"); on = what == "on"; }
    Desk::Now now = desk.About();
    if (what.rfind("force ", 0) == 0 && on && now.there) {
        now.force = (std::clamp)(std::atoi(what.c_str() + 6), 0, 100);
        desk.Order("force", std::to_string(now.force));
    }
    if (!on) answer = i18n::Tr("The steering wheel is off: nobody reads it, and its motor does nothing", "El volante est\xC3\xA1 apagado: nadie lo lee y su motor no hace nada");
    else if (changed) answer = i18n::Tr("The steering wheel is on. It drives while you are at the wheel of a car", "El volante est\xC3\xA1 encendido. Conduce cuando llevas un coche");
    else if (!now.there) answer = i18n::Tr("The steering wheel is on, but there is none connected", "El volante est\xC3\xA1 encendido, pero no hay ninguno conectado");
    else if (!now.ready) answer = now.name + ": " + i18n::Tr("it has to be adjusted once in F1 > Settings", "hay que ajustarlo una vez en F1 > Ajustes");
    else answer = now.name + ": " + i18n::Tr("ready", "listo") + (now.motor ? std::string(", ") + i18n::Tr("force", "fuerza") + " " + std::to_string(now.force) + "%" : std::string());
    answer += ". /wheel on|off, /wheel force 0-100";
    return true;
}

}  // namespace scarlett::wheel
