// SPDX-License-Identifier: Apache-2.0
// Watches the screen of the phone of the game while it is out, so that a page can be in it the moment that an icon is touched. It only does
// so if a resource has icons there: who does not use this runs no risk. The page itself is copied by NuiGlass.h.
#pragma once

#include "GameScreen.h"
#include "PhoneApps.h"
#include "Trial.h"

#include <atomic>
#include <mutex>
#include <string>

namespace scarlett::phone {

class PhoneGlass {
public:
    static constexpr int kPatience = 120;  // frames with the phone out before another texture with its shape is taken for it
    static constexpr int kFalls = 2;  // in a row, with the phone out, before the pages stay out of it
    static constexpr const wchar_t* kFile = L"scarlett_phone.trial";

    static void Open(const std::wstring& directory, const std::string& version) {
        s_trial.Open((directory.empty() || directory.back() == L'\\' ? directory : directory + L"\\") + kFile, version);
        s_off = s_trial.Falls() >= kFalls;
        if (s_off) PhoneApps::Say("the game closed twice with a page near its phone: with this version the pages stay on the screen");
    }
    /// The game closes in order.
    static void OnExit() { if (s_on) s_trial.Good(); }

    /// Once per frame, after the phone, in the thread of the scripts. @param allowed the server lets the pages in, and the plugin sees the frames
    static void Step(bool allowed) {
        screen::GameScreen& s = screen::GameScreen::The();
        const bool want = allowed && !s_off && PhoneApps::Out() && PhoneApps::Ours() != 0;
        if (want && !s_on && !s.On()) {
            s_trial.Begin();
            s_on = true;
            Watch(s_told = PhoneApps::Screen());
            return;
        }
        if (!s_on) return;
        if (!s.Is(s_glass.width, s_glass.height)) { s_on = false; s_trial.Good(); return; }  // a script shows something else now
        if (std::string looked = s.TakeLooked(); !looked.empty()) PhoneApps::Say("its screen before the page: " + looked);
        if (want) {
            if (s.There()) return;
            // The phone may get its texture after it is out.
            const Glass g = PhoneApps::Screen();
            if (g.width != s_told.width || g.height != s_told.height) { Watch(s_told = g); return; }
            if (++s_frames != kPatience) return;
            const auto [w, h] = s.Tall();
            PhoneApps::Say("its screen is not there" + (w != 0 ? ", but there is another one with its shape: " : std::string(": ")) + s.State());
            if (w != 0) Watch({w, h, true});
            return;
        }
        PhoneApps::Say("its screen: " + s.State());
        s.Hide();
        s_on = false;
        s_trial.Good();
    }

    /// Why a page cannot go in it now, or nothing if it can.
    static std::string Why() {
        if (s_off) return "the game closed twice with a page in it";
        if (!PhoneApps::Out()) return "the phone is not out";
        if (!s_on) return "its screen is not watched";
        return screen::GameScreen::The().There() ? std::string() : "its screen was not found: " + screen::GameScreen::The().State();
    }

private:
    static void Watch(const Glass& g) {
        s_glass = g;
        s_frames = 0;
        screen::GameScreen::The().Show(g.width, g.height, g.raw, true);
    }

    static inline Trial s_trial;
    static inline std::atomic<bool> s_off{false}, s_on{false};
    static inline Glass s_glass, s_told;  // the one that is watched and the one that the game says. Only for the thread of the scripts
    static inline int s_frames = 0;
};

}  // namespace scarlett::phone
