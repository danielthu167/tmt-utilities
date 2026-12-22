// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "wave_meter.h"
#include "test_util.h"

int main(void)
{
    WaveMeter m;
    unsigned char h[WAVE_BANDS];
    /* min, max, rms, low, mid, high */
    WaveBin loud = { -1.0f, 1.0f, 0.7f, 0.7f, 0.07f, 0.007f };
    WaveBin quiet = { -0.0001f, 0.0001f, 0.0f, 0.0f, 0.0f, 0.0f };
    int i;

    wave_meter_init(&m);
    CHECK(wave_meter_is_silent(&m));
    wave_meter_heights(&m, 18, h);
    for (i = 0; i < WAVE_BANDS; i++)
        CHECK(h[i] == 1);

    /* loud: low at full scale (0 dB), mid at -20 dB, high at -40 dB */
    wave_meter_tick(&m, &loud, 1, 40);
    CHECK(!wave_meter_is_silent(&m));
    wave_meter_heights(&m, 18, h);
    CHECK(h[WAVE_BAND_LOW] == 18);
    CHECK(h[WAVE_BAND_MID] >= 11 && h[WAVE_BAND_MID] <= 13);
    CHECK(h[WAVE_BAND_HIGH] >= 5 && h[WAVE_BAND_HIGH] <= 7);

    /* quiet: low envelope decays but stays above the floor */
    wave_meter_tick(&m, &quiet, 1, 40);
    wave_meter_heights(&m, 18, h);
    CHECK(h[WAVE_BAND_LOW] == 16);

    /* silence after 300 ms of peaks below -60 dB (silent_ms reset to 0 by the loud tick) */
    for (i = 0; i < 6; i++)
        wave_meter_tick(&m, &quiet, 1, 40);
    CHECK(!wave_meter_is_silent(&m));   /* 7 quiet ticks since reset = 280 ms */
    wave_meter_tick(&m, &quiet, 1, 40);
    CHECK(wave_meter_is_silent(&m));    /* 320 ms */
    CHECK(wave_meter_silent_ms(&m) == 320);
    wave_meter_heights(&m, 18, h);
    for (i = 0; i < WAVE_BANDS; i++)
        CHECK(h[i] == 1);

    /* no bins this tick counts as silence too; sound resets it */
    wave_meter_tick(&m, NULL, 0, 250);
    CHECK(wave_meter_silent_ms(&m) == 570);
    wave_meter_tick(&m, &loud, 1, 40);
    CHECK(!wave_meter_is_silent(&m));
    CHECK(wave_meter_silent_ms(&m) == 0);

    /* bands are independent: a tick with only mid energy makes mid rise while low and
     * high keep decaying from their prior state (not below the floor of 1). */
    {
        unsigned char prev_low, prev_mid, prev_high;
        WaveBin mid_only = { -0.01f, 0.01f, 0, 0, 0.5f, 0 };

        wave_meter_heights(&m, 18, h);
        prev_low = h[WAVE_BAND_LOW];
        prev_mid = h[WAVE_BAND_MID];
        prev_high = h[WAVE_BAND_HIGH];

        wave_meter_tick(&m, &mid_only, 1, 40);
        CHECK(!wave_meter_is_silent(&m));
        wave_meter_heights(&m, 18, h);
        CHECK(h[WAVE_BAND_MID] > prev_mid);
        CHECK(h[WAVE_BAND_LOW] < prev_low);
        CHECK(h[WAVE_BAND_HIGH] < prev_high);
        CHECK(h[WAVE_BAND_HIGH] >= 1);
    }

    /* long non-silent run with no per-band energy: overall peak keeps the meter out of
     * silence, but a band with nothing to feed its envelope must clamp at the floor of 1
     * and never go below it (or negative). */
    {
        WaveBin loud_no_bands = { -1.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f };
        int j;
        for (j = 0; j < 32; j++)
            wave_meter_tick(&m, &loud_no_bands, 1, 40);
        CHECK(!wave_meter_is_silent(&m));
        wave_meter_heights(&m, 18, h);
        for (i = 0; i < WAVE_BANDS; i++)
            CHECK(h[i] == 1);
    }

    return TEST_RESULT();
}
