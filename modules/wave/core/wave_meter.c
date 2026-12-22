// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "wave_meter.h"

#include <math.h>
#include <string.h>

#define WAVE_RMS_TO_PEAK 1.41421356f /* sine RMS→peak (sqrt(2)) */

void wave_meter_init(WaveMeter *m)
{
    memset(m, 0, sizeof *m);
    m->silent_ms = WAVE_SILENCE_MS;
}

static float level_for_peak(float peak)
{
    float db;
    if (peak <= 0.0f)
        return 0.0f;
    db = 20.0f * log10f(peak);
    if (db <= WAVE_FLOOR_DB)
        return 0.0f;
    if (db >= 0.0f)
        return 1.0f;
    return (db - WAVE_FLOOR_DB) / -WAVE_FLOOR_DB;
}

void wave_meter_tick(WaveMeter *m, const WaveBin *bins, size_t n, unsigned elapsed_ms)
{
    float peak = 0.0f;
    float band_peak[WAVE_BANDS] = { 0.0f, 0.0f, 0.0f };
    int b;
    size_t i;

    for (i = 0; i < n; i++) {
        float a = fabsf(bins[i].min);
        float mx = fabsf(bins[i].max);
        if (a > peak)
            peak = a;
        if (mx > peak)
            peak = mx;
        if (bins[i].low > band_peak[WAVE_BAND_LOW])
            band_peak[WAVE_BAND_LOW] = bins[i].low;
        if (bins[i].mid > band_peak[WAVE_BAND_MID])
            band_peak[WAVE_BAND_MID] = bins[i].mid;
        if (bins[i].high > band_peak[WAVE_BAND_HIGH])
            band_peak[WAVE_BAND_HIGH] = bins[i].high;
    }

    if (level_for_peak(peak) > 0.0f)
        m->silent_ms = 0;
    else
        m->silent_ms += elapsed_ms;

    for (b = 0; b < WAVE_BANDS; b++) {
        float level = level_for_peak(band_peak[b] * WAVE_RMS_TO_PEAK);
        float fallen = m->envelope[b] - WAVE_DECAY_PER_MS * (float)elapsed_ms;
        m->envelope[b] = level > fallen ? level : (fallen > 0.0f ? fallen : 0.0f);
    }
}

int wave_meter_is_silent(const WaveMeter *m)
{
    return m->silent_ms >= WAVE_SILENCE_MS;
}

unsigned wave_meter_silent_ms(const WaveMeter *m)
{
    return m->silent_ms;
}

void wave_meter_heights(const WaveMeter *m, unsigned max_height, unsigned char out[WAVE_BANDS])
{
    int i;
    if (max_height > 255)
        max_height = 255;
    for (i = 0; i < WAVE_BANDS; i++) {
        unsigned h = 1;
        if (!wave_meter_is_silent(m))
            h = (unsigned)lroundf(m->envelope[i] * (float)max_height);
        if (h < 1)
            h = 1;
        if (h > max_height)
            h = max_height;
        out[i] = (unsigned char)h;
    }
}
