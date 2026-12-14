// SPDX-License-Identifier: Apache-2.0
// Clean-room PE .text AOB signature scanner with external profile, rip_rel32/call_rel32,
// TLS-safe wildcard normalization, strict 1-hit validation, and safe optional degradation.
#pragma once

#include <windows.h>

#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace scarlett::aob {

enum class ResolveMode : uint8_t {
    Direct = 0,
    RipRel32 = 1,
    CallRel32 = 2,
};

struct SignatureEntry {
    std::string name;
    ResolveMode mode = ResolveMode::Direct;
    int32_t offset = 0;
    int32_t dispOffset = 0;
    int32_t instrLen = 0;
    bool required = false;
    uintptr_t fallbackRva = 0;
    std::vector<int16_t> pattern;
};

struct SignatureProfile {
    int schemaVersion = 1;
    std::string build = "1.0.2.1";
    std::vector<SignatureEntry> signatures;
};

struct ResolvedCoreRvas {
    uintptr_t scriptTickThunk = 0x03DE2540ULL;
    uintptr_t lockScriptHeap = 0x00671590ULL;
    uintptr_t unlockScriptHeap = 0x00671B00ULL;
    uintptr_t getCurrentScriptHandler = 0x00A54D90ULL;
    uintptr_t resolveRedirectedScrType = 0x03345820ULL;
    uintptr_t pedResolve = 0x0526E340ULL;
    uintptr_t spatialFindInSphere = 0x04F8D270ULL;
    uintptr_t scriptEntityMutex = 0x0AAD44E0ULL;
    uintptr_t scriptMutexLock = 0x00004B40ULL;
    uintptr_t pedPoolPtr = 0x0ABB6918ULL;
    uintptr_t sysPause = 0x07446278ULL;
    uintptr_t grcViewportActivePtr = 0x0A94D9F0ULL;
    uintptr_t grcViewportArray = 0x0A94BBB0ULL;
    uintptr_t grcViewportSlotTable = 0x0A210CB8ULL;
    uintptr_t grcScreenResolution = 0x099FECFCULL;
    int matchedCount = 0;
    int scannedCount = 7;
    int requiredMissing = 0;
    bool hasPedResolve = true;
    bool hasSpatialEnum = true;
    bool hasLiveLookPool = true;
    bool hasViewportProjection = true;
    std::string degradedSubsystems;
};

