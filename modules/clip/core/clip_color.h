// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/*
 * Colour helpers for Clip card headers: the dominant colour of an app icon
 * and a WCAG contrast adjustment so white header text stays readable.
 * Pure C99, no allocation.
 */
#ifndef TMT_CLIP_COLOR_H
#define TMT_CLIP_COLOR_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* sRGB colour, each channel in 0..1. */
typedef struct {
    double r, g, b;
} ClipRGB;

/* Dominant colour of `pixel_count` non-premultiplied 8-bit RGBA pixels.
 * Opaque = alpha >= 128. Qualifying = opaque with HSV saturation >= 0.25 and
 * value >= 0.15. Qualifying pixels go into 12 hue bins of 30 degrees weighted
 * by saturation; *out is the weighted mean of the heaviest bin. Returns 1 on
 * success, 0 (out untouched) when nothing is opaque or qualifying pixels are
 * fewer than 10% of the opaque ones (grey or monochrome icons). */
int clip_color_dominant(const uint8_t *rgba, size_t pixel_count, ClipRGB *out);

/* WCAG 2 contrast ratio of `c` against white: 1.05 / (L + 0.05). */
double clip_color_contrast_with_white(ClipRGB c);

/* `c` with its HSV value lowered (hue and saturation kept) until the contrast
 * against white is >= min_ratio, or value reaches 0. Returned unchanged when
 * it already passes. */
ClipRGB clip_color_ensure_contrast_with_white(ClipRGB c, double min_ratio);

#ifdef __cplusplus
}
#endif

#endif
