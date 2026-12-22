// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "clip_color.h"

#include <math.h>

#define HUE_BINS 12
#define MIN_ALPHA 128
#define MIN_SATURATION 0.25
#define MIN_VALUE 0.15
#define VALUE_STEP 0.02

typedef struct {
    double h, s, v;   /* h in degrees [0, 360), s and v in 0..1 */
} Hsv;

static Hsv rgb_to_hsv(ClipRGB c)
{
    Hsv out = { 0.0, 0.0, 0.0 };
    double max = fmax(c.r, fmax(c.g, c.b));
    double min = fmin(c.r, fmin(c.g, c.b));
    double d = max - min;

    out.v = max;
    out.s = max > 0.0 ? d / max : 0.0;
    if (d <= 0.0)
        return out;
    if (max == c.r)
        out.h = fmod((c.g - c.b) / d, 6.0);
    else if (max == c.g)
        out.h = (c.b - c.r) / d + 2.0;
    else
        out.h = (c.r - c.g) / d + 4.0;
    out.h *= 60.0;
    if (out.h < 0.0)
        out.h += 360.0;
    return out;
}

static ClipRGB hsv_to_rgb(Hsv in)
{
    double c = in.v * in.s;
    double hp = fmod(in.h, 360.0) / 60.0;
    double x = c * (1.0 - fabs(fmod(hp, 2.0) - 1.0));
    double m = in.v - c;
    double r = 0.0, g = 0.0, b = 0.0;

    if (hp < 1.0)      { r = c; g = x; }
    else if (hp < 2.0) { r = x; g = c; }
    else if (hp < 3.0) { g = c; b = x; }
    else if (hp < 4.0) { g = x; b = c; }
    else if (hp < 5.0) { r = x; b = c; }
    else               { r = c; b = x; }

    ClipRGB out = { r + m, g + m, b + m };
    return out;
}

int clip_color_dominant(const uint8_t *rgba, size_t pixel_count, ClipRGB *out)
{
    double weight[HUE_BINS] = { 0.0 };
    double sum_r[HUE_BINS] = { 0.0 };
    double sum_g[HUE_BINS] = { 0.0 };
    double sum_b[HUE_BINS] = { 0.0 };
    size_t opaque = 0;
    size_t qualifying = 0;

    if (!rgba || !out)
        return 0;
    for (size_t i = 0; i < pixel_count; i++) {
        const uint8_t *p = rgba + i * 4;
        if (p[3] < MIN_ALPHA)
            continue;
        opaque++;
        ClipRGB c = { p[0] / 255.0, p[1] / 255.0, p[2] / 255.0 };
        Hsv hsv = rgb_to_hsv(c);
        if (hsv.s < MIN_SATURATION || hsv.v < MIN_VALUE)
            continue;
        qualifying++;
        int bin = (int)(hsv.h / (360.0 / HUE_BINS));
        if (bin >= HUE_BINS)
            bin = HUE_BINS - 1;
        weight[bin] += hsv.s;
        sum_r[bin] += c.r * hsv.s;
        sum_g[bin] += c.g * hsv.s;
        sum_b[bin] += c.b * hsv.s;
    }
    if (opaque == 0 || qualifying * 10 < opaque)
        return 0;

    int best = 0;
    for (int bin = 1; bin < HUE_BINS; bin++) {
        if (weight[bin] > weight[best])
            best = bin;
    }
    out->r = sum_r[best] / weight[best];
    out->g = sum_g[best] / weight[best];
    out->b = sum_b[best] / weight[best];
    return 1;
}

static double linearize(double channel)
{
    return channel <= 0.03928 ? channel / 12.92 : pow((channel + 0.055) / 1.055, 2.4);
}

double clip_color_contrast_with_white(ClipRGB c)
{
    double luminance = 0.2126 * linearize(c.r) + 0.7152 * linearize(c.g) + 0.0722 * linearize(c.b);
    return 1.05 / (luminance + 0.05);
}

ClipRGB clip_color_ensure_contrast_with_white(ClipRGB c, double min_ratio)
{
    if (clip_color_contrast_with_white(c) >= min_ratio)
        return c;
    Hsv hsv = rgb_to_hsv(c);
    ClipRGB out = c;
    while (hsv.v > 0.0) {
        hsv.v = hsv.v > VALUE_STEP ? hsv.v - VALUE_STEP : 0.0;
        out = hsv_to_rgb(hsv);
        if (clip_color_contrast_with_white(out) >= min_ratio)
            break;
    }
    return out;
}
