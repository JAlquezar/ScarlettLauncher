// SPDX-License-Identifier: Apache-2.0
// Clean-room PE .text AOB signature scanner for RAGE 9 core runtime resilience.
#pragma once

#include <windows.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

namespace scarlett::aob {

struct ResolvedCoreRvas {
    uintptr_t scriptTickThunk = 0x03DE2540ULL;
    uintptr_t lockScriptHeap = 0x00671590ULL;
    uintptr_t unlockScriptHeap = 0x00671B00ULL;
    uintptr_t getCurrentScriptHandler = 0x00A54D90ULL;
    uintptr_t resolveRedirectedScrType = 0x03345820ULL;
    uintptr_t pedResolve = 0x0526E340ULL;
    uintptr_t spatialFindInSphere = 0x04F8D270ULL;
    int matchedCount = 0;
    int scannedCount = 7;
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
inline uintptr_t ScanUniquePod(uintptr_t start, size_t size, const int16_t* pat, size_t patLen) noexcept {
    if (!start || !pat || patLen == 0 || size < patLen) return 0;
    const auto* mem = reinterpret_cast<const uint8_t*>(start);
    uintptr_t matchRva = 0;
    size_t hits = 0;
    __try {
        const uint8_t first = static_cast<uint8_t>(pat[0]);
        for (size_t i = 0; i <= size - patLen; ++i) {
            if (pat[0] >= 0 && mem[i] != first) continue;
            bool ok = true;
            for (size_t k = 1; k < patLen; ++k) {
                if (pat[k] >= 0 && mem[i + k] != static_cast<uint8_t>(pat[k])) {
                    ok = false;
                    break;
                }
            }
            if (ok) {
                matchRva = i;
                if (++hits > 1) return 0;  // reject ambiguous multi-hit pattern
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
    return hits == 1 ? matchRva : 0;
}

inline uintptr_t ScanSectionRva(
    uintptr_t base,
    uintptr_t textStart,
    size_t textSize,
    const int16_t* pat,
    size_t patLen,
    uintptr_t fallbackRva) noexcept {
    uintptr_t offsetInText = ScanUniquePod(textStart, textSize, pat, patLen);
    if (offsetInText == 0) return fallbackRva;
    return (textStart - base) + offsetInText;
}

}  // namespace detail

inline bool ResolveCoreSymbols(uintptr_t base, ResolvedCoreRvas& out, std::string& outSummary) {
    out = ResolvedCoreRvas{};
    uintptr_t textStart = 0;
    size_t textSize = 0;
    if (!detail::FindTextSectionPod(base, textStart, textSize)) {
        outSummary = "AOB scanner: .text unavailable -> Build 1.0.2.1 fallback RVAs active";
        return false;
    }

    static constexpr int16_t kPatTick[] = {
        0xE9, 0x0B, 0x00, 0x00, 0x00, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC,
        0xCC, 0xCC, 0xCC, 0xCC, 0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54,
        0x56, 0x57, 0x55, 0x53, 0x48, 0x81, 0xEC, 0xD8, 0x04, 0x00, 0x00, 0xC5,
        0xF9, 0x7F, 0xB4, 0x24
    };
    static constexpr int16_t kPatLockHeap[] = {
        0x41, 0x57, 0x41, 0x56, 0x41, 0x54, 0x56, 0x57, 0x53, 0x48, 0x83, 0xEC,
        0x28, 0x8B, 0x05, -1, -1, -1, -1, 0x65, 0x48, 0x8B, 0x0C, 0x25, 0x58,
        0x00, 0x00, 0x00, 0x48, 0x8B, 0x04, 0xC1, 0x80, 0xB8, 0x08, 0x00, 0x00,
        0x00, 0x00, 0x74, 0x15, 0x65, 0x48, 0x8B, 0x04, 0x25, 0x58, 0x00, 0x00,
        0x00, 0x48, 0x8B, 0x00, 0x4C, 0x8B, 0xB0, 0x70, 0x14, 0x00, 0x00, 0xEB,
        0x30
    };
    static constexpr int16_t kPatUnlockHeap[] = {
        0x41, 0x57, 0x41, 0x56, 0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xEC, 0x28,
        0x8B, 0x05, -1, -1, -1, -1, 0x65, 0x48, 0x8B, 0x0C, 0x25, 0x58, 0x00,
        0x00, 0x00, 0x48, 0x8B, 0x04, 0xC1, 0x80, 0xB8, 0x08, 0x00, 0x00, 0x00,
        0x00, 0x74, 0x15, 0x65, 0x48, 0x8B, 0x04, 0x25, 0x58, 0x00, 0x00, 0x00,
        0x48, 0x8B, 0x00, 0x48, 0x8B, 0xB0, 0x70, 0x14, 0x00, 0x00, 0xEB, 0x2B,
        0xE8, -1, -1, -1, -1, 0x8B, 0x05, -1, -1, -1, -1, 0x65, 0x48, 0x8B,
        0x0C, 0x25, 0x58, 0x00, 0x00, 0x00, 0x48, 0x8B, 0x04, 0xC1, 0x48, 0x8B,
        0x09, 0x80, 0xB8, 0x08, 0x00, 0x00, 0x00, 0x00, 0x48, 0x8B, 0xB1, 0x70,
        0x14, 0x00, 0x00, 0x74, 0x44
    };
    static constexpr int16_t kPatScriptHandler[] = {
        0x56, 0x48, 0x83, 0xEC, 0x30, 0x48, 0x8D, 0x74, 0x24, 0x2C, 0x48, 0x89,
        0xF1, 0xE8, -1, -1, -1, -1, 0x8B, 0x0E, 0xE8, -1, -1, -1, -1, 0x48,
        0x85, 0xC0, 0x74, 0x0D, 0x48, 0x8B, 0x80, 0x78, 0x03, 0x00, 0x00, 0x48,
        0x83, 0xC4, 0x30, 0x5E, 0xC3
    };
    static constexpr int16_t kPatScrType[] = {
        0x56, 0x53, 0x8B, 0x05, -1, -1, -1, -1, 0x85, 0xC0, 0x0F, 0x94,
        0xC2, 0x48, 0x85, 0xC9, 0x41, 0x0F, 0x94, 0xC0, 0x41, 0x08, 0xD0, 0x0F
    };
    static constexpr int16_t kPatPedResolve[] = {
        0x56, 0x48, 0x83, 0xEC, 0x20, 0xE8, -1, -1, -1, -1, 0x48, 0x85,
        0xC0, 0x74, 0x1E, 0x48, 0x89, 0xC6, 0x48, 0x8B, 0x00, 0xBA, 0x59, 0x16
    };
    static constexpr int16_t kPatSpatial[] = {
        0x48, 0x83, 0xEC, 0x58, 0xC4, 0xE2, 0x79, 0x18, 0xC2, 0x4C, 0x8D, 0x44,
        0x24, 0x40, 0x8B, 0x84, 0x24, 0x80, 0x00, 0x00, 0x00, 0x44, 0x8A, 0x94
    };

    auto resolveOne = [&](const int16_t* pat, size_t len, uintptr_t fb, uintptr_t& dst) {
        uintptr_t off = detail::ScanSectionRva(base, textStart, textSize, pat, len, 0);
        if (off != 0) {
            dst = off;
            ++out.matchedCount;
        } else {
            dst = fb;
        }
    };

    resolveOne(kPatTick, sizeof(kPatTick) / sizeof(kPatTick[0]), out.scriptTickThunk, out.scriptTickThunk);
    resolveOne(kPatLockHeap, sizeof(kPatLockHeap) / sizeof(kPatLockHeap[0]), out.lockScriptHeap, out.lockScriptHeap);
    resolveOne(kPatUnlockHeap, sizeof(kPatUnlockHeap) / sizeof(kPatUnlockHeap[0]), out.unlockScriptHeap, out.unlockScriptHeap);
    resolveOne(kPatScriptHandler, sizeof(kPatScriptHandler) / sizeof(kPatScriptHandler[0]), out.getCurrentScriptHandler, out.getCurrentScriptHandler);
    resolveOne(kPatScrType, sizeof(kPatScrType) / sizeof(kPatScrType[0]), out.resolveRedirectedScrType, out.resolveRedirectedScrType);
    resolveOne(kPatPedResolve, sizeof(kPatPedResolve) / sizeof(kPatPedResolve[0]), out.pedResolve, out.pedResolve);
    resolveOne(kPatSpatial, sizeof(kPatSpatial) / sizeof(kPatSpatial[0]), out.spatialFindInSphere, out.spatialFindInSphere);

    char buf[192];
    std::snprintf(
        buf, sizeof(buf),
        "AOB scanner: %d/%d core symbols resolved (tick=0x%llX, heap=0x%llX, pedRes=0x%llX, spatial=0x%llX)",
        out.matchedCount, out.scannedCount,
        static_cast<unsigned long long>(out.scriptTickThunk),
        static_cast<unsigned long long>(out.lockScriptHeap),
        static_cast<unsigned long long>(out.pedResolve),
        static_cast<unsigned long long>(out.spatialFindInSphere));
    outSummary = buf;
    return out.matchedCount == out.scannedCount;
}

}  // namespace scarlett::aob
