// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/*
 * Onset detection + tempo estimate for the Wave visualizer. Neutral C99: no OS headers,
 * no allocation. Fed one spectrum envelope per FFT window (main thread, after
 * wave_spectrum_tick). Time is audio time (window_ms) or explicit idle time, never a wall
 * clock, so results are deterministic.
 */
#ifndef TMT_WAVE_BEAT_H
#define TMT_WAVE_BEAT_H

#include "wave_fft.h"

#ifdef __cplusplus
extern "C" {
#endif

#define WAVE_BEAT_HISTORY 64u   /* flux samples for the adaptive threshold (~1.4 s at 48 kHz) */
#define WAVE_BEAT_IOI 16u       /* inter-onset intervals kept for the tempo estimate */

typedef struct {
    float prev[WAVE_SPECTRUM_BANDS];
    float flux[WAVE_BEAT_HISTORY];
    unsigned flux_count, flux_pos;
    float ioi_ms[WAVE_BEAT_IOI];
    unsigned ioi_count, ioi_pos;
    double now_ms;
    double last_onset_ms;   /* < 0 until the first onset */
    float strength;         /* 0..1, how far the last onset cleared its threshold */
    float energy;           /* 0..1 smoothed loudness */
    unsigned onset_count;   /* beats counted since the last pause (expiry), for the bar phase */
    double anchor_ms;       /* beat clock anchor: time of the last on-beat onset */
} WaveBeat;

void wave_beat_init(WaveBeat *b);
/* env: one spectrum envelope (0..1 per band); window_ms: audio duration of this window.
 * Returns 1 when this window is an onset. */
int wave_beat_push(WaveBeat *b, const float env[WAVE_SPECTRUM_BANDS], float window_ms);
/* Advances time with no audio (capture idle), so a stale tempo still expires. */
void wave_beat_idle(WaveBeat *b, float ms);
/* Beats per minute (60..200), or 0 when unknown / no onset for over 4 s. */
unsigned wave_beat_bpm(const WaveBeat *b);
float wave_beat_energy(const WaveBeat *b);
float wave_beat_strength(const WaveBeat *b);
/* Beat-in-bar 0..3 from a beat clock running at the estimated tempo and re-anchored on
 * each onset, so a missed kick does not stall it. Counted since the last pause (not aligned
 * to the musical downbeat); 0 while bpm is unknown. */
unsigned wave_beat_phase(const WaveBeat *b);
/* 1 when bpm is known and the recent intervals agree within 12% of their median. */
int wave_beat_stable(const WaveBeat *b);

#ifdef __cplusplus
}
#endif

#endif
