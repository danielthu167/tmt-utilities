// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "wave_fft.h"
#include "test_util.h"

#include <math.h>
#include <stdlib.h>

#define WAVE_PI 3.14159265358979323846
#define SAMPLE_RATE 48000.0

static float g_samples[WAVE_FFT_SIZE];

static void gen_tone(double freq, float amplitude)
{
    unsigned i;
    for (i = 0; i < WAVE_FFT_SIZE; i++)
        g_samples[i] = amplitude * (float)sin(2.0 * WAVE_PI * freq * (double)i / SAMPLE_RATE);
}

/* Returns the band index whose [f_lo, f_hi) range contains freq, matching the
 * formula in wave_fft.c. */
static unsigned band_for_freq(double freq)
{
    unsigned b;
    for (b = 0; b < WAVE_SPECTRUM_BANDS; b++) {
        double f_lo = 40.0 * pow(400.0, (double)b / (double)WAVE_SPECTRUM_BANDS);
        double f_hi = 40.0 * pow(400.0, (double)(b + 1) / (double)WAVE_SPECTRUM_BANDS);
        if (freq >= f_lo && freq < f_hi)
            return b;
    }
    return WAVE_SPECTRUM_BANDS - 1;
}

static unsigned tallest_band(const unsigned char h[WAVE_SPECTRUM_BANDS])
{
    unsigned b, best = 0;
    for (b = 1; b < WAVE_SPECTRUM_BANDS; b++)
        if (h[b] > h[best])
            best = b;
    return best;
}

static void check_tone_dominant(double freq)
{
    WaveSpectrum s;
    unsigned char h[WAVE_SPECTRUM_BANDS];
    unsigned expected, tallest, low_band;

    unsigned w;
    gen_tone(freq, 0.8f);
    wave_spectrum_init(&s);
    for (w = 0; w < 10; w++)   /* ~200 ms of real-time windows */
        wave_spectrum_tick(&s, g_samples, SAMPLE_RATE, 21);
    wave_spectrum_heights(&s, 40, h);

    expected = band_for_freq(freq);
    tallest = tallest_band(h);
    CHECK(h[expected] + 1 >= h[tallest]);

    /* a band far away (~40-60 Hz) is clearly lower */
    low_band = band_for_freq(50.0);
    if (low_band != expected)
        CHECK(h[expected] >= h[low_band] + 10);
}

int main(void)
{
    WaveSpectrum s;
    unsigned char h[WAVE_SPECTRUM_BANDS];
    unsigned i;

    /* single-tone: 1000 Hz */
    check_tone_dominant(1000.0);

    /* low and high ends of the range */
    check_tone_dominant(200.0);
    check_tone_dominant(8000.0);

    /* silence: all bands at height 1 */
    for (i = 0; i < WAVE_FFT_SIZE; i++)
        g_samples[i] = 0.0f;
    wave_spectrum_init(&s);
    wave_spectrum_tick(&s, g_samples, SAMPLE_RATE, 1000);
    wave_spectrum_heights(&s, 40, h);
    for (i = 0; i < WAVE_SPECTRUM_BANDS; i++)
        CHECK(h[i] == 1);

    /* decay: one loud 1000 Hz tick, then one silent tick with elapsed_ms = 40 */
    {
        unsigned band = band_for_freq(1000.0);
        unsigned char loud_h, decayed_h;

        gen_tone(1000.0, 0.8f);
        wave_spectrum_init(&s);
        wave_spectrum_tick(&s, g_samples, SAMPLE_RATE, 1000);
        wave_spectrum_heights(&s, 40, h);
        loud_h = h[band];

        for (i = 0; i < WAVE_FFT_SIZE; i++)
            g_samples[i] = 0.0f;
        wave_spectrum_tick(&s, g_samples, SAMPLE_RATE, 40);
        wave_spectrum_heights(&s, 40, h);
        decayed_h = h[band];

        CHECK(decayed_h < loud_h);
        CHECK(decayed_h > 1);
    }

    /* auto gain: the same tone 30 dB quieter settles to (nearly) the same height */
    {
        unsigned band = band_for_freq(1000.0);
        unsigned char loud_h, quiet_h;

        wave_spectrum_init(&s);
        gen_tone(1000.0, 0.8f);
        for (i = 0; i < 50; i++)
            wave_spectrum_tick(&s, g_samples, SAMPLE_RATE, 21);
        wave_spectrum_heights(&s, 100, h);
        loud_h = h[band];

        wave_spectrum_init(&s);
        gen_tone(1000.0, 0.8f * 0.0316f);   /* -30 dB */
        for (i = 0; i < 50; i++)
            wave_spectrum_tick(&s, g_samples, SAMPLE_RATE, 21);
        wave_spectrum_heights(&s, 100, h);
        quiet_h = h[band];

        CHECK(loud_h >= 80);   /* band smoothing keeps a lone pure tone a little under full height */
        CHECK(quiet_h + 5 >= loud_h);
    }

    /* contrast: a beat pulse stands clearly above the valley ~200 ms later */
    {
        unsigned band = band_for_freq(100.0);
        unsigned char peak_h = 0, valley_h = 255;
        unsigned w;

        wave_spectrum_init(&s);
        for (w = 0; w < 120; w++) {   /* ~2.5 s of 21 ms windows; a ~64 ms kick every 24 windows (~500 ms) */
            if (w % 24 < 3)
                gen_tone(100.0, 0.8f);
            else
                for (i = 0; i < WAVE_FFT_SIZE; i++)
                    g_samples[i] = 0.0f;
            wave_spectrum_tick(&s, g_samples, SAMPLE_RATE, 21);
            wave_spectrum_heights(&s, 100, h);
            if (w >= 96 && w % 24 == 2 && h[band] > peak_h)
                peak_h = h[band];
            if (w >= 96 && w % 24 == 14 && h[band] < valley_h)
                valley_h = h[band];
        }
        CHECK(peak_h >= 70);
        CHECK(valley_h + 35 <= peak_h);

        /* smoothness: a steady tone does not flicker window to window once settled */
        {
            unsigned char prev_h, max_step = 0;
            wave_spectrum_init(&s);
            gen_tone(1000.0, 0.5f);
            for (w = 0; w < 60; w++)
                wave_spectrum_tick(&s, g_samples, SAMPLE_RATE, 21);
            wave_spectrum_heights(&s, 100, h);
            prev_h = h[band_for_freq(1000.0)];
            for (w = 0; w < 20; w++) {
                unsigned char cur;
                wave_spectrum_tick(&s, g_samples, SAMPLE_RATE, 21);
                wave_spectrum_heights(&s, 100, h);
                cur = h[band_for_freq(1000.0)];
                if ((unsigned char)abs((int)cur - (int)prev_h) > max_step)
                    max_step = (unsigned char)abs((int)cur - (int)prev_h);
                prev_h = cur;
            }
            CHECK(max_step <= 3);
        }
    }

    /* noise floor: a very faint signal alone never fills the screen */
    {
        unsigned b;
        unsigned char tallest_h = 0;
        wave_spectrum_init(&s);
        gen_tone(1000.0, 0.0001f);   /* -80 dBFS */
        for (i = 0; i < 50; i++)
            wave_spectrum_tick(&s, g_samples, SAMPLE_RATE, 21);
        wave_spectrum_heights(&s, 100, h);
        for (b = 0; b < WAVE_SPECTRUM_BANDS; b++)
            if (h[b] > tallest_h)
                tallest_h = h[b];
        CHECK(tallest_h <= 10);
    }

    return TEST_RESULT();
}
