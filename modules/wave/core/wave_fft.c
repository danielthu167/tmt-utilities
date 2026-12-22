// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "wave_fft.h"

#include <math.h>
#include <string.h>

/* C99 has no standard PI macro (M_PI is POSIX/BSD, not available on MSVC
 * without _USE_MATH_DEFINES); define our own so this core stays portable.
 * Same name/value as wave_bins.c's own WAVE_PI (each .c file keeps its own
 * copy rather than sharing a header define). */
#define WAVE_PI 3.14159265358979323846

/* Sample rates above this are rejected the same way as too-low ones; same
 * rule as wave_reducer_init in wave_bins.c. */
#define WAVE_MAX_SAMPLE_RATE 384000.0
#define HANN_GAIN_DB 6.02f          /* Hann coherent gain is 0.5 */
#define TILT_DB_PER_OCTAVE 1.5f     /* partial pink compensation, 0 dB at 1 kHz (full 3 dB lifts treble hiss) */
#define PEAK_CURVE 1.3f             /* level^curve: sinks quiet parts, keeps peaks */
#define ATTACK 0.5f                 /* fraction of a rise applied per window (~21 ms) */
#define REF_RISE 0.12f              /* auto-gain reference follows a louder frame gradually, not per window */
#define REF_JUMP_DB 12.0f           /* ...but never lags a louder frame by more than this */

static float g_cos[WAVE_FFT_SIZE / 2];
static float g_sin[WAVE_FFT_SIZE / 2];
static unsigned g_bitrev[WAVE_FFT_SIZE];
static float g_hann[WAVE_FFT_SIZE];
static int g_ready;

static float g_re[WAVE_FFT_SIZE];
static float g_im[WAVE_FFT_SIZE];

void wave_fft_init(void)
{
    unsigned i, j, k, bits;
    if (g_ready)
        return;
    for (bits = 0; (1u << bits) < WAVE_FFT_SIZE; bits++) {}
    for (i = 0; i < WAVE_FFT_SIZE; i++) {
        unsigned rev = 0;
        for (j = 0; j < bits; j++)
            if (i & (1u << j))
                rev |= 1u << (bits - 1 - j);
        g_bitrev[i] = rev;
    }
    for (k = 0; k < WAVE_FFT_SIZE / 2; k++) {
        double angle = -2.0 * WAVE_PI * (double)k / (double)WAVE_FFT_SIZE;
        g_cos[k] = (float)cos(angle);
        g_sin[k] = (float)sin(angle);
    }
    for (i = 0; i < WAVE_FFT_SIZE; i++)
        g_hann[i] = 0.5f - 0.5f * (float)cos(2.0 * WAVE_PI * (double)i / (double)(WAVE_FFT_SIZE - 1));
    g_ready = 1;
}

/* In-place iterative radix-2 Cooley-Tukey FFT (decimation in time). */
static void fft(float *re, float *im)
{
    unsigned i, bits, stage;

    for (i = 0; i < WAVE_FFT_SIZE; i++) {
        unsigned r = g_bitrev[i];
        if (i < r) {
            float t;
            t = re[i]; re[i] = re[r]; re[r] = t;
            t = im[i]; im[i] = im[r]; im[r] = t;
        }
    }

    for (bits = 0; (1u << bits) < WAVE_FFT_SIZE; bits++) {}

    for (stage = 1; stage <= bits; stage++) {
        unsigned len = 1u << stage;
        unsigned half = len / 2;
        unsigned twiddle_stride = WAVE_FFT_SIZE / len;
        unsigned start;
        for (start = 0; start < WAVE_FFT_SIZE; start += len) {
            unsigned j;
            for (j = 0; j < half; j++) {
                unsigned idx = start + j;
                unsigned pair = idx + half;
                unsigned twiddle_idx = j * twiddle_stride;
                float tw_re = g_cos[twiddle_idx];
                float tw_im = g_sin[twiddle_idx];
                float or_ = re[pair] * tw_re - im[pair] * tw_im;
                float oi_ = re[pair] * tw_im + im[pair] * tw_re;
                re[pair] = re[idx] - or_;
                im[pair] = im[idx] - oi_;
                re[idx] = re[idx] + or_;
                im[idx] = im[idx] + oi_;
            }
        }
    }
}

void wave_spectrum_init(WaveSpectrum *s)
{
    memset(s, 0, sizeof *s);
    s->ref_db = WAVE_SPECTRUM_REF_MIN_DB;
}

