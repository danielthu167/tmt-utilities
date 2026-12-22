// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "wave_hud.h"
#include "wave_level.h"
#include "test_util.h"

int main(void)
{
    char text[32];
    int x = -1, y = -1;
    WaveHudRect work[2] = { { 0, 0, 1920, 1040 }, { 1920, 0, 2560, 1400 } };

    /* 1. LED segments: floor -> none, 0 dBFS -> all level segments, monotonic in between */
    CHECK(wave_hud_segments_for_db(WAVE_LEVEL_FLOOR_DB) == 0);
    CHECK(wave_hud_segments_for_db(-200.0f) == 0);
    CHECK(wave_hud_segments_for_db(0.0f) == WAVE_HUD_SEGMENTS - 1);
    CHECK(wave_hud_segments_for_db(6.0f) == WAVE_HUD_SEGMENTS - 1);
    CHECK(wave_hud_segments_for_db(-30.0f) >= 14 && wave_hud_segments_for_db(-30.0f) <= 15);
    for (int db = -60; db < 0; db++)
        CHECK(wave_hud_segments_for_db((float)db) <= wave_hud_segments_for_db((float)db + 1.0f));
    CHECK_NEAR(wave_hud_db_for_segment(WAVE_HUD_SEGMENTS - 2), 0.0, 0.001);
    CHECK(wave_hud_db_for_segment(0) < wave_hud_db_for_segment(1));
    CHECK(wave_hud_db_for_segment(0) > WAVE_LEVEL_FLOOR_DB);

    /* 2. sample rate text */
    wave_hud_format_rate(48000.0, text, sizeof text);
    CHECK_STR(text, "48 kHz");
    wave_hud_format_rate(44100.0, text, sizeof text);
    CHECK_STR(text, "44.1 kHz");
    wave_hud_format_rate(96000.0, text, sizeof text);
    CHECK_STR(text, "96 kHz");
    text[0] = 'x';
    CHECK(wave_hud_format_rate(0.0, text, sizeof text) == 0);
    CHECK_STR(text, "");

    /* 3. mini meter placement: default is the first work area's top-right corner */
    CHECK(wave_hud_place_meter(0, 0, 0, 60, 40, work, 2, 20, &x, &y) == 1);
    CHECK(x == 1920 - 60 - 20);
    CHECK(y == 20);
    /* a remembered spot inside a work area is kept as it is */
    CHECK(wave_hud_place_meter(1, 2000, 300, 60, 40, work, 2, 20, &x, &y) == 1);
    CHECK(x == 2000 && y == 300);
    /* partly outside: moved back inside the work area it overlaps most */
    CHECK(wave_hud_place_meter(1, -30, 1030, 60, 40, work, 2, 20, &x, &y) == 1);
    CHECK(x == 0 && y == 1000);
    CHECK(wave_hud_place_meter(1, 4470, -10, 60, 40, work, 2, 20, &x, &y) == 1);
    CHECK(x == 4480 - 60 && y == 0);
    /* on no work area any more (display unplugged): back to the default corner */
    CHECK(wave_hud_place_meter(1, 9000, 9000, 60, 40, work, 1, 20, &x, &y) == 1);
    CHECK(x == 1840 && y == 20);
    /* no work area: outputs untouched */
    x = 7;
    y = 8;
    CHECK(wave_hud_place_meter(1, 10, 10, 60, 40, work, 0, 20, &x, &y) == 0);
    CHECK(wave_hud_place_meter(1, 10, 10, 60, 40, NULL, 2, 20, &x, &y) == 0);
    CHECK(x == 7 && y == 8);
    return TEST_RESULT();
}
