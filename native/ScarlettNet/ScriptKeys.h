// SPDX-License-Identifier: Apache-2.0
// The keys that resources offer with RegisterKeyMapping: their names, and what the player chose instead. Only rules and a file.
#pragma once

#include "ScriptPages.h"

#include <windows.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <map>
#include <string>

namespace scarlett::script {

struct KeyName { const char* name; int code; };
/// The names of FiveM. When a key has several, the first one is the one that the player reads.
inline constexpr KeyName kKeyNames[] = {
    {"BACK", VK_BACK}, {"TAB", VK_TAB}, {"RETURN", VK_RETURN}, {"ENTER", VK_RETURN}, {"NUMPADENTER", VK_RETURN}, {"PAUSE", VK_PAUSE}, {"CAPITAL", VK_CAPITAL}, {"CAPSLOCK", VK_CAPITAL},
    {"ESCAPE", VK_ESCAPE}, {"SPACE", VK_SPACE}, {"PAGEUP", VK_PRIOR}, {"PRIOR", VK_PRIOR}, {"PAGEDOWN", VK_NEXT}, {"NEXT", VK_NEXT}, {"END", VK_END}, {"HOME", VK_HOME},
    {"LEFT", VK_LEFT}, {"UP", VK_UP}, {"RIGHT", VK_RIGHT}, {"DOWN", VK_DOWN}, {"SNAPSHOT", VK_SNAPSHOT}, {"SYSRQ", VK_SNAPSHOT}, {"INSERT", VK_INSERT}, {"DELETE", VK_DELETE},
    {"LWIN", VK_LWIN}, {"RWIN", VK_RWIN}, {"APPS", VK_APPS}, {"MULTIPLY", VK_MULTIPLY}, {"ADD", VK_ADD}, {"SUBTRACT", VK_SUBTRACT}, {"DECIMAL", VK_DECIMAL}, {"DIVIDE", VK_DIVIDE},
    {"NUMLOCK", VK_NUMLOCK}, {"SCROLL", VK_SCROLL}, {"LSHIFT", VK_LSHIFT}, {"SHIFT", VK_SHIFT}, {"RSHIFT", VK_RSHIFT}, {"LCONTROL", VK_LCONTROL}, {"CONTROL", VK_CONTROL}, {"RCONTROL", VK_RCONTROL},
    {"LMENU", VK_LMENU}, {"MENU", VK_MENU}, {"ALT", VK_LMENU}, {"RMENU", VK_RMENU}, {"SEMICOLON", VK_OEM_1}, {"OEM_1", VK_OEM_1}, {"PLUS", VK_OEM_PLUS}, {"EQUALS", VK_OEM_PLUS}, {"COMMA", VK_OEM_COMMA},
    {"MINUS", VK_OEM_MINUS}, {"PERIOD", VK_OEM_PERIOD}, {"SLASH", VK_OEM_2}, {"OEM_2", VK_OEM_2}, {"GRAVE", VK_OEM_3}, {"OEM_3", VK_OEM_3}, {"LBRACKET", VK_OEM_4}, {"OEM_4", VK_OEM_4},
    {"BACKSLASH", VK_OEM_5}, {"OEM_5", VK_OEM_5}, {"RBRACKET", VK_OEM_6}, {"OEM_6", VK_OEM_6}, {"APOSTROPHE", VK_OEM_7}, {"OEM_7", VK_OEM_7}, {"OEM_102", VK_OEM_102},
    {"MOUSE_LEFT", VK_LBUTTON}, {"MOUSE_RIGHT", VK_RBUTTON}, {"MOUSE_MIDDLE", VK_MBUTTON}, {"MOUSE_EXTRABTN1", VK_XBUTTON1}, {"MOUSE_EXTRABTN2", VK_XBUTTON2},
    {"IOM_WHEEL_UP", kWheelUp}, {"IOM_WHEEL_DOWN", kWheelDown},
    {"LUP_INDEX", kPadCode}, {"LDOWN_INDEX", kPadCode + 1}, {"LLEFT_INDEX", kPadCode + 2}, {"LRIGHT_INDEX", kPadCode + 3}, {"START_INDEX", kPadCode + 4}, {"SELECT_INDEX", kPadCode + 5},
    {"L3_INDEX", kPadCode + 6}, {"R3_INDEX", kPadCode + 7}, {"L1_INDEX", kPadCode + 8}, {"R1_INDEX", kPadCode + 9}, {"RDOWN_INDEX", kPadCode + 12}, {"RRIGHT_INDEX", kPadCode + 13},
    {"RLEFT_INDEX", kPadCode + 14}, {"RUP_INDEX", kPadCode + 15}, {"L2_INDEX", kPadLeftTrigger}, {"R2_INDEX", kPadRightTrigger},
};

/// 0: no key has that name.
inline int KeyCode(std::string name) {
    name.erase(std::remove_if(name.begin(), name.end(), [](char c) { return uint8_t(c) <= 32; }), name.end());
    for (char& c : name) c = char(std::toupper(uint8_t(c)));
    if (name.size() == 1 && ((name[0] >= '0' && name[0] <= '9') || (name[0] >= 'A' && name[0] <= 'Z'))) return name[0];
    for (const KeyName& k : kKeyNames) if (name == k.name) return k.code;
    const auto number = [&](size_t from) { return name.size() > from && name.size() <= from + 2 && name.find_first_not_of("0123456789", from) == std::string::npos ? std::stoi(name.substr(from)) : -1; };
    if (name.compare(0, 6, "NUMPAD") == 0) { const int n = number(6); return n >= 0 && n <= 9 ? VK_NUMPAD0 + n : 0; }
    if (name[0] == 'F') { const int n = number(1); return n >= 1 && n <= 24 ? VK_F1 + n - 1 : 0; }
    return 0;
}
inline std::string NameOfKey(int code) {
    if ((code >= '0' && code <= '9') || (code >= 'A' && code <= 'Z')) return std::string(1, char(code));
    if (code >= VK_NUMPAD0 && code <= VK_NUMPAD9) return "NUMPAD" + std::to_string(code - VK_NUMPAD0);
    if (code >= VK_F1 && code <= VK_F24) return "F" + std::to_string(code - VK_F1 + 1);
    for (const KeyName& k : kKeyNames) if (k.code == code) return k.name;
    return "-";
}

/// What the player chose, by command. It is of this computer and serves for every server, as in FiveM.
class KeyChoices {
public:
    static constexpr size_t kMax = 512;
    void Open(const std::wstring& path) {
        path_ = path;
        choices_.clear();
        FILE* f = nullptr;
        if (_wfopen_s(&f, path.c_str(), L"rb") != 0 || !f) return;
        char line[256];
        while (choices_.size() < kMax && std::fgets(line, sizeof(line), f)) {
            std::string s(line);
            while (!s.empty() && uint8_t(s.back()) <= 32) s.pop_back();
            const size_t eq = s.rfind('=');
            if (eq == std::string::npos || eq == 0) continue;
            const int code = s.substr(eq + 1) == "-" ? -1 : KeyCode(s.substr(eq + 1));
            if (code != 0) choices_[s.substr(0, eq)] = code;
        }
        std::fclose(f);
    }
    /// -1: the player does not want it on any key. 0: they never chose.
    int Get(const std::string& command) const { const auto it = choices_.find(command); return it == choices_.end() ? 0 : it->second; }
    bool Set(const std::string& command, int code) {
        if (code == 0) choices_.erase(command); else if (choices_.size() < kMax || choices_.count(command) != 0) choices_[command] = code; else return false;
        const std::wstring part = path_ + L".part";
        FILE* f = nullptr;
        if (path_.empty() || _wfopen_s(&f, part.c_str(), L"wb") != 0 || !f) return false;
        for (const auto& kv : choices_) std::fprintf(f, "%s=%s\n", kv.first.c_str(), NameOfKey(kv.second).c_str());
        const bool written = std::fclose(f) == 0;
        return written && MoveFileExW(part.c_str(), path_.c_str(), MOVEFILE_REPLACE_EXISTING) != 0;
    }

private:
    std::wstring path_;
    std::map<std::string, int> choices_;
};

}  // namespace scarlett::script
