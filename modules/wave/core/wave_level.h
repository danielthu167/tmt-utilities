// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/*
 * Level readout for the Wave visualizer HUD: window peak, peak hold, RMS and a clip flag in
 * dBFS, plus locale-neutral text helpers. Neutral C99: no OS headers, no allocation. Fed one
 * window of mono samples at a time (main thread); time only advances via wave_level_tick.
 */
#ifndef TMT_WAVE_LEVEL_H
#define TMT_WAVE_LEVEL_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define WAVE_LEVEL_FLOOR_DB (-60.0f)
#define WAVE_LEVEL_HOLD_MS 1500.0f
#define WAVE_LEVEL_CLIP_HOLD_MS 1000.0f
#define WAVE_LEVEL_CLIP_THRESHOLD 0.999f       /* |sample| >= this counts as 0 dBFS */
#define WAVE_LEVEL_HOLD_DECAY_DB_PER_S 20.0f   /* after HOLD_MS; never below the current peak */

typedef struct {
    float peak_db;   /* last window's peak */
    float hold_db;   /* peak hold */
    float rms_db;    /* last window's RMS */
    float hold_ms;   /* time since the hold was last raised */
    float clip_ms;   /* remaining clip indication */
} WaveLevel;

void wave_level_init(WaveLevel *l);
void wave_level_push(WaveLevel *l, const float *samples, size_t n);
void wave_level_tick(WaveLevel *l, float elapsed_ms);
float wave_level_peak_db(const WaveLevel *l);
float wave_level_hold_db(const WaveLevel *l);
float wave_level_rms_db(const WaveLevel *l);
int wave_level_clipping(const WaveLevel *l);

/* "-3.2" with one decimal, "-inf" at or below the floor. snprintf return semantics. */
int wave_level_format_db(float db, char *buf, size_t cap);
/* Always "HH:MM:SS" (hours widen past 99); negative time is 0. snprintf return semantics. */
int wave_format_timecode(double ms, char *buf, size_t cap);

#ifdef __cplusplus
}
#endif

#endif
