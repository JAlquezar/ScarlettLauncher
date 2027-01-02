// SPDX-License-Identifier: Apache-2.0
// The menu of the studio of the plugin: it is open while the studio is. It was opened by an order that was lost if it came before the layer could
// draw, or if the window of the game was hidden for a moment: then the player stayed on the roof with no menu, and no way out.
// Only when, without the screen, so that selfcheck_menu.cpp can run it.
#pragma once

namespace scarlett::ui {

class StudioMenu {
public:
    struct Do { bool open = false, first = false, close = false; };  // first: from its first line

    /// The player left the menu: it does not come back while the studio ends.
    void Left() { left_ = true; }
    /// @param studio there is a studio. @param ready the layer can draw now. @param open the menu is on the screen.
    Do Step(bool studio, bool ready, bool open) {
        Do out;
        if (!studio) {
            out.close = was_ && open;  // what the studio opened ends with it
            was_ = left_ = false;
            return out;
        }
        if (!ready) return out;
        out.open = !open && !left_;
        out.first = out.open && !was_;
        was_ = true;
        return out;
    }

private:
    bool was_ = false, left_ = false;
};

}  // namespace scarlett::ui
