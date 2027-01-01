// SPDX-License-Identifier: Apache-2.0
// The turn of a script of the game that this plugin uses. Some functions tell every script at once if there is one running, and during this
// turn there is: those scripts would run inside of ours, and the game closes itself half a minute later. So they are asked as the map of the
// pause does, with no script running, and then the game tells the others in their own turn.
#pragma once

// Without anything of the game: where the game keeps it is in MapCalls.h.

namespace scarlett::turn {

struct Lent { void** slot = nullptr; void* script = nullptr; };
inline thread_local void* t_script = nullptr;  // the script whose turn this plugin is using
inline thread_local Lent t_lent;               // and where it was taken from, while it is away

/// @param script the one that the game gives to its own function
inline void Begin(void* script) { t_script = script; t_lent = {}; }
/// What was taken away comes back. Also after a failure that went past everything else.
inline void Restore() {
    if (t_lent.slot) *t_lent.slot = t_lent.script;
    t_lent = {};
}

/// While this lives, no script is running.
class Nobody {
public:
    explicit Nobody(void** slot) {
        if (!slot || t_lent.slot || *slot == nullptr || *slot != t_script) return;
        t_lent = {slot, *slot};
        *slot = nullptr;
        away_ = true;
    }
    ~Nobody() { if (away_) Restore(); }
    Nobody(const Nobody&) = delete;
    Nobody& operator=(const Nobody&) = delete;
    explicit operator bool() const { return away_; }

private:
    bool away_ = false;
};

}  // namespace scarlett::turn
