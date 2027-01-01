// SPDX-License-Identifier: Apache-2.0
#include "scarlett_opus_abi.h"
#include <windows.h>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <vector>

int main()
{
    HMODULE mod = LoadLibraryW(L"scarlett_opus.dll");
    if (!mod) { std::printf("FAIL load scarlett_opus.dll (%lu)\n", GetLastError()); return 1; }

    using FnVer = const char* (*)();
    using FnEncCreate = void* (*)(int32_t, int32_t, int32_t);
    using FnEncDestroy = void (*)(void*);
    using FnEncode = int32_t (*)(void*, const int16_t*, int32_t, uint8_t*, int32_t);
    using FnDecCreate = void* (*)(int32_t, int32_t);
    using FnDecDestroy = void (*)(void*);
    using FnDecode = int32_t (*)(void*, const uint8_t*, int32_t, int16_t*, int32_t, int32_t);

    auto fnVer = reinterpret_cast<FnVer>(GetProcAddress(mod, "scarlett_opus_version"));
    auto fnEncCreate = reinterpret_cast<FnEncCreate>(GetProcAddress(mod, "scarlett_opus_encoder_create"));
    auto fnEncDestroy = reinterpret_cast<FnEncDestroy>(GetProcAddress(mod, "scarlett_opus_encoder_destroy"));
    auto fnEncode = reinterpret_cast<FnEncode>(GetProcAddress(mod, "scarlett_opus_encode"));
    auto fnDecCreate = reinterpret_cast<FnDecCreate>(GetProcAddress(mod, "scarlett_opus_decoder_create"));
    auto fnDecDestroy = reinterpret_cast<FnDecDestroy>(GetProcAddress(mod, "scarlett_opus_decoder_destroy"));
    auto fnDecode = reinterpret_cast<FnDecode>(GetProcAddress(mod, "scarlett_opus_decode"));

    if (!fnVer || !fnEncCreate || !fnEncDestroy || !fnEncode || !fnDecCreate || !fnDecDestroy || !fnDecode)
    {
        std::printf("FAIL exports missing\n");
        return 2;
    }

    constexpr int kRate = 48000;
    constexpr int kFrame = 960; // 20 ms
    void* enc = fnEncCreate(kRate, 1, 24000);
    void* dec = fnDecCreate(kRate, 1);
    if (!enc || !dec) { std::printf("FAIL create enc/dec\n"); return 3; }

    std::vector<int16_t> pcmIn(kFrame);
    for (int i = 0; i < kFrame; ++i)
        pcmIn[i] = static_cast<int16_t>(9000.0 * std::sin(2.0 * 3.14159265358979 * 440.0 * i / kRate));

    uint8_t pkt[512]{};
    int32_t encBytes = fnEncode(enc, pcmIn.data(), kFrame, pkt, sizeof(pkt));
    if (encBytes <= 0 || encBytes >= 240)
    {
        std::printf("FAIL encode size=%d\n", encBytes);
        return 4;
    }

    std::vector<int16_t> pcmOut(kFrame, 0);
    // Opus encoder uses initial frames; run 3 consecutive frames to check steady RMS
    for (int iter = 0; iter < 3; ++iter)
    {
        encBytes = fnEncode(enc, pcmIn.data(), kFrame, pkt, sizeof(pkt));
        int32_t decSamples = fnDecode(dec, pkt, encBytes, pcmOut.data(), kFrame, 0);
        if (decSamples != kFrame) { std::printf("FAIL decode samples=%d\n", decSamples); return 5; }
    }

    double sq = 0.0;
    for (int16_t s : pcmOut) sq += double(s) * double(s);
    double rms = std::sqrt(sq / kFrame);
    if (rms < 500.0) { std::printf("FAIL low rms=%.1f\n", rms); return 6; }

    // Test PLC
    std::vector<int16_t> plcOut(kFrame, 0);
    int32_t plcSamples = fnDecode(dec, nullptr, 0, plcOut.data(), kFrame, 0);
    if (plcSamples != kFrame) { std::printf("FAIL plc samples=%d\n", plcSamples); return 7; }

    fnEncDestroy(enc);
    fnDecDestroy(dec);
    // Two seconds of a fan: almost nothing of it is left, nobody seems to speak, and it takes little of a processor.
    using FnClean = float (*)(void*, int16_t*, int32_t);
    auto fnCleanCreate = reinterpret_cast<void* (*)()>(GetProcAddress(mod, "scarlett_clean_create"));
    auto fnCleanDestroy = reinterpret_cast<void (*)(void*)>(GetProcAddress(mod, "scarlett_clean_destroy"));
    auto fnClean = reinterpret_cast<FnClean>(GetProcAddress(mod, "scarlett_clean_frames"));
    if (!fnCleanCreate || !fnCleanDestroy || !fnClean) { std::printf("FAIL exports of the cleaning missing\n"); return 8; }
    void* clean = fnCleanCreate();
    if (!clean) { std::printf("FAIL create clean\n"); return 9; }
    uint32_t dice = 12345;
    double before = 0, after = 0, low = 0;
    float sure = 0;
    LARGE_INTEGER t0{}, t1{}, hz{};
    QueryPerformanceFrequency(&hz);
    QueryPerformanceCounter(&t0);
    for (int f = 0; f < 100; ++f)
    {
        int16_t pcm[kFrame];
        for (int16_t& v : pcm)
        {
            dice = dice * 1664525u + 1013904223u;
            low += 0.05 * ((double(dice >> 16) - 32768.0) * 0.4 - low);
            v = static_cast<int16_t>(low);
        }
        if (f >= 50) for (int16_t v : pcm) before += double(v) * v;
        const float one = fnClean(clean, pcm, kFrame);
        if (one < 0) { std::printf("FAIL clean\n"); return 10; }
        if (f >= 50) { for (int16_t v : pcm) after += double(v) * v; sure = one > sure ? one : sure; }
    }
    QueryPerformanceCounter(&t1);
    const double taken = 100.0 * double(t1.QuadPart - t0.QuadPart) / double(hz.QuadPart) / 2.0;
    const double less = 10 * std::log10((before + 1) / (after + 1));
    int16_t odd[481]{};
    if (fnClean(clean, odd, 481) >= 0 || fnClean(nullptr, odd, 480) >= 0) { std::printf("FAIL clean takes anything\n"); return 11; }
    fnCleanDestroy(clean);
    std::printf("clean: a fan is %.1f dB less, somebody speaks %.2f, %.2f%% of a core\n", less, sure, taken);
    if (less < 12 || sure > 0.6f) { std::printf("FAIL the noise stays\n"); return 12; }

    std::printf("SCARLETT_OPUS SELF-CHECK OK (ver=%s, enc=%dB, rms=%.1f, plc=%d)\n",
        fnVer(), encBytes, rms, plcSamples);
    return 0;
}
