// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "wave_color_effects.h"
#include "test_util.h"

static int color_near(WaveColor a, WaveColor b, float eps)
{
    return fabsf(a.r - b.r) <= eps && fabsf(a.g - b.g) <= eps && fabsf(a.b - b.b) <= eps
        && fabsf(a.a - b.a) <= eps;
}

int main(void)
{
    WaveColor red = { 1.0f, 0.0f, 0.0f, 0.5f };
    WaveColor c;
    WaveColorDrift d;
    unsigned e;

    /* hue rotation: 0 and 1 turn are identity, 1/3 turn maps red to green, alpha untouched */
    CHECK(color_near(wave_color_rotate_hue(red, 0.0f), red, 1e-4f));
    CHECK(color_near(wave_color_rotate_hue(red, 1.0f), red, 1e-4f));
    c = wave_color_rotate_hue(red, 1.0f / 3.0f);
    CHECK_NEAR(c.r, 0.0f, 1e-3);
    CHECK_NEAR(c.g, 1.0f, 1e-3);
    CHECK_NEAR(c.b, 0.0f, 1e-3);
    CHECK_NEAR(c.a, 0.5f, 1e-6);

    /* every effect index has a real case (no silent fallthrough to the default) */
    _Static_assert(WAVE_COLOR_EFFECT_COUNT == 3, "three colour effects");
    for (e = 0; e < WAVE_COLOR_EFFECT_COUNT; e++) {
        c = wave_color_effect_compute(e, 0.5f, 0.5f);
        CHECK(c.r >= 0.0f && c.g >= 0.0f && c.b >= 0.0f);
    }

    /* fresh drift equals its effect */
    wave_color_drift_init(&d, WAVE_COLOR_EFFECT_GRADIENT);
    CHECK(color_near(wave_color_drift_compute(&d, 0.4f, 0.2f),
                     wave_color_effect_compute(WAVE_COLOR_EFFECT_GRADIENT, 0.4f, 0.2f), 1e-4f));

    /* weak onset does not start a crossfade */
    wave_color_drift_step(&d, 0.0f, 0.5f, 1, 0.3f);
    CHECK(d.from == d.to);

    /* strong onset starts one toward a different effect */
    wave_color_drift_step(&d, 0.0f, 0.5f, 1, 0.9f);
    CHECK(d.to != d.from);
    CHECK_NEAR(d.blend, 0.0f, 1e-6);
    e = d.to;

    /* hue drifts with time; energy speeds it up */
    {
        WaveColorDrift slow, fast;
        wave_color_drift_init(&slow, 0);
        wave_color_drift_init(&fast, 0);
        wave_color_drift_step(&slow, 1000.0f, 0.0f, 0, 0.0f);
        wave_color_drift_step(&fast, 1000.0f, 1.0f, 0, 0.0f);
        CHECK(slow.hue > 0.0f);
        CHECK(fast.hue > slow.hue);
    }

    /* halfway through the crossfade another strong onset is ignored */
    wave_color_drift_step(&d, 400.0f, 0.0f, 1, 1.0f);
    CHECK(d.to == e);
    CHECK_NEAR(d.blend, 0.5f, 1e-3);

    /* crossfade finishes after 800 ms and settles on the target */
    wave_color_drift_step(&d, 400.0f, 0.0f, 0, 0.0f);
    CHECK(d.from == e && d.to == e);
    d.hue = 0.0f;
    CHECK(color_near(wave_color_drift_compute(&d, 0.6f, 0.7f),
                     wave_color_effect_compute(e, 0.6f, 0.7f), 1e-4f));

    return TEST_RESULT();
}
