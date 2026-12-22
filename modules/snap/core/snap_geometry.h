// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/*
 * Screenshot geometry. Rects are display-local, origin top-left, in points
 * unless the type says pixels. No OS headers.
 */
#ifndef TMT_SNAP_GEOMETRY_H
#define TMT_SNAP_GEOMETRY_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct { double x, y; } SnapPoint;
typedef struct { double x, y, w, h; } SnapRect;
typedef struct { int32_t x, y, w, h; } SnapPixelRect;

/* Normalized rect spanned by a drag. square != 0 locks to the shorter edge,
 * anchored at start and extending toward end. */
SnapRect snap_rect_from_drag(SnapPoint start, SnapPoint end, int square);

/* Intersection with bounds; w or h is 0 when they do not overlap. */
SnapRect snap_rect_clamp(SnapRect r, SnapRect bounds);

/* Points → pixels at scale, rounded outward to whole pixels. */
SnapPixelRect snap_rect_to_pixels(SnapRect r, double scale);

/* 1 when the rect is at least 1 x 1 pixel. */
int snap_pixel_rect_is_valid(SnapPixelRect p);

/* Live-capture region for a selection: clamps r to bounds, snaps it outward to
 * whole pixels at scale and returns both forms — *pixels (output size) and
 * *source (the same pixel-aligned region in points, what the OS capture call
 * takes). Returns 1 when the result is at least 1 x 1 pixel, else 0. */
int snap_capture_rect_for(SnapRect r, SnapRect bounds, double scale, SnapRect *source, SnapPixelRect *pixels);

/* Global bottom-left point (AppKit) → top-left point local to frame, where
 * frame is the display's global bottom-left frame. */
SnapPoint snap_point_from_bottom_left(SnapPoint p, SnapRect frame);

#ifdef __cplusplus
}
#endif

#endif
