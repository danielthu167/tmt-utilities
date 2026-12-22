// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/*
 * Audio reduction for Wave. Neutral C99: no OS headers, no allocation.
 * Interleaved float frames are mixed to mono and reduced to one bin per hop.
 * Safe to call on a real-time audio thread.
 * A 2nd-order Butterworth band split (not phase-matched; bands are down ~3 dB
 * at each crossover) splits the mono mix into low/mid/high.
 */
#ifndef TMT_WAVE_BINS_H
#define TMT_WAVE_BINS_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define WAVE_MAX_HOP 4096u

typedef struct {
    float min;
    float max;
    float rms;
    float low;    /* RMS of the < WAVE_LOW_MID_HZ band over the hop */
    float mid;    /* RMS of the WAVE_LOW_MID_HZ - WAVE_MID_HIGH_HZ band */
    float high;   /* RMS of the > WAVE_MID_HIGH_HZ band */
} WaveBin;

typedef struct {
    float b0, b1, b2, a1, a2;   /* normalised by a0 */
    float z1, z2;               /* transposed direct form II state */
} WaveBiquad;

#define WAVE_LOW_MID_HZ 250.0
#define WAVE_MID_HIGH_HZ 4000.0

typedef struct {
    unsigned hop;      /* frames per bin, 1..WAVE_MAX_HOP */
    unsigned filled;   /* frames in the current bin */
    float min;
    float max;
    double sum_sq;
    double sum_low, sum_mid, sum_high;
    WaveBiquad low_lp, mid_hp, mid_lp, high_hp;
} WaveReducer;

/* sample_rate < 16000, > 384000, or non-finite falls back to 48000. */
void wave_reducer_init(WaveReducer *r, unsigned hop_frames, double sample_rate);
/* Drops the partial bin and clears the filter state (e.g. after the capture device changed). */
void wave_reducer_reset(WaveReducer *r);
/* Returns bins written to out; completed bins beyond out_cap are dropped. */
size_t wave_reducer_push(WaveReducer *r, const float *samples, size_t frames, unsigned channels,
                         WaveBin *out, size_t out_cap);

#ifdef __cplusplus
}
#endif

#endif
