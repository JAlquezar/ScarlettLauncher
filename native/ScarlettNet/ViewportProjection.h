// SPDX-License-Identifier: Apache-2.0
// Clean-room direct grcViewport memory reader & 4x4 row-vector world-to-screen projector
// verified against Build 1.0.2.1 (0x051FCC50 / 0x04F1D350 / 0x04FA0445) with POD SEH safety.
#pragma once

#include "AobScanner.h"

#include <cmath>
#include <cstdint>
#include <cstring>

namespace scarlett::viewport {

struct Mat4x4 {
    float m[4][4]{};
};

struct ViewportMatrixSnapshot {
    bool valid = false;
    Mat4x4 composite{}; // A * B * C * W matching 0x04F1D350
    float width = 1920.0f;
    float height = 1080.0f;
};

inline Mat4x4 MultiplyMat4(const Mat4x4& L, const Mat4x4& R) noexcept {
    Mat4x4 out{};
    for (int i = 0; i < 4; ++i) {
        for (int j = 0; j < 4; ++j) {
            out.m[i][j] =
                L.m[i][0] * R.m[0][j] +
                L.m[i][1] * R.m[1][j] +
                L.m[i][2] * R.m[2][j] +
                L.m[i][3] * R.m[3][j];
        }
    }
    return out;
}

inline Mat4x4 ComputeCompositeMatrix(const Mat4x4& A, const Mat4x4& B, const Mat4x4& C, const Mat4x4& W) noexcept {
    Mat4x4 bc = MultiplyMat4(B, C);
    Mat4x4 abc = MultiplyMat4(A, bc);
    return MultiplyMat4(abc, W);
}

inline bool ProjectWorldToScreen(
    const ViewportMatrixSnapshot& snap,
    float wx,
    float wy,
    float wz,
    float& outNormX,
    float& outNormY) noexcept {
    outNormX = -1.0f;
    outNormY = -1.0f;
    if (!snap.valid || snap.width < 16.0f || snap.height < 16.0f) return false;
    if (!std::isfinite(wx) || !std::isfinite(wy) || !std::isfinite(wz)) return false;

    const auto& M = snap.composite.m;
    const float cx = wx * M[0][0] + wy * M[1][0] + wz * M[2][0] + M[3][0];
    const float cy = wx * M[0][1] + wy * M[1][1] + wz * M[2][1] + M[3][1];
    const float cw = wx * M[0][3] + wy * M[1][3] + wz * M[2][3] + M[3][3];
    if (!std::isfinite(cw) || cw <= 0.0001f) return false;

    const float invW = 1.0f / cw;
    const float nx = (cx * invW) / snap.width;
    const float ny = (cy * invW) / snap.height;
    if (!std::isfinite(nx) || !std::isfinite(ny)) return false;
    if (nx < -0.25f || nx > 1.25f || ny < -0.25f || ny > 1.25f) return false;

    outNormX = nx;
    outNormY = ny;
    return true;
}

namespace detail {

struct RawViewportPod {
    Mat4x4 a;
    Mat4x4 b;
    Mat4x4 c;
    Mat4x4 w;
    int32_t width;
    int32_t height;
};

inline bool TryCopyViewportRawSeh(
    uintptr_t base,
    uintptr_t activePtrRva,
    uintptr_t arrayRva,
    uintptr_t slotTableRva,
    uintptr_t screenHeightRva,
    RawViewportPod& outRaw) noexcept {
    __try {
        if (!base || !arrayRva) return false;
        uintptr_t vp = 0;
        if (activePtrRva) {
            uintptr_t activeObj = *reinterpret_cast<const uintptr_t*>(base + activePtrRva);
            if (activeObj > 0x10000ULL) {
                vp = activeObj + 0x10ULL; // 0x04E3BFA0
            }
        }
        if (!vp) {
            int32_t slot = 0;
            if (slotTableRva) {
                slot = *reinterpret_cast<const int32_t*>(base + slotTableRva + 0x5CULL);
                if (slot < 0 || slot >= 16) {
                    slot = *reinterpret_cast<const int32_t*>(base + slotTableRva + 0x58ULL);
                }
            }
            if (slot < 0 || slot >= 16) slot = 0;
            vp = base + arrayRva + static_cast<uintptr_t>(slot) * 0x730ULL;
        }
        const auto* bytes = reinterpret_cast<const uint8_t*>(vp);
        std::memcpy(&outRaw.a, bytes + 0x000, sizeof(Mat4x4));
        std::memcpy(&outRaw.b, bytes + 0x040, sizeof(Mat4x4));
        std::memcpy(&outRaw.c, bytes + 0x080, sizeof(Mat4x4));
        std::memcpy(&outRaw.w, bytes + 0x200, sizeof(Mat4x4));

        outRaw.width = 1920;
        outRaw.height = 1080;
        if (screenHeightRva > 4) {
            int32_t h = *reinterpret_cast<const int32_t*>(base + screenHeightRva);
            int32_t w = *reinterpret_cast<const int32_t*>(base + screenHeightRva - 4ULL);
            if (w >= 320 && w <= 16384 && h >= 200 && h <= 16384) {
                outRaw.width = w;
                outRaw.height = h;
            }
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

}  // namespace detail

inline bool TryReadActiveViewport(
    uintptr_t gameBase,
    const aob::ResolvedCoreRvas& rvas,
    ViewportMatrixSnapshot& outSnap) noexcept {
    outSnap.valid = false;
    if (!gameBase) return false;
    detail::RawViewportPod raw{};
    if (!detail::TryCopyViewportRawSeh(
            gameBase,
            rvas.grcViewportActivePtr,
            rvas.grcViewportArray,
            rvas.grcViewportSlotTable,
            rvas.grcScreenResolution,
            raw)) {
        return false;
    }
    outSnap.composite = ComputeCompositeMatrix(raw.a, raw.b, raw.c, raw.w);
    outSnap.width = static_cast<float>(raw.width);
    outSnap.height = static_cast<float>(raw.height);
    outSnap.valid = std::isfinite(outSnap.composite.m[3][3]);
    return outSnap.valid;
}

}  // namespace scarlett::viewport
