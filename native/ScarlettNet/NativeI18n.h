// SPDX-License-Identifier: Apache-2.0
// Clean-room EN/ES localization helper driven by Launcher session language.
#pragma once

#include <windows.h>

#include <atomic>
#include <cctype>
#include <string>

namespace scarlett::i18n {

enum class Lang {
    En = 0,
    Es = 1,
};

inline std::atomic<int> g_lang{0};

inline void SetLanguageFromCode(const std::string& rawCode) {
    std::string code;
    for (char c : rawCode) {
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') continue;
        code.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    }

    if (code.rfind("es", 0) == 0) {
        g_lang.store(static_cast<int>(Lang::Es));
        return;
    }
    if (code.rfind("en", 0) == 0) {
        g_lang.store(static_cast<int>(Lang::En));
        return;
    }

    LANGID sysLang = GetUserDefaultUILanguage();
    if (PRIMARYLANGID(sysLang) == LANG_SPANISH) {
        g_lang.store(static_cast<int>(Lang::Es));
    } else {
        g_lang.store(static_cast<int>(Lang::En));
    }
}

inline bool IsEs() {
    return g_lang.load() == static_cast<int>(Lang::Es);
}

inline const char* Tr(const char* en, const char* es) {
    return IsEs() ? es : en;
}

}  // namespace scarlett::i18n