void wave_spectrum_tick(WaveSpectrum *s, const float *samples, double sample_rate, unsigned elapsed_ms)
{
    unsigned i, b;
    float mags[WAVE_FFT_SIZE / 2 + 1];
    float band_db[WAVE_SPECTRUM_BANDS];
    float frame_max_db = WAVE_SPECTRUM_FLOOR_DB, bottom_db;

    wave_fft_init();

    for (i = 0; i < WAVE_FFT_SIZE; i++) {
        g_re[i] = samples[i] * g_hann[i];
        g_im[i] = 0.0f;
    }

    fft(g_re, g_im);

    for (i = 0; i <= WAVE_FFT_SIZE / 2; i++) {
        float re = g_re[i];
        float im = g_im[i];
        mags[i] = sqrtf(re * re + im * im) / (float)(WAVE_FFT_SIZE / 2);
    }

    if (!(sample_rate >= 16000.0) || sample_rate > WAVE_MAX_SAMPLE_RATE || !isfinite(sample_rate))
        sample_rate = 48000.0;

    for (b = 0; b < WAVE_SPECTRUM_BANDS; b++) {
        double f_lo = 40.0 * pow(400.0, (double)b / (double)WAVE_SPECTRUM_BANDS);
        double f_hi = 40.0 * pow(400.0, (double)(b + 1) / (double)WAVE_SPECTRUM_BANDS);
        long bin_lo = lround(f_lo * (double)WAVE_FFT_SIZE / sample_rate);
        long bin_hi = lround(f_hi * (double)WAVE_FFT_SIZE / sample_rate);
        unsigned lo, hi, k;
        float magnitude, db;

        if (bin_lo < 0)
            bin_lo = 0;
        if (bin_hi < 0)
            bin_hi = 0;
        if (bin_lo > (long)(WAVE_FFT_SIZE / 2))
            bin_lo = (long)(WAVE_FFT_SIZE / 2);
        if (bin_hi > (long)(WAVE_FFT_SIZE / 2))
            bin_hi = (long)(WAVE_FFT_SIZE / 2);
        lo = (unsigned)bin_lo;
        hi = (unsigned)bin_hi;
        if (hi < lo)
            hi = lo;

        magnitude = mags[lo];
        for (k = lo; k <= hi; k++)
            if (mags[k] > magnitude)
                magnitude = mags[k];

        if (magnitude <= 0.0f) {
            db = WAVE_SPECTRUM_FLOOR_DB;
        } else {
            /* +6 dB undoes the Hann window's coherent gain; +3 dB/octave around 1 kHz undoes
             * music's natural pink tilt, so treble is not always dwarfed by bass. */
            double fc = sqrt(f_lo * f_hi);
            db = 20.0f * log10f(magnitude) + HANN_GAIN_DB + TILT_DB_PER_OCTAVE * (float)log2(fc / 1000.0);
        }
        if (db < WAVE_SPECTRUM_FLOOR_DB)
            db = WAVE_SPECTRUM_FLOOR_DB;
        band_db[b] = db;
        if (db > frame_max_db)
            frame_max_db = db;
    }

    /* Auto gain: the reference jumps up to the loudest band and relaxes slowly, so loud and
     * quiet tracks both use the full height; it never falls below REF_MIN (noise stays low). */
    if (frame_max_db > s->ref_db + REF_JUMP_DB)
        s->ref_db = frame_max_db - REF_JUMP_DB;   /* music just started: catch up at once, no over-gained burst */
    if (frame_max_db > s->ref_db)
        s->ref_db += (frame_max_db - s->ref_db) * REF_RISE;
    else
        s->ref_db -= WAVE_SPECTRUM_REF_FALL_DB_PER_MS * (float)elapsed_ms;
    if (s->ref_db < WAVE_SPECTRUM_REF_MIN_DB)
        s->ref_db = WAVE_SPECTRUM_REF_MIN_DB;
    bottom_db = s->ref_db - WAVE_SPECTRUM_RANGE_DB;

    for (b = 0; b < WAVE_SPECTRUM_BANDS; b++) {
        /* Light smoothing across neighbouring bands: a ridge instead of jagged spikes. */
        float left = band_db[b > 0 ? b - 1 : b];
        float right = band_db[b + 1 < WAVE_SPECTRUM_BANDS ? b + 1 : b];
        float db = band_db[b] <= WAVE_SPECTRUM_FLOOR_DB ? WAVE_SPECTRUM_FLOOR_DB
                                                        : 0.15f * left + 0.7f * band_db[b] + 0.15f * right;
        float level = (db - bottom_db) / WAVE_SPECTRUM_RANGE_DB;
        float env = s->envelope[b], fallen;
        if (level <= 0.0f || band_db[b] <= WAVE_SPECTRUM_FLOOR_DB)
            level = 0.0f;   /* at or under the absolute floor: nothing, whatever the gain */
        else if (level >= 1.0f)
            level = 1.0f;
        else
            level = powf(level, PEAK_CURVE);   /* quiet parts sink, peaks stand out */

        if (level > env) {
            env += (level - env) * ATTACK;   /* light smoothing on the way up */
        } else {
            fallen = env - WAVE_SPECTRUM_DECAY_PER_MS * (float)elapsed_ms;
            env = level > fallen ? level : fallen;
        }
        s->envelope[b] = env < 0.0f ? 0.0f : env;
    }
}

void wave_spectrum_heights(const WaveSpectrum *s, unsigned max_height, unsigned char out[WAVE_SPECTRUM_BANDS])
{
    unsigned i;
    if (max_height > 255)
        max_height = 255;
    for (i = 0; i < WAVE_SPECTRUM_BANDS; i++) {
        unsigned h = 1 + (unsigned)lroundf(s->envelope[i] * (float)(max_height - 1));
        if (h < 1)
            h = 1;
        if (h > max_height)
            h = max_height;
        out[i] = (unsigned char)h;
    }
}
