// SPDX-License-Identifier: Apache-2.0
// The game only makes and shows the cameras of scripts while one of its flags is up, and raises it at the end of a start that
// does not always get there. It is raised for as long as one call lasts, and only if the game tests it where this build does.
#pragma once

#include <cstdint>
#include <cstring>

namespace scarlett::camgate {

inline constexpr uintptr_t kFlag = 0x0AB7F998;
inline constexpr uintptr_t kTests[] = {0x05A734C6, 0x05B7ECDA};  // cmp byte ptr [rip + d], 1

/// Whether the seven bytes read at `at` compare that flag with one.
inline bool TestsFlag(const uint8_t code[7], uintptr_t at) {
    int32_t to = 0;
    std::memcpy(&to, code + 2, sizeof(to));
    return code[0] == 0x80 && code[1] == 0x3D && code[6] == 1 && int64_t(at) + 7 + to == int64_t(kFlag);
}

/// @param read takes an address of the game, where to leave the bytes and how many, and says whether it could
template <class Read>
bool IsKnown(Read read) {
    for (const uintptr_t at : kTests) {
        uint8_t code[7]{};
        if (!read(at, code, sizeof(code)) || !TestsFlag(code, at)) return false;
    }
    return true;
}

/// Every function with a camera in its name: making one, moving it, showing it.
inline bool Needs(const char* name) { return std::strstr(name, "Cam") != nullptr; }

class Open {
public:
    explicit Open(uint8_t* flag) : flag_(flag), was_(*static_cast<volatile uint8_t*>(flag)) { if (was_ != 1) *static_cast<volatile uint8_t*>(flag_) = 1; }
    ~Open() { if (was_ != 1) *static_cast<volatile uint8_t*>(flag_) = was_; }
    Open(const Open&) = delete;
    Open& operator=(const Open&) = delete;
    bool WasUp() const { return was_ == 1; }

private:
    uint8_t* flag_;
    uint8_t was_;
};

}  // namespace scarlett::camgate
