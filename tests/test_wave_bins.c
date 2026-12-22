// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "wave_bins.h"
#include "test_util.h"

#include <math.h>

/* C99 has no standard PI macro (M_PI is POSIX/BSD, not guaranteed elsewhere);
 * define our own so this test doesn't depend on a non-standard math.h. */
#define WAVE_PI 3.14159265358979323846

/* Pushes 1 s of a mono sine at 48 kHz, amplitude 0.5, hop 512, and averages
 * low/mid/high over the last 20 bins (lets the crossover settle). */
static void band_average(double freq_hz, float *avg_low, float *avg_mid, float *avg_high)
{
    static float buf[48000];
    enum { kHop = 512, kSettleBins = 20 };
    WaveReducer r;
    WaveBin out[kHop];
    size_t i, bins, settled = 0;
    double sum_low = 0.0, sum_mid = 0.0, sum_high = 0.0;

    for (i = 0; i < 48000; i++)
        buf[i] = 0.5f * (float)sin(2.0 * WAVE_PI * freq_hz * (double)i / 48000.0);

    wave_reducer_init(&r, kHop, 48000.0);
    bins = wave_reducer_push(&r, buf, 48000, 1, out, kHop);
    for (i = 0; i < bins; i++) {
        if (i >= bins - kSettleBins) {
            sum_low += out[i].low;
            sum_mid += out[i].mid;
            sum_high += out[i].high;
            settled++;
        }
    }
    *avg_low = (float)(sum_low / (double)settled);
    *avg_mid = (float)(sum_mid / (double)settled);
    *avg_high = (float)(sum_high / (double)settled);
}

int main(void)
{
    WaveReducer r;
    WaveBin out[4];
    float stereo[8] = { 0.5f, 0.5f, -1.0f, 0.0f, 0.2f, 0.2f, 0.0f, 0.0f }; /* 4 frames */
    float low, mid, high;

    wave_reducer_init(&r, 4, 48000.0);
    CHECK(wave_reducer_push(&r, stereo, 2, 2, out, 4) == 0);   /* half a hop */
    CHECK(wave_reducer_push(&r, stereo + 4, 2, 2, out, 4) == 1);
    CHECK_NEAR(out[0].min, -0.5, 1e-6);   /* mono = (-1 + 0) / 2 */
    CHECK_NEAR(out[0].max, 0.5, 1e-6);
    /* rms of 0.5, -0.5, 0.2, 0 */
    CHECK_NEAR(out[0].rms, 0.3674235, 1e-5);

    /* several hops in one push, overflow dropped */
    float mono[10] = { 1, 1, 1, 1, 1, 1, 1, 1, 1, 1 };
    wave_reducer_init(&r, 2, 48000.0);
    CHECK(wave_reducer_push(&r, mono, 10, 1, out, 3) == 3);
    CHECK(wave_reducer_push(&r, mono, 0, 1, out, 3) == 0);

    /* reset drops the partial hop */
    wave_reducer_init(&r, 4, 48000.0);
    CHECK(wave_reducer_push(&r, mono, 3, 1, out, 4) == 0);
    wave_reducer_reset(&r);
    CHECK(wave_reducer_push(&r, mono, 3, 1, out, 4) == 0);
    CHECK(wave_reducer_push(&r, mono, 1, 1, out, 4) == 1);

    /* hop 0 is clamped to 1 */
    wave_reducer_init(&r, 0, 48000.0);
    CHECK(wave_reducer_push(&r, mono, 2, 1, out, 4) == 2);

    /* channels 0 returns 0 */
    wave_reducer_init(&r, 2, 48000.0);
    CHECK(wave_reducer_push(&r, mono, 2, 0, out, 4) == 0);

    /* NULL samples returns 0 */
    wave_reducer_init(&r, 2, 48000.0);
    CHECK(wave_reducer_push(&r, NULL, 2, 1, out, 4) == 0);

    /* NaN in input must not poison the bin */
    float nan_input[2] = { NAN, 0.5f };
    wave_reducer_init(&r, 2, 48000.0);
    CHECK(wave_reducer_push(&r, nan_input, 2, 1, out, 4) == 1);
    CHECK_NEAR(out[0].min, 0.0f, 1e-6);
    CHECK_NEAR(out[0].max, 0.5f, 1e-6);

    /* 3-band crossover: a 60 Hz tone lands in the low band. */
    band_average(60.0, &low, &mid, &high);
    CHECK(low >= 4.0f * mid);
    CHECK(low >= 4.0f * high);

    /* a 1 kHz tone lands in the mid band. */
    band_average(1000.0, &low, &mid, &high);
    CHECK(mid >= 4.0f * low);
    CHECK(mid >= 4.0f * high);

    /* a 10 kHz tone lands in the high band. */
    band_average(10000.0, &low, &mid, &high);
    CHECK(high >= 4.0f * low);
    CHECK(high >= 4.0f * mid);

    /* wave_reducer_reset clears the crossover filter state, not just the bin
     * accumulators. Without the reset the LP250 tail from the 60 Hz run above
     * is still ~7e-6 after 512 zero samples (pole radius ~0.977), so this
     * catches a missing reset -- do not shrink the zero push. */
    {
        static float tone[512];
        static float zeros[512];
        WaveReducer rr;
        WaveBin rout[1];
        size_t i, n;

        for (i = 0; i < 512; i++) {
            tone[i] = 0.5f * (float)sin(2.0 * WAVE_PI * 60.0 * (double)i / 48000.0);
            zeros[i] = 0.0f;
        }
        wave_reducer_init(&rr, 512, 48000.0);
        n = wave_reducer_push(&rr, tone, 512, 1, rout, 1);
        CHECK(n == 1);

        wave_reducer_reset(&rr);
        n = wave_reducer_push(&rr, zeros, 512, 1, rout, 1);
        CHECK(n == 1);
        CHECK(rout[0].low == 0.0f && rout[0].mid == 0.0f && rout[0].high == 0.0f);
    }

    /* fallback: an unusable sample rate (0.0) still yields a plausible 1 kHz mid band. */
    {
        static float tone[48000];
        WaveReducer fr;
        WaveBin fout[512];
        size_t i, bins, settled = 0;
        double sum_low = 0.0, sum_mid = 0.0, sum_high = 0.0;
        float flow, fmid, fhigh;

        for (i = 0; i < 48000; i++)
            tone[i] = 0.5f * (float)sin(2.0 * WAVE_PI * 1000.0 * (double)i / 48000.0);
        wave_reducer_init(&fr, 512, 0.0);
        bins = wave_reducer_push(&fr, tone, 48000, 1, fout, 512);
        for (i = 0; i < bins; i++) {
            if (i >= bins - 20) {
                sum_low += fout[i].low;
                sum_mid += fout[i].mid;
                sum_high += fout[i].high;
                settled++;
            }
        }
        flow = (float)(sum_low / (double)settled);
        fmid = (float)(sum_mid / (double)settled);
        fhigh = (float)(sum_high / (double)settled);
        CHECK(fmid >= 4.0f * flow);
        CHECK(fmid >= 4.0f * fhigh);
    }

    return TEST_RESULT();
}
