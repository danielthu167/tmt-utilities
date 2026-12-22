// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/*
 * Band level meter for Wave. Neutral C99: no OS headers, no I/O.
 * Per UI tick, each band takes the loudest band RMS of the bins drained that tick, scaled
 * over a 60 dB range, with a falling envelope so bars do not flicker.
 * Silence detection uses the overall min/max peak across all bins, not the per-band values.
 */
#ifndef TMT_WAVE_METER_H
#define TMT_WAVE_METER_H

#include "wave_bins.h"

#ifdef __cplusplus
extern "C" {
#endif

#define WAVE_BANDS 3            /* low, mid, high */
#define WAVE_FLOOR_DB (-60.0f)
#define WAVE_DECAY_PER_MS 0.0025f /* envelope fall rate: full scale (1.0) decays in ~400 ms */
#define WAVE_SILENCE_MS 300u

enum { WAVE_BAND_LOW = 0, WAVE_BAND_MID = 1, WAVE_BAND_HIGH = 2 };

typedef struct {
    float envelope[WAVE_BANDS];   /* 0..1, indexed by WAVE_BAND_LOW/MID/HIGH */
    unsigned silent_ms;
} WaveMeter;

void wave_meter_init(WaveMeter *m);
void wave_meter_tick(WaveMeter *m, const WaveBin *bins, size_t n, unsigned elapsed_ms);
int wave_meter_is_silent(const WaveMeter *m);
unsigned wave_meter_silent_ms(const WaveMeter *m);
/* Bar heights 1..max_height per band; all 1 while silent. max_height clamped to 255. */
void wave_meter_heights(const WaveMeter *m, unsigned max_height, unsigned char out[WAVE_BANDS]);

#ifdef __cplusplus
}
#endif

#endif
