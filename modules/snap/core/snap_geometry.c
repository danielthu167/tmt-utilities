// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "snap_geometry.h"

#include <math.h>

/* Absorbs floating noise (0.1 + 0.2) before outward rounding. */
static const double kEpsilon = 1e-6;

SnapRect snap_rect_from_drag(SnapPoint start, SnapPoint end, int square)
{
    double dx = end.x - start.x;
    double dy = end.y - start.y;
    SnapRect r;
    if (square) {
        double side = fmin(fabs(dx), fabs(dy));
        dx = dx < 0 ? -side : side;
        dy = dy < 0 ? -side : side;
    }
    r.x = dx < 0 ? start.x + dx : start.x;
    r.y = dy < 0 ? start.y + dy : start.y;
    r.w = fabs(dx);
    r.h = fabs(dy);
    return r;
}

SnapRect snap_rect_clamp(SnapRect r, SnapRect bounds)
{
    double x0 = fmax(r.x, bounds.x);
    double y0 = fmax(r.y, bounds.y);
    double x1 = fmin(r.x + r.w, bounds.x + bounds.w);
    double y1 = fmin(r.y + r.h, bounds.y + bounds.h);
    SnapRect out;
    out.x = x0;
    out.y = y0;
    out.w = x1 > x0 ? x1 - x0 : 0;
    out.h = y1 > y0 ? y1 - y0 : 0;
    return out;
}

SnapPixelRect snap_rect_to_pixels(SnapRect r, double scale)
{
    double x0 = floor(r.x * scale + kEpsilon);
    double y0 = floor(r.y * scale + kEpsilon);
    double x1 = ceil((r.x + r.w) * scale - kEpsilon);
    double y1 = ceil((r.y + r.h) * scale - kEpsilon);
    SnapPixelRect p;
    p.x = (int32_t)x0;
    p.y = (int32_t)y0;
    p.w = x1 > x0 ? (int32_t)(x1 - x0) : 0;
    p.h = y1 > y0 ? (int32_t)(y1 - y0) : 0;
    return p;
}

int snap_pixel_rect_is_valid(SnapPixelRect p)
{
    return p.w >= 1 && p.h >= 1;
}

SnapPoint snap_point_from_bottom_left(SnapPoint p, SnapRect frame)
{
    SnapPoint out;
    out.x = p.x - frame.x;
    out.y = frame.y + frame.h - p.y;
    return out;
}

int snap_capture_rect_for(SnapRect r, SnapRect bounds, double scale, SnapRect *source, SnapPixelRect *pixels)
{
    SnapPixelRect p = snap_rect_to_pixels(snap_rect_clamp(r, bounds), scale);
    if (pixels)
        *pixels = p;
    if (source) {
        source->x = p.x / scale;
        source->y = p.y / scale;
        source->w = p.w / scale;
        source->h = p.h / scale;
    }
    return snap_pixel_rect_is_valid(p);
}
