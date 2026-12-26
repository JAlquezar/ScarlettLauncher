// SPDX-License-Identifier: Apache-2.0
// Between who has the picture of the pages and who draws it: the frame of the game, or a window over it.
#pragma once

#include "../ScarlettNui/NuiProtocol.h"

#include <functional>

namespace scarlett::nui {

/// The number changes when the measures do.
struct PictureSource {
    virtual ~PictureSource() = default;
    virtual bool Borrow(const std::function<void(const PictureReader&, uint32_t)>& use) = 0;
};

}  // namespace scarlett::nui
