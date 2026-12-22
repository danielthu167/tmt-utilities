// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "wave_level.h"

#include <math.h>
#include <stdio.h>

static float to_db(float amplitude)
{
    float db;
    if (amplitude <= 0.0f)
        return WAVE_LEVEL_FLOOR_DB;
    db = 20.0f * log10f(amplitude);
    return db < WAVE_LEVEL_FLOOR_DB ? WAVE_LEVEL_FLOOR_DB : db;
}

void wave_level_init(WaveLevel *l)
{
    l->peak_db = WAVE_LEVEL_FLOOR_DB;
    l->hold_db = WAVE_LEVEL_FLOOR_DB;
    l->rms_db = WAVE_LEVEL_FLOOR_DB;
    l->hold_ms = 0.0f;
    l->clip_ms = 0.0f;
}

void wave_level_push(WaveLevel *l, const float *samples, size_t n)
{
    float peak = 0.0f;
    double sum_sq = 0.0;
    size_t i;

    for (i = 0; i < n; i++) {
        float a = fabsf(samples[i]);
        if (a > peak)
            peak = a;
        sum_sq += (double)samples[i] * (double)samples[i];
    }
    l->peak_db = to_db(peak);
    l->rms_db = n ? to_db((float)sqrt(sum_sq / (double)n)) : WAVE_LEVEL_FLOOR_DB;
    if (peak >= WAVE_LEVEL_CLIP_THRESHOLD) {
        l->peak_db = 0.0f;
        l->clip_ms = WAVE_LEVEL_CLIP_HOLD_MS;
    }
    if (l->peak_db >= l->hold_db) {
        l->hold_db = l->peak_db;
        l->hold_ms = 0.0f;
    }
}

void wave_level_tick(WaveLevel *l, float elapsed_ms)
{
    float decay_ms;

    if (elapsed_ms <= 0.0f)
        return;
    l->clip_ms = l->clip_ms > elapsed_ms ? l->clip_ms - elapsed_ms : 0.0f;
    /* Only the part of this tick past the hold time decays the hold. */
    decay_ms = l->hold_ms + elapsed_ms - WAVE_LEVEL_HOLD_MS;
    if (decay_ms > elapsed_ms)
        decay_ms = elapsed_ms;
    l->hold_ms += elapsed_ms;
    if (decay_ms > 0.0f) {
        l->hold_db -= WAVE_LEVEL_HOLD_DECAY_DB_PER_S * decay_ms / 1000.0f;
        if (l->hold_db < l->peak_db)
            l->hold_db = l->peak_db;
    }
}

float wave_level_peak_db(const WaveLevel *l) { return l->peak_db; }
float wave_level_hold_db(const WaveLevel *l) { return l->hold_db; }
float wave_level_rms_db(const WaveLevel *l) { return l->rms_db; }
int wave_level_clipping(const WaveLevel *l) { return l->clip_ms > 0.0f; }

int wave_level_format_db(float db, char *buf, size_t cap)
{
    if (db <= WAVE_LEVEL_FLOOR_DB)
        return snprintf(buf, cap, "-inf");
    if (db > -0.05f)
        db = 0.0f;   /* no "-0.0" */
    return snprintf(buf, cap, "%.1f", (double)db);
}

int wave_format_timecode(double ms, char *buf, size_t cap)
{
    unsigned long total = ms > 0.0 ? (unsigned long)(ms / 1000.0) : 0ul;
    return snprintf(buf, cap, "%02lu:%02lu:%02lu", total / 3600ul, (total / 60ul) % 60ul, total % 60ul);
}
