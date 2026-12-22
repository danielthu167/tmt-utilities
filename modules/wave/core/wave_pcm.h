// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#ifndef TMT_WAVE_PCM_H
#define TMT_WAVE_PCM_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    WAVE_PCM_F32,
    WAVE_PCM_S16,
    WAVE_PCM_S24,
    WAVE_PCM_S32
} WavePcmFormat;

size_t wave_pcm_to_float(const void *data, WavePcmFormat format, size_t samples,
                         int silent, float *out);

#ifdef __cplusplus
}
#endif

#endif
