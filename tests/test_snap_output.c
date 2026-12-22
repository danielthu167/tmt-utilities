// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "snap_output.h"
#include "test_util.h"

static void check_plan(uint32_t w, uint32_t h, double scale, SnapOutputSize size,
                       uint32_t ew, uint32_t eh, double escale, int resample, int upscale)
{
    SnapOutputPlan p;
    CHECK(snap_output_plan(w, h, scale, size, &p) == 1);
    CHECK(p.width == ew);
    CHECK(p.height == eh);
    CHECK_NEAR(p.scale, escale, 1e-9);
    CHECK(p.resample == resample);
    CHECK(p.upscale == upscale);
}

int main(void)
{
    CHECK(snap_output_from_key("native") == SNAP_OUTPUT_NATIVE);
    CHECK(snap_output_from_key("1x") == SNAP_OUTPUT_1X);
    CHECK(snap_output_from_key("2x") == SNAP_OUTPUT_2X);
    CHECK(snap_output_from_key(NULL) == SNAP_OUTPUT_NATIVE);
    CHECK(snap_output_from_key("") == SNAP_OUTPUT_NATIVE);
    CHECK(snap_output_from_key("3x") == SNAP_OUTPUT_NATIVE);
    CHECK_STR(snap_output_key(SNAP_OUTPUT_NATIVE), "native");
    CHECK_STR(snap_output_key(SNAP_OUTPUT_1X), "1x");
    CHECK_STR(snap_output_key(SNAP_OUTPUT_2X), "2x");
    CHECK_STR(snap_output_key((SnapOutputSize)7), "native");

    /* Retina capture. */
    check_plan(2880, 1800, 2.0, SNAP_OUTPUT_NATIVE, 2880, 1800, 2.0, 0, 0);
    check_plan(2880, 1800, 2.0, SNAP_OUTPUT_1X, 1440, 900, 1.0, 1, 0);
    check_plan(2880, 1800, 2.0, SNAP_OUTPUT_2X, 2880, 1800, 2.0, 0, 0);
    /* 1x display. */
    check_plan(1920, 1080, 1.0, SNAP_OUTPUT_NATIVE, 1920, 1080, 1.0, 0, 0);
    check_plan(1920, 1080, 1.0, SNAP_OUTPUT_1X, 1920, 1080, 1.0, 0, 0);
    check_plan(1920, 1080, 1.0, SNAP_OUTPUT_2X, 3840, 2160, 2.0, 1, 1);
    /* Rounding, never below 1 pixel. */
    check_plan(3, 1, 2.0, SNAP_OUTPUT_1X, 2, 1, 1.0, 1, 0);
    check_plan(1, 1, 2.0, SNAP_OUTPUT_1X, 1, 1, 1.0, 0, 0);
    /* Fractional backing scale. */
    check_plan(300, 150, 1.5, SNAP_OUTPUT_1X, 200, 100, 1.0, 1, 0);

    SnapOutputPlan p;
    CHECK(snap_output_plan(0, 10, 2.0, SNAP_OUTPUT_1X, &p) == 0);
    CHECK(snap_output_plan(10, 0, 2.0, SNAP_OUTPUT_1X, &p) == 0);
    CHECK(snap_output_plan(10, 10, 0.0, SNAP_OUTPUT_1X, &p) == 0);
    CHECK(snap_output_plan(10, 10, -1.0, SNAP_OUTPUT_1X, &p) == 0);
    CHECK(snap_output_plan(10, 10, NAN, SNAP_OUTPUT_1X, &p) == 0);
    CHECK(snap_output_plan(10, 10, 2.0, SNAP_OUTPUT_1X, NULL) == 0);
    CHECK(snap_output_plan(20000, 10, 1.0, SNAP_OUTPUT_2X, &p) == 0);
    CHECK(snap_output_plan(16384, 10, 1.0, SNAP_OUTPUT_2X, &p) == 1);
    return TEST_RESULT();
}
