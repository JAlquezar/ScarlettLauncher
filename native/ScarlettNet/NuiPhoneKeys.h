// SPDX-License-Identifier: Apache-2.0
// The keys with which the player moves in the phone of the game. The runner turns the keyboard into a gamepad with its bindings.ini, so
// a page that is in that phone uses the same ones, and the rest of the keyboard goes on being of the game. Only rules and a file.
#pragma once

#include "ScriptKeys.h"

#include <array>
#include <cstdint>
#include <string>
#include <string_view>

namespace scarlett::nui {

/// What each key of Windows is for a page in the phone: 0, nothing, it is of the game. kNobody, nothing, but the game does not hear it either.
/// If not, the key that the page hears.
struct PhoneKeys {
    static constexpr uint8_t kNobody = 0xFF;
    std::array<uint8_t, 256> to{};
    int back = 'R', pick = VK_RETURN;  // the ones that are written on the screen
    int button = VK_RETURN;            // one that is the button A for the game, whichever
    bool operator==(const PhoneKeys& o) const { return to == o.to && back == o.back && pick == o.pick && button == o.button; }

    /// The runner has names of its own for some keys. 0: it is not a key of the keyboard.
    static int Code(std::string name) {
        for (char& c : name) c = char(std::toupper(uint8_t(c)));
        static constexpr script::KeyName more[] = {
            {"ESC", VK_ESCAPE}, {"BACKSPACE", VK_BACK}, {"CTRL", VK_CONTROL}, {"LCTRL", VK_LCONTROL}, {"RCTRL", VK_RCONTROL}, {"ALT", VK_MENU}, {"LALT", VK_LMENU}, {"RALT", VK_RMENU},
            {"DEL", VK_DELETE}, {"INS", VK_INSERT}, {"PGUP", VK_PRIOR}, {"PGDN", VK_NEXT}, {"QUOTE", VK_OEM_7}, {"TILDE", VK_OEM_3}, {"EQUAL", VK_OEM_PLUS}};
        for (const script::KeyName& k : more) if (name == k.name) return k.code;
        const int code = name.empty() || name.compare(0, 5, "MOUSE") == 0 ? 0 : script::KeyCode(name);
        return code < 0x100 ? code : 0;
    }

    /// @param text  the file of the runner, or "" for the keys with which it comes
    static PhoneKeys Read(std::string_view text) {
        struct Button { const char* name; uint8_t key; const char* usual; bool seen; } buttons[] = {
            {"dpadup", VK_UP, "Up", false}, {"dpaddown", VK_DOWN, "Down", false}, {"dpadleft", VK_LEFT, "Left", false}, {"dpadright", VK_RIGHT, "E, Right", false},
            {"a", VK_RETURN, "Shift, Enter", false}, {"b", VK_ESCAPE, "R, Backspace", false}};
        PhoneKeys k;
        k.back = k.pick = k.button = 0;
        const auto trim = [](std::string_view s) { while (!s.empty() && uint8_t(s.front()) <= 32) s.remove_prefix(1); while (!s.empty() && uint8_t(s.back()) <= 32) s.remove_suffix(1); return s; };
        const auto bind = [&](const Button& b, std::string_view keys) {
            bool any = false;
            while (!keys.empty()) {
                const size_t comma = keys.find(',');
                const int code = Code(std::string(trim(keys.substr(0, comma))));
                keys = comma == std::string_view::npos ? std::string_view() : keys.substr(comma + 1);
                if (code == 0) continue;
                any = true;
                if (b.key == VK_RETURN && (k.button == 0 || code == VK_RETURN)) k.button = code;
                // Shift is in the hand of who runs: it does not choose anything in a page. Yet it is the A button of the game, that has the phone behind.
                if (Both(code, [&](int one) { k.to[size_t(one)] = kNobody; })) continue;
                k.to[size_t(code)] = b.key;
                if (b.key == VK_ESCAPE && k.back == 0) k.back = code;
                if (b.key == VK_RETURN && k.pick == 0) k.pick = code;
            }
            return any;
        };
        while (!text.empty()) {
            const size_t end = text.find('\n');
            const std::string_view line = trim(text.substr(0, end));
            text = end == std::string_view::npos ? std::string_view() : text.substr(end + 1);
            const size_t eq = line.find('=');
            if (line.empty() || line.front() == '#' || line.front() == ';' || eq == std::string_view::npos) continue;
            std::string name(trim(line.substr(0, eq)));
            for (char& c : name) c = char(std::tolower(uint8_t(c)));
            for (Button& b : buttons) if (name == b.name) b.seen = bind(b, line.substr(eq + 1)) || b.seen;
        }
        for (const Button& b : buttons) if (!b.seen) bind(b, b.usual);
        if (k.pick == 0) { k.pick = VK_RETURN; k.to[VK_RETURN] = VK_RETURN; }
        if (k.button == 0) k.button = VK_RETURN;
        if (k.back == 0) k.back = VK_ESCAPE;
        k.to[VK_ESCAPE] = VK_ESCAPE;  // the menu of the game does not open over a page
        return k;
    }

private:
    /// Windows has three numbers for each of these: the left one, the right one and any.
    template <typename Use>
    static bool Both(int code, Use&& use) {
        static constexpr int all[][3] = {{VK_SHIFT, VK_LSHIFT, VK_RSHIFT}, {VK_CONTROL, VK_LCONTROL, VK_RCONTROL}, {VK_MENU, VK_LMENU, VK_RMENU}};
        for (const auto& three : all) if (code == three[0] || code == three[1] || code == three[2]) { for (const int one : three) use(one); return true; }
        return false;
    }
};

/// The file of the runner, that the player may change while they play.
class PhoneKeysFile {
public:
    static constexpr uint64_t kLookMs = 2000;
    static constexpr size_t kMost = 256 << 10;

    void Open(std::wstring path) { path_ = std::move(path); next_ = 0; }
    /// Whether they are others than the last time.
    bool Look(uint64_t now, PhoneKeys& keys) {
        if (now < next_) return false;
        next_ = now + kLookMs;
        WIN32_FILE_ATTRIBUTE_DATA about{};
        const bool there = !path_.empty() && GetFileAttributesExW(path_.c_str(), GetFileExInfoStandard, &about);
        const uint64_t written = there ? uint64_t(about.ftLastWriteTime.dwHighDateTime) << 32 | about.ftLastWriteTime.dwLowDateTime : 0;
        if (looked_ && written == written_) return false;
        std::string text;
        FILE* f = nullptr;
        if (there) {
            if (_wfopen_s(&f, path_.c_str(), L"rb") != 0 || !f) return false;  // it is being written: the next time
            text.resize(kMost);
            text.resize(std::fread(text.data(), 1, text.size(), f));
            std::fclose(f);
        }
        written_ = written;
        const PhoneKeys now_ = PhoneKeys::Read(text);
        const bool other = !looked_ || !(now_ == keys);
        looked_ = true;
        keys = now_;
        return other;
    }

private:
    std::wstring path_;
    uint64_t next_ = 0, written_ = 0;
    bool looked_ = false;
};

}  // namespace scarlett::nui
