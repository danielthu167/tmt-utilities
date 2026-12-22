// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/*
 * Selection-overlay helpers: box placement next to the pointer and the
 * magnifier loupe. Display-local points, origin top-left. No OS headers.
 */
#ifndef TMT_SNAP_LOUPE_H
#define TMT_SNAP_LOUPE_H

#include <stddef.h>
#include <stdint.h>

#include "snap_geometry.h"

#ifdef __cplusplus
extern "C" {
#endif

/* w x h box at gap below-right of pointer; flips to the left / above when it
 * would cross the right / bottom edge of bounds. */
SnapRect snap_place_box(SnapPoint pointer, double w, double h, SnapRect bounds, double gap);

typedef struct {
    int32_t px, py;   /* pixel under the pointer, clamped into the image */
    int32_t span;     /* sampled pixels per side, always odd */
    double cell;      /* points per magnified pixel */
    SnapRect source;  /* sampled region in image points, clamped to the image */
    SnapRect dest;    /* where source lands, relative to the loupe's top-left */
    SnapPixelRect sample;   /* source in image pixels */
} SnapLoupe;

/* Loupe side x side points showing about span_pt points of image around the
 * pointer. image is the frozen image's pixel rect (x, y = 0). Returns 1 when
 * anything can be drawn, else 0. */
int snap_loupe_compute(SnapPoint pointer, double scale, double side, double span_pt, SnapPixelRect image,
                       SnapLoupe *out);

/* Live capture region for l: span x span pixels around (px, py), shifted to lie
 * inside display (the whole display when it is smaller). A fixed size lets a
 * live stream keep its output size while it follows the pointer. */
SnapPixelRect snap_loupe_capture_rect(const SnapLoupe *l, SnapPixelRect display);

/* inner in 0..1 units of outer, top-left origin; zero size when outer is empty. */
SnapRect snap_unit_rect(SnapPixelRect inner, SnapPixelRect outer);

/* "x, y" into buf. Returns the length, or -1 when it does not fit. */
int snap_format_pixel_point(char *buf, size_t size, int32_t x, int32_t y);

#ifdef __cplusplus
}
#endif

#endif
