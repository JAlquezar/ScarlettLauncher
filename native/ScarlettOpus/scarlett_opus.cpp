// SPDX-License-Identifier: Apache-2.0
// Clean-room bridge exposing libopus 48 kHz VoIP encode/decode/PLC over C ABI.
#define SCARLETT_OPUS_EXPORTS
#include "scarlett_opus_abi.h"
#include "opus.h"
#include "rnnoise.h"

#include <algorithm>
#include <cmath>

extern "C" {

SCARLETT_OPUS_API const char* scarlett_opus_version(void)
{
    return opus_get_version_string();
}

SCARLETT_OPUS_API void* scarlett_opus_encoder_create(int32_t sample_rate, int32_t channels, int32_t bitrate_bps)
{
    int err = OPUS_OK;
    OpusEncoder* enc = opus_encoder_create(sample_rate, channels, OPUS_APPLICATION_VOIP, &err);
    if (!enc || err != OPUS_OK)
    {
        if (enc) opus_encoder_destroy(enc);
        return nullptr;
    }
    if (bitrate_bps > 0)
        opus_encoder_ctl(enc, OPUS_SET_BITRATE(bitrate_bps));
    opus_encoder_ctl(enc, OPUS_SET_SIGNAL(OPUS_SIGNAL_VOICE));
    opus_encoder_ctl(enc, OPUS_SET_COMPLEXITY(6));
    opus_encoder_ctl(enc, OPUS_SET_INBAND_FEC(1));
    opus_encoder_ctl(enc, OPUS_SET_PACKET_LOSS_PERC(10));
    opus_encoder_ctl(enc, OPUS_SET_DTX(1));
    return enc;
}

SCARLETT_OPUS_API void scarlett_opus_encoder_destroy(void* enc)
{
    if (enc) opus_encoder_destroy(static_cast<OpusEncoder*>(enc));
}

SCARLETT_OPUS_API int32_t scarlett_opus_encode(
    void* enc,
    const int16_t* pcm,
    int32_t frame_size,
    uint8_t* out_data,
    int32_t max_bytes)
{
    if (!enc || !pcm || !out_data || frame_size <= 0 || max_bytes <= 0) return -1;
    return opus_encode(static_cast<OpusEncoder*>(enc), pcm, frame_size, out_data, max_bytes);
}

SCARLETT_OPUS_API void* scarlett_opus_decoder_create(int32_t sample_rate, int32_t channels)
{
    int err = OPUS_OK;
    OpusDecoder* dec = opus_decoder_create(sample_rate, channels, &err);
    if (!dec || err != OPUS_OK)
    {
        if (dec) opus_decoder_destroy(dec);
        return nullptr;
    }
    return dec;
}

SCARLETT_OPUS_API void scarlett_opus_decoder_destroy(void* dec)
{
    if (dec) opus_decoder_destroy(static_cast<OpusDecoder*>(dec));
}

SCARLETT_OPUS_API int32_t scarlett_opus_decode(
    void* dec,
    const uint8_t* data,
    int32_t len,
    int16_t* out_pcm,
    int32_t frame_size,
    int32_t decode_fec)
{
    if (!dec || !out_pcm || frame_size <= 0) return -1;
    const unsigned char* ptr = (data && len > 0) ? data : nullptr;
    int32_t plen = (ptr) ? len : 0;
    return opus_decode(static_cast<OpusDecoder*>(dec), ptr, plen, out_pcm, frame_size, decode_fec ? 1 : 0);
}

SCARLETT_OPUS_API void* scarlett_clean_create(void)
{
    return rnnoise_get_frame_size() == 480 ? rnnoise_create(nullptr) : nullptr;
}

SCARLETT_OPUS_API void scarlett_clean_destroy(void* clean)
{
    if (clean) rnnoise_destroy(static_cast<DenoiseState*>(clean));
}

SCARLETT_OPUS_API float scarlett_clean_frames(void* clean, int16_t* pcm, int32_t samples)
{
    if (!clean || !pcm || samples <= 0 || samples % 480 != 0) return -1.0f;
    float sure = 0.0f, frame[480];
    for (int32_t at = 0; at < samples; at += 480)
    {
        for (int i = 0; i < 480; ++i) frame[i] = pcm[at + i];
        sure = (std::max)(sure, rnnoise_process_frame(static_cast<DenoiseState*>(clean), frame, frame));
        for (int i = 0; i < 480; ++i) pcm[at + i] = static_cast<int16_t>(std::lround((std::max)(-32768.0f, (std::min)(32767.0f, frame[i]))));
    }
    return sure;
}

}
