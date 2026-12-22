// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "wave_pcm.h"

#include <stdint.h>
#include <string.h>

static int32_t read_s24(const uint8_t *p)
{
    uint32_t value = (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16);
    if (value & 0x00800000u)
        value |= 0xff000000u;
    return (int32_t)value;
}

size_t wave_pcm_to_float(const void *data, WavePcmFormat format, size_t samples,
                         int silent, float *out)
{
    if (!out)
        return 0;
    if (silent) {
        memset(out, 0, samples * sizeof(*out));
        return samples;
    }
    if (!data)
        return 0;

    const uint8_t *bytes = (const uint8_t *)data;
    for (size_t i = 0; i < samples; i++) {
        switch (format) {
        case WAVE_PCM_F32:
            memcpy(&out[i], bytes + i * sizeof(float), sizeof(float));
            break;
        case WAVE_PCM_S16: {
            int16_t value;
            memcpy(&value, bytes + i * sizeof(value), sizeof(value));
            out[i] = (float)value / 32768.0f;
            break;
        }
        case WAVE_PCM_S24:
            out[i] = (float)read_s24(bytes + i * 3) / 8388608.0f;
            break;
        case WAVE_PCM_S32: {
            int32_t value;
            memcpy(&value, bytes + i * sizeof(value), sizeof(value));
            out[i] = (float)((double)value / 2147483648.0);
            break;
        }
        default:
            return 0;
        }
    }
    return samples;
}
