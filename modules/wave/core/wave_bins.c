// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "wave_bins.h"

#include <math.h>

/* C99 has no standard PI macro (M_PI is POSIX/BSD, not available on MSVC
 * without _USE_MATH_DEFINES); define our own so this core stays portable. */
#define WAVE_PI 3.14159265358979323846

/* Sample rates above this are rejected the same way as too-low ones; nothing
 * plausible for audio capture exceeds it and it keeps the biquad math sane. */
#define WAVE_MAX_SAMPLE_RATE 384000.0

/* RBJ cookbook biquad, Q = 1/sqrt(2) (2nd-order Butterworth response). */
static void biquad_set(WaveBiquad *q, int highpass, double fc, double fs)
{
    const double Q = 0.70710678;
    double w0 = 2.0 * WAVE_PI * fc / fs;
    double alpha = sin(w0) / (2.0 * Q);
    double c = cos(w0);
    double b0, b1, b2, a0, a1, a2;

    if (highpass) {
        b0 = (1.0 + c) / 2.0;
        b1 = -(1.0 + c);
        b2 = (1.0 + c) / 2.0;
    } else {
        b0 = (1.0 - c) / 2.0;
        b1 = 1.0 - c;
        b2 = (1.0 - c) / 2.0;
    }
    a0 = 1.0 + alpha;
    a1 = -2.0 * c;
    a2 = 1.0 - alpha;

    q->b0 = (float)(b0 / a0);
    q->b1 = (float)(b1 / a0);
    q->b2 = (float)(b2 / a0);
    q->a1 = (float)(a1 / a0);
    q->a2 = (float)(a2 / a0);
    q->z1 = 0.0f;
    q->z2 = 0.0f;
}

/* Transposed direct form II. */
static float biquad_run(WaveBiquad *q, float x)
{
    /* Guard against a huge-but-finite input (already past the isfinite() check
     * upstream) ever driving the filter state toward inf/NaN. */
    if (x > 8.0f)
        x = 8.0f;
    else if (x < -8.0f)
        x = -8.0f;

    float y = q->b0 * x + q->z1;
    q->z1 = q->b1 * x - q->a1 * y + q->z2;
    q->z2 = q->b2 * x - q->a2 * y;
    if (fabsf(q->z1) < 1e-20f)
        q->z1 = 0.0f;
    if (fabsf(q->z2) < 1e-20f)
        q->z2 = 0.0f;
    return y;
}

/* Zeroes the per-bin accumulators only; the crossover filter state survives. */
static void bin_clear(WaveReducer *r)
{
    r->filled = 0;
    r->min = 0.0f;
    r->max = 0.0f;
    r->sum_sq = 0.0;
    r->sum_low = 0.0;
    r->sum_mid = 0.0;
    r->sum_high = 0.0;
}

void wave_reducer_init(WaveReducer *r, unsigned hop_frames, double sample_rate)
{
    if (hop_frames < 1)
        hop_frames = 1;
    if (hop_frames > WAVE_MAX_HOP)
        hop_frames = WAVE_MAX_HOP;
    r->hop = hop_frames;

    if (!(sample_rate >= 16000.0) || sample_rate > WAVE_MAX_SAMPLE_RATE || !isfinite(sample_rate))
        sample_rate = 48000.0;

    biquad_set(&r->low_lp, 0, WAVE_LOW_MID_HZ, sample_rate);
    biquad_set(&r->mid_hp, 1, WAVE_LOW_MID_HZ, sample_rate);
    biquad_set(&r->mid_lp, 0, WAVE_MID_HIGH_HZ, sample_rate);
    biquad_set(&r->high_hp, 1, WAVE_MID_HIGH_HZ, sample_rate);

    wave_reducer_reset(r);
}

void wave_reducer_reset(WaveReducer *r)
{
    bin_clear(r);
    r->low_lp.z1 = 0.0f;
    r->low_lp.z2 = 0.0f;
    r->mid_hp.z1 = 0.0f;
    r->mid_hp.z2 = 0.0f;
    r->mid_lp.z1 = 0.0f;
    r->mid_lp.z2 = 0.0f;
    r->high_hp.z1 = 0.0f;
    r->high_hp.z2 = 0.0f;
}

size_t wave_reducer_push(WaveReducer *r, const float *samples, size_t frames, unsigned channels,
                         WaveBin *out, size_t out_cap)
{
    size_t written = 0;
    size_t f;
    unsigned c;

    if (channels < 1 || !samples)
        return 0;
    for (f = 0; f < frames; f++) {
        float v = 0.0f;
        float lo, mi, hi;
        for (c = 0; c < channels; c++)
            v += samples[f * channels + c];
        v /= (float)channels;
        /* Hardware glitches must not poison a bin. */
        if (!isfinite(v))
            v = 0.0f;
        if (r->filled == 0 || v < r->min)
            r->min = v;
        if (r->filled == 0 || v > r->max)
            r->max = v;
        r->sum_sq += (double)v * (double)v;

        lo = biquad_run(&r->low_lp, v);
        mi = biquad_run(&r->mid_lp, biquad_run(&r->mid_hp, v));
        hi = biquad_run(&r->high_hp, v);
        r->sum_low += (double)lo * (double)lo;
        r->sum_mid += (double)mi * (double)mi;
        r->sum_high += (double)hi * (double)hi;

        if (++r->filled == r->hop) {
            if (written < out_cap) {
                out[written].min = r->min;
                out[written].max = r->max;
                out[written].rms = (float)sqrt(r->sum_sq / (double)r->hop);
                out[written].low = (float)sqrt(r->sum_low / (double)r->hop);
                out[written].mid = (float)sqrt(r->sum_mid / (double)r->hop);
                out[written].high = (float)sqrt(r->sum_high / (double)r->hop);
                written++;
            }
            bin_clear(r);
        }
    }
    return written;
}
