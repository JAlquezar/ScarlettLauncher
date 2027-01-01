// SPDX-License-Identifier: Apache-2.0
// Clean-room C ABI wrapper around libopus (BSD-3-Clause, xiph/opus) for ScarlettVoice 48 kHz, and around RNNoise (BSD-3-Clause,
// xiph/rnnoise), that takes the noise away from a microphone.
#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#if defined(_WIN32) || defined(_WIN64)
  #ifdef SCARLETT_OPUS_EXPORTS
    #define SCARLETT_OPUS_API __declspec(dllexport)
  #else
    #define SCARLETT_OPUS_API __declspec(dllimport)
  #endif
#else
  #define SCARLETT_OPUS_API __attribute__((visibility("default")))
#endif

#define SCARLETT_OPUS_ABI_VERSION 2

SCARLETT_OPUS_API const char* scarlett_opus_version(void);
SCARLETT_OPUS_API void* scarlett_opus_encoder_create(int32_t sample_rate, int32_t channels, int32_t bitrate_bps);
SCARLETT_OPUS_API void scarlett_opus_encoder_destroy(void* enc);
SCARLETT_OPUS_API int32_t scarlett_opus_encode(void* enc, const int16_t* pcm, int32_t frame_size, uint8_t* out_data, int32_t max_bytes);
SCARLETT_OPUS_API void* scarlett_opus_decoder_create(int32_t sample_rate, int32_t channels);
SCARLETT_OPUS_API void scarlett_opus_decoder_destroy(void* dec);
SCARLETT_OPUS_API int32_t scarlett_opus_decode(void* dec, const uint8_t* data, int32_t len, int16_t* out_pcm, int32_t frame_size, int32_t decode_fec);

/* The noise of one microphone. Frames of 10 ms at 48 kHz: any number of samples that is a multiple of 480. */
SCARLETT_OPUS_API void* scarlett_clean_create(void);
SCARLETT_OPUS_API void scarlett_clean_destroy(void* clean);
/* In its place, 10 ms late. From 0 to 1, how sure it is that somebody speaks; less than 0 when it could not. */
SCARLETT_OPUS_API float scarlett_clean_frames(void* clean, int16_t* pcm, int32_t samples);

#ifdef __cplusplus
}
#endif
