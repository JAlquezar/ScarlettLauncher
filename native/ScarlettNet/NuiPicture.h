// SPDX-License-Identifier: Apache-2.0
// Between who has the picture of the pages and who draws it: the frame of the game, a window over it, or the screen of its phone.
#pragma once

#include "../ScarlettNui/NuiProtocol.h"
#include "NuiPlace.h"

#include <functional>

namespace scarlett::nui {

/// The number changes when the measures do.
struct PictureSource {
    virtual ~PictureSource() = default;
    virtual bool Borrow(const std::function<void(const PictureReader&, uint32_t)>& use) = 0;
    /// The part that is seen somewhere else, and so is not drawn over the game.
    virtual Cut Hole() const { return {}; }
};

}  // namespace scarlett::nui
