// SPDX-License-Identifier: Apache-2.0
// What the plugin says, in the language of the launcher. Each call has its English and its Spanish; the Portuguese is found by the English.
#pragma once

#include <windows.h>

#include "NativeI18nPt.h"

#include <atomic>
#include <cctype>
#include <string>
#include <string_view>
#include <unordered_map>

namespace scarlett::i18n {

enum class Lang { En = 0, Es = 1, Pt = 2 };

inline std::atomic<int> g_lang{0};

/// @param rawCode like "es", "pt-BR". Any other one is the language of Windows, and English if we do not speak it.
inline Lang LangOf(const std::string& rawCode) {
    std::string code;
    for (char c : rawCode) {
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') continue;
        code.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    }
    if (code.rfind("es", 0) == 0) return Lang::Es;
    if (code.rfind("pt", 0) == 0) return Lang::Pt;
    if (code.rfind("en", 0) == 0) return Lang::En;
    switch (PRIMARYLANGID(GetUserDefaultUILanguage())) {
        case LANG_SPANISH: return Lang::Es;
        case LANG_PORTUGUESE: return Lang::Pt;
        default: return Lang::En;
    }
}

inline void SetLanguageFromCode(const std::string& rawCode) { g_lang.store(static_cast<int>(LangOf(rawCode))); }

inline Lang Now() { return static_cast<Lang>(g_lang.load()); }

inline const char* Code() {
    const Lang l = Now();
    return l == Lang::Es ? "es" : l == Lang::Pt ? "pt" : "en";
}

inline const char* TrIn(Lang lang, const char* en, const char* es) {
    if (lang == Lang::Es) return es;
    if (lang != Lang::Pt) return en;
    static const std::unordered_map<std::string_view, const char*> words = [] {
        std::unordered_map<std::string_view, const char*> all;
        for (const Phrase& p : kPortuguese) all.emplace(p.en, p.pt);
        return all;
    }();
    const auto at = words.find(en);
    return at == words.end() ? en : at->second;
}

inline const char* Tr(const char* en, const char* es) { return TrIn(Now(), en, es); }

}  // namespace scarlett::i18n
