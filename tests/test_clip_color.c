// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "clip_color.h"
#include "test_util.h"

#include <stdint.h>

#define MAX_PIXELS 100

static uint8_t g_pixels[MAX_PIXELS * 4];

static void set_pixel(size_t i, uint8_t r, uint8_t g, uint8_t b, uint8_t a)
{
    g_pixels[i * 4 + 0] = r;
    g_pixels[i * 4 + 1] = g;
    g_pixels[i * 4 + 2] = b;
    g_pixels[i * 4 + 3] = a;
}

static void fill(size_t from, size_t to, uint8_t r, uint8_t g, uint8_t b, uint8_t a)
{
    for (size_t i = from; i < to; i++)
        set_pixel(i, r, g, b, a);
}

/* Hue in degrees [0, 360); only used on saturated colours. */
static double hue_of(ClipRGB c)
{
    double max = fmax(c.r, fmax(c.g, c.b));
    double min = fmin(c.r, fmin(c.g, c.b));
    double d = max - min;
    double h;
    if (d <= 0.0)
        return 0.0;
    if (max == c.r)
        h = fmod((c.g - c.b) / d, 6.0);
    else if (max == c.g)
        h = (c.b - c.r) / d + 2.0;
    else
        h = (c.r - c.g) / d + 4.0;
    h *= 60.0;
    return h < 0.0 ? h + 360.0 : h;
}

int main(void)
{
    ClipRGB out;

    /* Solid saturated red: that colour. */
    fill(0, 64, 255, 0, 0, 255);
    CHECK(clip_color_dominant(g_pixels, 64, &out) == 1);
    CHECK_NEAR(out.r, 1.0, 0.02);
    CHECK_NEAR(out.g, 0.0, 0.02);
    CHECK_NEAR(out.b, 0.0, 0.02);

    /* Solid grey: no colour. */
    fill(0, 64, 128, 128, 128, 255);
    CHECK(clip_color_dominant(g_pixels, 64, &out) == 0);

    /* Mostly transparent plus a few blue pixels: the 10% threshold counts
       opaque pixels only, so blue wins. */
    fill(0, 95, 0, 0, 0, 0);
    fill(95, 100, 0, 0, 255, 255);
    CHECK(clip_color_dominant(g_pixels, 100, &out) == 1);
    CHECK_NEAR(hue_of(out), 240.0, 2.0);

    /* Mostly grey opaque plus a few blue pixels (5% < 10%): no colour. */
    fill(0, 95, 128, 128, 128, 255);
    fill(95, 100, 0, 0, 255, 255);
    CHECK(clip_color_dominant(g_pixels, 100, &out) == 0);

    /* 60 green + 40 orange: the heavier hue (green). */
    fill(0, 60, 0, 200, 0, 255);
    fill(60, 100, 255, 128, 0, 255);
    CHECK(clip_color_dominant(g_pixels, 100, &out) == 1);
    CHECK_NEAR(hue_of(out), 120.0, 2.0);

    /* Nothing opaque: no colour. */
    fill(0, 10, 255, 0, 0, 0);
    CHECK(clip_color_dominant(g_pixels, 10, &out) == 0);
    CHECK(clip_color_dominant(g_pixels, 0, &out) == 0);

    /* Contrast against white. */
    ClipRGB black = { 0.0, 0.0, 0.0 };
    ClipRGB white = { 1.0, 1.0, 1.0 };
    CHECK_NEAR(clip_color_contrast_with_white(black), 21.0, 0.01);
    CHECK_NEAR(clip_color_contrast_with_white(white), 1.0, 0.01);

    /* Yellow is too light: darkened to >= 4.5:1, hue kept. */
    ClipRGB yellow = { 1.0, 1.0, 0.0 };
    ClipRGB dark = clip_color_ensure_contrast_with_white(yellow, 4.5);
    CHECK(clip_color_contrast_with_white(dark) >= 4.5);
    CHECK_NEAR(hue_of(dark), 60.0, 2.0);

    /* Navy already passes: unchanged. */
    ClipRGB navy = { 0.0, 0.0, 0.5 };
    ClipRGB same = clip_color_ensure_contrast_with_white(navy, 4.5);
    CHECK_NEAR(same.r, navy.r, 1e-9);
    CHECK_NEAR(same.g, navy.g, 1e-9);
    CHECK_NEAR(same.b, navy.b, 1e-9);

    return TEST_RESULT();
}
