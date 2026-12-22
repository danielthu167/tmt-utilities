// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "snap_loupe.h"

#include <math.h>
#include <stdio.h>

/* Same noise guard as snap_geometry.c. */
static const double kEpsilon = 1e-6;

SnapRect snap_place_box(SnapPoint pointer, double w, double h, SnapRect bounds, double gap)
{
    SnapRect box = { pointer.x + gap, pointer.y + gap, w, h };
    if (box.x + w > bounds.x + bounds.w)
        box.x = pointer.x - w - gap;
    if (box.y + h > bounds.y + bounds.h)
        box.y = pointer.y - h - gap;
    return box;
}

static int32_t clamp_i32(int32_t v, int32_t lo, int32_t hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

int snap_loupe_compute(SnapPoint pointer, double scale, double side, double span_pt, SnapPixelRect image,
                       SnapLoupe *out)
{
    if (image.w < 1 || image.h < 1 || scale <= 0 || side <= 0)
        return 0;
    int32_t span = (int32_t)lround(span_pt * scale);
    if (span < 1)
        span = 1;
    if (span % 2 == 0)
        span += 1;
    int32_t px = clamp_i32((int32_t)floor(pointer.x * scale + kEpsilon), 0, image.w - 1);
    int32_t py = clamp_i32((int32_t)floor(pointer.y * scale + kEpsilon), 0, image.h - 1);
    int32_t x0 = px - span / 2, y0 = py - span / 2;
    int32_t cx0 = clamp_i32(x0, 0, image.w), cy0 = clamp_i32(y0, 0, image.h);
    int32_t cx1 = clamp_i32(x0 + span, 0, image.w), cy1 = clamp_i32(y0 + span, 0, image.h);
    double cell = side / span;

    out->px = px;
    out->py = py;
    out->span = span;
    out->cell = cell;
    out->source = (SnapRect){ cx0 / scale, cy0 / scale, (cx1 - cx0) / scale, (cy1 - cy0) / scale };
    out->dest = (SnapRect){ (cx0 - x0) * cell, (cy0 - y0) * cell, (cx1 - cx0) * cell, (cy1 - cy0) * cell };
    out->sample = (SnapPixelRect){ cx0, cy0, cx1 - cx0, cy1 - cy0 };
    return cx1 > cx0 && cy1 > cy0;
}

SnapPixelRect snap_loupe_capture_rect(const SnapLoupe *l, SnapPixelRect display)
{
    int32_t w = l->span < display.w ? l->span : display.w;
    int32_t h = l->span < display.h ? l->span : display.h;
    SnapPixelRect r;
    r.x = clamp_i32(l->px - l->span / 2, display.x, display.x + display.w - w);
    r.y = clamp_i32(l->py - l->span / 2, display.y, display.y + display.h - h);
    r.w = w;
    r.h = h;
    return r;
}

SnapRect snap_unit_rect(SnapPixelRect inner, SnapPixelRect outer)
{
    SnapRect u = { 0, 0, 0, 0 };
    if (outer.w < 1 || outer.h < 1)
        return u;
    u.x = (double)(inner.x - outer.x) / outer.w;
    u.y = (double)(inner.y - outer.y) / outer.h;
    u.w = (double)inner.w / outer.w;
    u.h = (double)inner.h / outer.h;
    return u;
}

int snap_format_pixel_point(char *buf, size_t size, int32_t x, int32_t y)
{
    int n = snprintf(buf, size, "%d, %d", (int)x, (int)y);
    return n < 0 || (size_t)n >= size ? -1 : n;
}