namespace detail {

inline bool FindTextSectionPod(uintptr_t base, uintptr_t& outStart, size_t& outSize) noexcept {
    outStart = 0;
    outSize = 0;
    if (!base) return false;
    __try {
        const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
        if (dos->e_magic != IMAGE_DOS_SIGNATURE) return false;
        const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(base + static_cast<uintptr_t>(dos->e_lfanew));
        if (nt->Signature != IMAGE_NT_SIGNATURE) return false;
        const IMAGE_SECTION_HEADER* sec = IMAGE_FIRST_SECTION(nt);
        for (WORD i = 0; i < nt->FileHeader.NumberOfSections; ++i) {
            if (std::memcmp(sec[i].Name, ".text", 5) == 0) {
                outStart = base + static_cast<uintptr_t>(sec[i].VirtualAddress);
                outSize = static_cast<size_t>(sec[i].Misc.VirtualSize);
                return outSize > 64;
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
    return false;
}

// -1 in pattern denotes a single-byte wildcard (??).
// Strict 1-hit scanner: returns true ONLY when hits == 1, writing the match offset relative to `start`.
inline bool ScanUniqueOffsetPod(
    const uint8_t* mem,
    size_t size,
    const int16_t* pat,
    size_t patLen,
    size_t& outOffset) noexcept {
    outOffset = 0;
    if (!mem || !pat || patLen == 0 || size < patLen) return false;
    size_t hits = 0;
    size_t match = 0;
    __try {
        const int16_t first = pat[0];
        const uint8_t firstB = static_cast<uint8_t>(first);
        for (size_t i = 0; i <= size - patLen; ++i) {
            if (first >= 0 && mem[i] != firstB) continue;
            bool ok = true;
            for (size_t k = 1; k < patLen; ++k) {
                if (pat[k] >= 0 && mem[i + k] != static_cast<uint8_t>(pat[k])) {
                    ok = false;
                    break;
                }
            }
            if (ok) {
                match = i;
                if (++hits > 1) return false;  // reject ambiguous multi-hit pattern
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
    if (hits != 1) return false;
    outOffset = match;
    return true;
}

inline bool ReadDisp32Pod(const uint8_t* mem, size_t size, size_t addrOff, int32_t& outDisp) noexcept {
    outDisp = 0;
    if (!mem || addrOff + sizeof(int32_t) > size) return false;
    __try {
        std::memcpy(&outDisp, mem + addrOff, sizeof(int32_t));
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

inline uintptr_t ScanUniquePod(uintptr_t start, size_t size, const int16_t* pat, size_t patLen) noexcept {
    size_t off = 0;
    if (!ScanUniqueOffsetPod(reinterpret_cast<const uint8_t*>(start), size, pat, patLen, off)) return 0;
    return off;
}

inline uintptr_t ScanSectionRva(
    uintptr_t base,
    uintptr_t textStart,
    size_t textSize,
    const int16_t* pat,
    size_t patLen,
    uintptr_t fallbackRva) noexcept {
    size_t off = 0;
    if (!ScanUniqueOffsetPod(reinterpret_cast<const uint8_t*>(textStart), textSize, pat, patLen, off)) {
        return fallbackRva;
    }
    return (textStart - base) + off;
}

inline std::string TrimCopy(const std::string& s) {
    size_t a = 0;
    while (a < s.size() && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    size_t b = s.size();
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return s.substr(a, b - a);
}

inline bool ExtractJsonStr(const std::string& obj, const char* key, std::string& out) {
    out.clear();
    std::string needle = std::string("\"") + key + "\"";
    size_t k = obj.find(needle);
    if (k == std::string::npos) return false;
    size_t colon = obj.find(':', k + needle.size());
    if (colon == std::string::npos) return false;
    size_t q1 = obj.find('"', colon + 1);
    if (q1 == std::string::npos) return false;
    size_t q2 = q1 + 1;
    while (q2 < obj.size()) {
        if (obj[q2] == '\\' && q2 + 1 < obj.size()) {
            q2 += 2;
            continue;
        }
        if (obj[q2] == '"') break;
        ++q2;
    }
    if (q2 >= obj.size()) return false;
    out = obj.substr(q1 + 1, q2 - (q1 + 1));
    return true;
}

inline int32_t ExtractJsonInt(const std::string& obj, const char* key, int32_t fallback) {
    std::string needle = std::string("\"") + key + "\"";
    size_t k = obj.find(needle);
    if (k == std::string::npos) return fallback;
    size_t colon = obj.find(':', k + needle.size());
    if (colon == std::string::npos) return fallback;
    size_t i = colon + 1;
    while (i < obj.size() && std::isspace(static_cast<unsigned char>(obj[i]))) ++i;
    if (i >= obj.size()) return fallback;
    return static_cast<int32_t>(std::strtol(obj.c_str() + i, nullptr, 10));
}

inline bool ExtractJsonBool(const std::string& obj, const char* key, bool fallback) {
    std::string needle = std::string("\"") + key + "\"";
    size_t k = obj.find(needle);
    if (k == std::string::npos) return fallback;
    size_t colon = obj.find(':', k + needle.size());
    if (colon == std::string::npos) return fallback;
    size_t i = colon + 1;
    while (i < obj.size() && std::isspace(static_cast<unsigned char>(obj[i]))) ++i;
    if (obj.compare(i, 4, "true") == 0) return true;
    if (obj.compare(i, 5, "false") == 0) return false;
    return fallback;
}

}  // namespace detail

inline std::vector<int16_t> ParsePatternString(const std::string& patternText) {
    std::vector<int16_t> out;
    size_t i = 0;
    while (i < patternText.size()) {
        while (i < patternText.size() && std::isspace(static_cast<unsigned char>(patternText[i]))) ++i;
        if (i >= patternText.size()) break;
        size_t j = i;
        while (j < patternText.size() && !std::isspace(static_cast<unsigned char>(patternText[j]))) ++j;
        std::string tok = patternText.substr(i, j - i);
        if (tok == "?" || tok == "??") {
            out.push_back(-1);
        } else {
            char* endp = nullptr;
            unsigned long v = std::strtoul(tok.c_str(), &endp, 16);
            if (endp != tok.c_str() && v <= 0xFFUL) {
                out.push_back(static_cast<int16_t>(v));
            }
        }
        i = j;
    }
    return out;
}

// Wildcards TLS slot register encoding and adjacent RIP-relative TLS index displacement:
//   8B 05 <disp32>                (mov eax, [rip+tlsIndex])
//   65 48 8B <modrm> 25 58 00 00 00 (mov reg, gs:[0x58])
inline void NormalizeTlsWildcards(std::vector<int16_t>& pat) {
    if (pat.size() < 9) return;
    for (size_t i = 0; i + 8 < pat.size(); ++i) {
        if (pat[i] == 0x65 && pat[i + 1] == 0x48 && pat[i + 2] == 0x8B &&
            pat[i + 4] == 0x25 && pat[i + 5] == 0x58 && pat[i + 6] == 0x00 &&
            pat[i + 7] == 0x00 && pat[i + 8] == 0x00) {
            pat[i + 3] = -1;  // register ModRM byte (0x04 / 0x0C / 0x14 / ...)
            if (i >= 6 && pat[i - 6] == 0x8B && pat[i - 5] == 0x05) {
                pat[i - 4] = -1;
                pat[i - 3] = -1;
                pat[i - 2] = -1;
                pat[i - 1] = -1;
            }
        }
    }
}

inline bool ResolveSignatureInBuffer(
    const uint8_t* buf,
    size_t bufSize,
    uintptr_t sectionBaseRva,
    const SignatureEntry& entry,
    uintptr_t& outRva) noexcept {
    outRva = 0;
    if (!buf || bufSize == 0 || entry.pattern.empty()) return false;
    size_t matchOff = 0;
    if (!detail::ScanUniqueOffsetPod(buf, bufSize, entry.pattern.data(), entry.pattern.size(), matchOff)) {
        return false;
    }
    const int64_t instrOffSigned = static_cast<int64_t>(matchOff) + static_cast<int64_t>(entry.offset);
    if (instrOffSigned < 0 || static_cast<size_t>(instrOffSigned) >= bufSize) {
        return false;
    }
    const size_t instrOff = static_cast<size_t>(instrOffSigned);
    const uintptr_t instrRva = sectionBaseRva + instrOff;
    if (entry.mode == ResolveMode::Direct) {
        outRva = instrRva;
        return true;
    }
    if (entry.dispOffset < 0 || entry.instrLen <= 0 ||
        instrOff + static_cast<size_t>(entry.instrLen) > bufSize) {
        return false;
    }
    int32_t disp = 0;
    if (!detail::ReadDisp32Pod(buf, bufSize, instrOff + static_cast<size_t>(entry.dispOffset), disp)) {
        return false;
    }
    const int64_t target = static_cast<int64_t>(instrRva) +
                           static_cast<int64_t>(entry.instrLen) +
                           static_cast<int64_t>(disp);
    if (target <= 0) return false;
    outRva = static_cast<uintptr_t>(target);
    return true;
}

inline SignatureProfile DefaultBuild1021Profile() {
    SignatureProfile p{};
    p.schemaVersion = 1;
    p.build = "1.0.2.1";
    auto add = [&](const char* name, ResolveMode mode, int32_t off, int32_t disp, int32_t ilen, bool req, uintptr_t fb, const char* patStr) {
        SignatureEntry e{};
        e.name = name;
        e.mode = mode;
        e.offset = off;
        e.dispOffset = disp;
        e.instrLen = ilen;
        e.required = req;
        e.fallbackRva = fb;
        e.pattern = ParsePatternString(patStr);
        NormalizeTlsWildcards(e.pattern);
        p.signatures.push_back(std::move(e));
    };
    add("ScriptTickThunk", ResolveMode::Direct, 0, 0, 0, true, 0x03DE2540ULL,
        "E9 0B 00 00 00 CC CC CC CC CC CC CC CC CC CC CC 41 57 41 56 41 55 41 54 56 57 55 53 48 81 EC D8 04 00 00 C5 F9 7F B4 24");
    add("ScriptTickCallTarget", ResolveMode::CallRel32, 14, 1, 5, false, 0x03DE2540ULL,
        "4D 8B A6 78 14 00 00 49 89 B6 78 14 00 00 E8 ?? ?? ?? ?? 4D 89 A6 78 14 00 00 48 89 5E 50");
    add("LockScriptHeap", ResolveMode::Direct, 0, 0, 0, true, 0x00671590ULL,
        "41 57 41 56 41 54 56 57 53 48 83 EC 28 8B 05 ?? ?? ?? ?? 65 48 8B 0C 25 58 00 00 00 48 8B 04 C1 80 B8 08 00 00 00 00 74 15 65 48 8B 04 25 58 00 00 00 48 8B 00 4C 8B B0 70 14 00 00 EB 30");
    add("UnlockScriptHeap", ResolveMode::Direct, 0, 0, 0, true, 0x00671B00ULL,
        "41 57 41 56 56 57 55 53 48 83 EC 28 8B 05 ?? ?? ?? ?? 65 48 8B 0C 25 58 00 00 00 48 8B 04 C1 80 B8 08 00 00 00 00 74 15 65 48 8B 04 25 58 00 00 00 48 8B 00 48 8B B0 70 14 00 00 EB 2B E8 ?? ?? ?? ?? 8B 05 ?? ?? ?? ?? 65 48 8B 0C 25 58 00 00 00 48 8B 04 C1 48 8B 09 80 B8 08 00 00 00 00 48 8B B1 70 14 00 00 74 44");
    add("GetCurrentScriptHandler", ResolveMode::Direct, 0, 0, 0, true, 0x00A54D90ULL,
        "56 48 83 EC 30 48 8D 74 24 2C 48 89 F1 E8 ?? ?? ?? ?? 8B 0E E8 ?? ?? ?? ?? 48 85 C0 74 0D 48 8B 80 78 03 00 00 48 83 C4 30 5E C3");
    add("ResolveRedirectedScrType", ResolveMode::Direct, 0, 0, 0, true, 0x03345820ULL,
        "56 53 8B 05 ?? ?? ?? ?? 85 C0 0F 94 C2 48 85 C9 41 0F 94 C0 41 08 D0 0F");
    add("PedResolve", ResolveMode::Direct, 0, 0, 0, false, 0x0526E340ULL,
        "56 48 83 EC 20 E8 ?? ?? ?? ?? 48 85 C0 74 1E 48 89 C6 48 8B 00 BA 59 16");
    add("SpatialFindInSphere", ResolveMode::Direct, 0, 0, 0, false, 0x04F8D270ULL,
        "48 83 EC 58 C4 E2 79 18 C2 4C 8D 44 24 40 8B 84 24 80 00 00 00 44 8A 94");
    add("ScriptEntityMutex", ResolveMode::RipRel32, 15, 3, 7, false, 0x0AAD44E0ULL,
        "56 57 48 83 EC 38 83 79 10 00 48 89 CE 78 3F 48 8D 3D ?? ?? ?? ?? 48 89 F9 E8 ?? ?? ?? ?? 48 8B 06 48 8D 4C 24 20 C5 F8 10 00 8B 50 10 C5 F8 29 01 E8 EA D9 01 00");
    add("ScriptMutexLock", ResolveMode::CallRel32, 25, 1, 5, false, 0x00004B40ULL,
        "56 57 48 83 EC 38 83 79 10 00 48 89 CE 78 3F 48 8D 3D ?? ?? ?? ?? 48 89 F9 E8 ?? ?? ?? ?? 48 8B 06 48 8D 4C 24 20 C5 F8 10 00 8B 50 10 C5 F8 29 01 E8 EA D9 01 00");
    add("PedPoolPtr", ResolveMode::RipRel32, 22, 3, 7, false, 0x0ABB6918ULL,
        "56 57 48 83 EC 78 44 8B 01 49 81 F8 FF FF 01 00 0F 84 ?? ?? ?? ?? 48 8B 15 ?? ?? ?? ?? 44 89 C0 25 FF FF 01 00 4C 8B 4A 28 45 8B 0C 81 C4 62 30 F2 52 30 0F 85 ?? ?? ?? ?? 41 81 E0 00 00 FE FF 41 81 E1 00 00 FE 07 45 39 C1 0F 85 A0 00 00 00");
    add("SysPause", ResolveMode::RipRel32, 16, 2, 7, false, 0x07446278ULL,
        "E2 78 F7 C6 EB EE CC CC CC CC CC CC CC CC CC CC 80 3D ?? ?? ?? ?? 00 0F 95 C0 C3 CC CC CC CC CC");
    add("GrcViewportActivePtr", ResolveMode::RipRel32, 17, 3, 7, false, 0x0A94D9F0ULL,
        "41 57 41 56 56 57 53 48 81 EC 90 07 00 00 48 89 CE 48 8B 0D ?? ?? ?? ?? 48 89 D7 48 85 C9 74 66");
    add("GrcViewportArray", ResolveMode::RipRel32, 22, 3, 7, false, 0x0A94BBB0ULL,
        "5B 5F 5E 41 5E 41 5F C3 E8 ?? ?? ?? ?? 48 98 48 69 C8 30 07 00 00 48 8D 05 ?? ?? ?? ?? 48 01 C8 EB 85");
    add("GrcViewportSlotTable", ResolveMode::RipRel32, 5, 3, 7, false, 0x0A210CB8ULL,
        "B9 5C 00 00 00 48 8D 05 ?? ?? ?? ?? C5 FA 10 5B 08 C5 FA 10 0B C5 FA 10 53 04");
    add("GrcScreenResolution", ResolveMode::RipRel32, 0, 4, 8, false, 0x099FECFCULL,
        "C5 F9 6E 05 ?? ?? ?? ?? C4 E2 79 18 0D ?? ?? ?? ?? C5 D8 57 E4 C4 E2 79 18 3D");
    return p;
}

inline bool LoadSignatureProfileFromJson(const std::string& json, SignatureProfile& out) {
    out = SignatureProfile{};
    size_t arrKey = json.find("\"signatures\"");
    if (arrKey == std::string::npos) return false;
    size_t arrStart = json.find('[', arrKey);
    if (arrStart == std::string::npos) return false;
    out.schemaVersion = detail::ExtractJsonInt(json, "schemaVersion", 1);
    std::string bld;
    if (detail::ExtractJsonStr(json, "build", bld) && !bld.empty()) {
        out.build = bld;
    }

    size_t i = arrStart + 1;
    bool inStr = false;
    int braceDepth = 0;
    size_t objStart = std::string::npos;
    for (; i < json.size(); ++i) {
        char c = json[i];
        if (c == '"' && (i == 0 || json[i - 1] != '\\')) {
            inStr = !inStr;
            continue;
        }
        if (inStr) continue;
        if (c == ']' && braceDepth == 0) break;
        if (c == '{') {
            if (braceDepth == 0) objStart = i;
            ++braceDepth;
        } else if (c == '}') {
            --braceDepth;
            if (braceDepth == 0 && objStart != std::string::npos) {
                std::string obj = json.substr(objStart, i - objStart + 1);
                SignatureEntry e{};
                std::string modeStr, fbStr, patStr;
                detail::ExtractJsonStr(obj, "name", e.name);
                detail::ExtractJsonStr(obj, "mode", modeStr);
                detail::ExtractJsonStr(obj, "fallbackRva", fbStr);
                detail::ExtractJsonStr(obj, "pattern", patStr);
                e.offset = detail::ExtractJsonInt(obj, "offset", 0);
                e.dispOffset = detail::ExtractJsonInt(obj, "dispOffset", 0);
                e.instrLen = detail::ExtractJsonInt(obj, "instrLen", 0);
                e.required = detail::ExtractJsonBool(obj, "required", false);
                e.fallbackRva = static_cast<uintptr_t>(std::strtoull(fbStr.c_str(), nullptr, 16));
                if (modeStr == "rip_rel32") e.mode = ResolveMode::RipRel32;
                else if (modeStr == "call_rel32") e.mode = ResolveMode::CallRel32;
                else e.mode = ResolveMode::Direct;
                e.pattern = ParsePatternString(patStr);
                NormalizeTlsWildcards(e.pattern);
                if (!e.name.empty() && !e.pattern.empty()) {
                    out.signatures.push_back(std::move(e));
                }
                objStart = std::string::npos;
            }
        }
    }
    return !out.signatures.empty();
}

inline bool LoadSignatureProfileFromFile(const std::wstring& path, SignatureProfile& out) {
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER sz{};
    if (!GetFileSizeEx(h, &sz) || sz.QuadPart <= 0 || sz.QuadPart > 2 * 1024 * 1024) {
        CloseHandle(h);
        return false;
    }
    std::string raw(static_cast<size_t>(sz.QuadPart), '\0');
    DWORD readBytes = 0;
    BOOL ok = ReadFile(h, raw.data(), static_cast<DWORD>(raw.size()), &readBytes, nullptr);
    CloseHandle(h);
    if (!ok || readBytes == 0) return false;
    raw.resize(readBytes);
    return LoadSignatureProfileFromJson(raw, out);
}

inline bool ResolveFromProfile(
    uintptr_t base,
    const SignatureProfile& profile,
    ResolvedCoreRvas& out,
    std::string& outSummary) {
    out = ResolvedCoreRvas{};
    out.scannedCount = static_cast<int>(profile.signatures.size());
    uintptr_t textStart = 0;
    size_t textSize = 0;
    if (!detail::FindTextSectionPod(base, textStart, textSize)) {
        outSummary = "AOB scanner: .text unavailable -> Build 1.0.2.1 fallback RVAs active";
        return false;
    }
    const auto* mem = reinterpret_cast<const uint8_t*>(textStart);
    const uintptr_t sectionRva = textStart - base;

    for (const auto& sig : profile.signatures) {
        uintptr_t resolved = 0;
        const bool ok = ResolveSignatureInBuffer(mem, textSize, sectionRva, sig, resolved);
        const uintptr_t value = ok ? resolved : sig.fallbackRva;
        if (ok) {
            ++out.matchedCount;
        } else {
            if (sig.required) ++out.requiredMissing;
            if (!out.degradedSubsystems.empty()) out.degradedSubsystems += ",";
            out.degradedSubsystems += sig.name;
            if (sig.name == "PedResolve") out.hasPedResolve = false;
            else if (sig.name == "SpatialFindInSphere" || sig.name == "ScriptEntityMutex" || sig.name == "ScriptMutexLock") {
                out.hasSpatialEnum = false;
            } else if (sig.name == "PedPoolPtr") {
                out.hasLiveLookPool = false;
            } else if (sig.name == "GrcViewportActivePtr" || sig.name == "GrcViewportArray") {
                out.hasViewportProjection = false;
            }
        }

        if (sig.name == "ScriptTickThunk" && value != 0) out.scriptTickThunk = value;
        else if (sig.name == "ScriptTickCallTarget" && ok && value != 0) out.scriptTickThunk = value;
        else if (sig.name == "LockScriptHeap" && value != 0) out.lockScriptHeap = value;
        else if (sig.name == "UnlockScriptHeap" && value != 0) out.unlockScriptHeap = value;
        else if (sig.name == "GetCurrentScriptHandler" && value != 0) out.getCurrentScriptHandler = value;
        else if (sig.name == "ResolveRedirectedScrType" && value != 0) out.resolveRedirectedScrType = value;
        else if (sig.name == "PedResolve" && value != 0) out.pedResolve = value;
        else if (sig.name == "SpatialFindInSphere" && value != 0) out.spatialFindInSphere = value;
        else if (sig.name == "ScriptEntityMutex" && value != 0) out.scriptEntityMutex = value;
        else if (sig.name == "ScriptMutexLock" && value != 0) out.scriptMutexLock = value;
        else if (sig.name == "PedPoolPtr" && value != 0) out.pedPoolPtr = value;
        else if (sig.name == "SysPause" && value != 0) out.sysPause = value;
        else if (sig.name == "GrcViewportActivePtr" && value != 0) out.grcViewportActivePtr = value;
        else if (sig.name == "GrcViewportArray" && value != 0) out.grcViewportArray = value;
        else if (sig.name == "GrcViewportSlotTable" && value != 0) out.grcViewportSlotTable = value;
        else if (sig.name == "GrcScreenResolution" && value != 0) out.grcScreenResolution = value;
    }

    char buf[256];
    std::snprintf(
        buf, sizeof(buf),
        "AOB scanner (%s): %d/%d resolved (tick=0x%llX, heap=0x%llX, mutex=0x%llX, pedPool=0x%llX%s%s)",
        profile.build.c_str(),
        out.matchedCount, out.scannedCount,
        static_cast<unsigned long long>(out.scriptTickThunk),
        static_cast<unsigned long long>(out.lockScriptHeap),
        static_cast<unsigned long long>(out.scriptEntityMutex),
        static_cast<unsigned long long>(out.pedPoolPtr),
        out.degradedSubsystems.empty() ? "" : ", degraded=",
        out.degradedSubsystems.c_str());
    outSummary = buf;
    return out.requiredMissing == 0;
}

inline bool ResolveCoreSymbols(uintptr_t base, ResolvedCoreRvas& out, std::string& outSummary) {
    SignatureProfile prof = DefaultBuild1021Profile();
    return ResolveFromProfile(base, prof, out, outSummary);
}

}  // namespace scarlett::aob
