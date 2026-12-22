// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "wave_level.h"
#include "test_util.h"

#define N 1024u

int main(void)
{
    WaveLevel l;
    float buf[N];
    char text[32];
    unsigned i;

    /* 1. fresh / silence: everything at the floor, no clip */
    wave_level_init(&l);
    CHECK_NEAR(wave_level_peak_db(&l), WAVE_LEVEL_FLOOR_DB, 0.001);
    CHECK_NEAR(wave_level_rms_db(&l), WAVE_LEVEL_FLOOR_DB, 0.001);
    CHECK(!wave_level_clipping(&l));
    memset(buf, 0, sizeof buf);
    wave_level_push(&l, buf, N);
    CHECK_NEAR(wave_level_peak_db(&l), WAVE_LEVEL_FLOOR_DB, 0.001);
    CHECK_NEAR(wave_level_hold_db(&l), WAVE_LEVEL_FLOOR_DB, 0.001);

    /* 2. sine at 0.9 amplitude: peak ~ -0.92 dB, RMS ~ -3.93 dB, not clipping */
    wave_level_init(&l);
    for (i = 0; i < N; i++)
        buf[i] = 0.9f * sinf(2.0f * 3.14159265f * (float)i * 16.0f / (float)N);
    wave_level_push(&l, buf, N);
    CHECK_NEAR(wave_level_peak_db(&l), -0.915, 0.05);
    CHECK_NEAR(wave_level_rms_db(&l), -3.925, 0.1);
    CHECK_NEAR(wave_level_hold_db(&l), -0.915, 0.05);
    CHECK(!wave_level_clipping(&l));

    /* 3. hold keeps the max for HOLD_MS, then decays at the set rate but never below the peak */
    for (i = 0; i < N; i++)
        buf[i] *= 0.1f;   /* -20 dB quieter */
    wave_level_push(&l, buf, N);
    CHECK_NEAR(wave_level_peak_db(&l), -20.915, 0.05);
    wave_level_tick(&l, 1400.0f);
    CHECK_NEAR(wave_level_hold_db(&l), -0.915, 0.05);
    wave_level_tick(&l, 600.0f);   /* 500 ms past the hold: -10 dB at 20 dB/s */
    CHECK_NEAR(wave_level_hold_db(&l), -10.915, 0.2);
    wave_level_tick(&l, 5000.0f);
    CHECK_NEAR(wave_level_hold_db(&l), -20.915, 0.05);

    /* 4. a full-scale sample clips for CLIP_HOLD_MS */
    wave_level_init(&l);
    memset(buf, 0, sizeof buf);
    buf[10] = -1.0f;
    wave_level_push(&l, buf, N);
    CHECK(wave_level_clipping(&l));
    CHECK_NEAR(wave_level_peak_db(&l), 0.0, 0.001);
    wave_level_tick(&l, 900.0f);
    CHECK(wave_level_clipping(&l));
    wave_level_tick(&l, 200.0f);
    CHECK(!wave_level_clipping(&l));

    /* 5. dB text is locale-neutral, one decimal, -inf at the floor */
    wave_level_format_db(-3.21f, text, sizeof text);
    CHECK_STR(text, "-3.2");
    wave_level_format_db(-14.0f, text, sizeof text);
    CHECK_STR(text, "-14.0");
    wave_level_format_db(0.0f, text, sizeof text);
    CHECK_STR(text, "0.0");
    wave_level_format_db(-80.0f, text, sizeof text);
    CHECK_STR(text, "-inf");
    wave_level_format_db(WAVE_LEVEL_FLOOR_DB, text, sizeof text);
    CHECK_STR(text, "-inf");

    /* 6. timecode HH:MM:SS */
    wave_format_timecode(0.0, text, sizeof text);
    CHECK_STR(text, "00:00:00");
    wave_format_timecode(192000.0, text, sizeof text);
    CHECK_STR(text, "00:03:12");
    wave_format_timecode(3723999.0, text, sizeof text);
    CHECK_STR(text, "01:02:03");
    wave_format_timecode(-5.0, text, sizeof text);
    CHECK_STR(text, "00:00:00");
    wave_format_timecode(360000000.0, text, sizeof text);
    CHECK_STR(text, "100:00:00");

    /* 7. tiny buffer never overflows */
    CHECK(wave_format_timecode(192000.0, text, 4) >= 0);
    CHECK(strlen(text) < 4);

    return TEST_RESULT();
}
