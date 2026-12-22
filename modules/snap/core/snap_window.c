// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "snap_window.h"

#include <math.h>
#include <stdlib.h>

#ifndef M_SQRT1_2
#define M_SQRT1_2 0.70710678118654752440
#endif

int snap_window_hit(const SnapWindowInfo *list, size_t count, SnapPoint p)
{
    for (size_t i = 0; list && i < count; i++) {
        SnapRect f = list[i].frame;
        if (f.w <= 0 || f.h <= 0)
            continue;
        if (p.x >= f.x && p.x < f.x + f.w && p.y >= f.y && p.y < f.y + f.h)
            return (int)i;
    }
    return -1;
}

SnapWindowFilter snap_window_filter(long layer, long normal_level, long screen_saver_level,
                                    double alpha, int covers_display, int pinned)
{
    if (alpha <= 0)
        return SNAP_FILTER_SKIP;
    if (pinned)
        return SNAP_FILTER_KEEP;
    if (layer >= screen_saver_level)
        return SNAP_FILTER_SKIP;
    if (layer > normal_level && covers_display)
        return SNAP_FILTER_SYSTEM_LAYER;
    return SNAP_FILTER_KEEP;
}

int snap_window_id_in(const uint32_t *ids, size_t count, uint32_t id)
{
    for (size_t i = 0; ids && i < count; i++) {
        if (ids[i] == id)
            return 1;
    }
    return 0;
}

/* b joins the stack whose union frame is u (see snap_window_merge_stacks). */
static int stacks_with(const SnapWindowInfo *u, const SnapWindowInfo *b)
{
    if (b->frame.w <= 0)   /* already merged into the union (or empty) */
        return 0;
    if (u->pid != b->pid || ((u->flags ^ b->flags) & SNAP_WINDOW_FLOATING) || (b->flags & SNAP_WINDOW_AREA_ONLY))
        return 0;
    if (fabs(u->frame.x - b->frame.x) > 1 || fabs(u->frame.w - b->frame.w) > 1)
        return 0;
    /* One side is a strip (at most half the other's height): two maximized
     * windows of one app stacked on each other stay two windows. */
    if (fmin(u->frame.h, b->frame.h) > 0.5 * fmax(u->frame.h, b->frame.h))
        return 0;
    return u->frame.y < b->frame.y + b->frame.h && b->frame.y < u->frame.y + u->frame.h;
}

size_t snap_window_merge_stacks(SnapWindowInfo *list, size_t count)
{
    for (size_t i = 0; list && i < count; i++) {
        if (list[i].flags & SNAP_WINDOW_AREA_ONLY || list[i].frame.w <= 0 || list[i].frame.h <= 0)
            continue;
        SnapWindowInfo u = list[i];
        size_t back = i;   /* backmost member so far; i when nothing joined */
        /* Each merge can grow the union into a window skipped earlier: rescan.
         * Members are pulled out of the list; the union goes back in at the
         * backmost member's place, so another app's window in front of any
         * part of the group keeps winning the hit there. */
        for (size_t j = i + 1; j < count;) {
            if (!stacks_with(&u, &list[j])) {
                j++;
                continue;
            }
            double top = fmin(u.frame.y, list[j].frame.y);
            double bottom = fmax(u.frame.y + u.frame.h, list[j].frame.y + list[j].frame.h);
            u.frame.y = top;
            u.frame.h = bottom - top;
            u.flags |= SNAP_WINDOW_GROUP;
            if (j > back)
                back = j;
            /* Mark: a zero-width member is removed below and never stacks again. */
            list[j].frame.w = 0;
            j = i + 1;
        }
        if (back == i)
            continue;
        u.id = list[back].id;
        u.body_y = list[back].frame.y;   /* the backmost member is the content */
        list[i].frame.w = 0;
        list[back] = u;
        size_t out = 0;
        for (size_t k = 0; k < count; k++) {
            if (list[k].frame.w > 0 || k < i)
                list[out++] = list[k];
        }
        count = out;
        i--;   /* list[i] is now the next window: look at it again */
    }
    return count;
}

int snap_window_in_header(const SnapWindowInfo *window, SnapPoint p)
{
    return window && (window->flags & SNAP_WINDOW_GROUP) && p.y >= window->frame.y && p.y < window->body_y;
}

/* A full-width bar ending within the top SNAP_HEADER_ZONE pt of outer, under
 * half its height: a title bar, a toolbar, a browser's tabs / toolbar /
 * bookmarks bar, or a tab strip / breadcrumb heading the region below it. */
static int is_header_of(SnapRect bar, SnapRect outer)
{
    return bar.y - outer.y >= -4 && (bar.y + bar.h) - outer.y <= SNAP_HEADER_ZONE && bar.w >= 0.9 * outer.w &&
           bar.h < 0.5 * outer.h;
}

/* Every edge of r within margin (> 0) of window's: the window's body inside
 * its frame's padding (a popover's arrow and margin). */
static int is_body_of(SnapRect r, SnapRect window, double margin)
{
    return margin > 0 && r.x - window.x <= margin && r.y - window.y <= margin &&
           (window.x + window.w) - (r.x + r.w) <= margin && (window.y + window.h) - (r.y + r.h) <= margin;
}

int snap_element_pick(const SnapElementNode *chain, size_t count, SnapRect window, double min_side,
                      double body_margin)
{
    double window_area = window.w * window.h;
    for (size_t i = 0; chain && i < count; i++) {
        const SnapElementNode *n = &chain[i];
        if (n->kind == SNAP_ELEMENT_WINDOW)
            return -1;
        if (n->kind == SNAP_ELEMENT_TOOLBAR) {
            if (is_header_of(n->frame, window))
                return -1;   /* the window's own toolbar (Safari, Finder) */
            continue;        /* a view's action bar: part of the region around it */
        }
        if (n->kind == SNAP_ELEMENT_LEAF || n->frame.w < min_side || n->frame.h < min_side)
            continue;
        if (window_area > 0 && n->frame.w * n->frame.h >= 0.9 * window_area)
            return -1;   /* as good as the window: e.g. the content view under a title bar */
        if (is_body_of(n->frame, window, body_margin))
            return -1;   /* a popover's body inside its padded frame */
        /* The title bar / toolbar: hovering it means the whole window. */
        if (is_header_of(n->frame, window))
            return -1;
        /* A header of its parent (tabs + breadcrumb over an editor): the parent. */
        if (i + 1 < count && is_header_of(n->frame, chain[i + 1].frame))
            continue;
        return (int)i;
    }
    return -1;
}

int snap_is_click(SnapPoint down, SnapPoint up, double threshold)
{
    return hypot(up.x - down.x, up.y - down.y) <= threshold;
}

/* Colour channels this close count as the corner backdrop. */
#define SNAP_KEY_TOLERANCE 6

typedef struct {
    const uint8_t *pixels;
    size_t row_stride;
    uint8_t threshold;
    int keyed;
    uint8_t key[3];
} AlphaPlane;

static const uint8_t *pixel_at(const AlphaPlane *p, int32_t x, int32_t y)
{
    return p->pixels + (size_t)y * p->row_stride + (size_t)x * 4;
}

static int near_key(const uint8_t *px, const uint8_t *key)
{
    for (int c = 0; c < 3; c++)
        if (abs((int)px[c] - (int)key[c]) > SNAP_KEY_TOLERANCE)
            return 0;
    return 1;
}

static int visible(const AlphaPlane *p, int32_t x, int32_t y)
{
    const uint8_t *px = pixel_at(p, x, y);
    if (px[3] <= p->threshold)
        return 0;
    return !(p->keyed && px[3] == 255 && near_key(px, p->key));
}

/* Empty pixels along the diagonal from a corner (dx, dy = +-1) inward. */
static int32_t diagonal_run(const AlphaPlane *p, int32_t x, int32_t y, int32_t dx, int32_t dy, int32_t limit)
{
    int32_t k = 0;
    while (k < limit && !visible(p, x + k * dx, y + k * dy))
        k++;
    return k;
}

/* Extent (last - first + 1) of visible pixels along a row (horizontal != 0)
 * or column at index i, within from..to; 0 if none. */
static int32_t extent(const AlphaPlane *p, int horizontal, int32_t i, int32_t from, int32_t to)
{
    int32_t first = -1, last = -1;
    for (int32_t j = from; j <= to; j++) {
        if (horizontal ? visible(p, j, i) : visible(p, i, j)) {
            if (first < 0)
                first = j;
            last = j;
        }
    }
    return first < 0 ? 0 : last - first + 1;
}

/* Bounding box of visible pixels within *x0..*x1 / *y0..*y1 (updated); 0 if none. */
static int visible_bounds(const AlphaPlane *p, int32_t *x0, int32_t *y0, int32_t *x1, int32_t *y1)
{
    int32_t nx0 = *x1 + 1, nx1 = -1, ny0 = *y1 + 1, ny1 = -1;
    for (int32_t y = *y0; y <= *y1; y++) {
        for (int32_t x = *x0; x <= *x1; x++) {
            if (!visible(p, x, y))
                continue;
            if (x < nx0) nx0 = x;
            if (x > nx1) nx1 = x;
            if (y < ny0) ny0 = y;
            if (y > ny1) ny1 = y;
        }
    }
    if (nx1 < 0)
        return 0;
    *x0 = nx0;
    *x1 = nx1;
    *y0 = ny0;
    *y1 = ny1;
    return 1;
}

/* Sets p's key when the opaque corners of the box x0..x1 / y0..y1 (at least
 * one; transparent ones aside) are all one colour that gives way to content
 * a short way along each diagonal: a painted backdrop, not content. */
static void detect_backdrop(AlphaPlane *p, int32_t x0, int32_t y0, int32_t x1, int32_t y1)
{
    const uint8_t threshold = p->threshold;
    const uint8_t *corners[4] = { pixel_at(p, x0, y0), pixel_at(p, x1, y0),
                                  pixel_at(p, x0, y1), pixel_at(p, x1, y1) };
    const uint8_t *key = NULL;
    int consistent = 1;
    for (int i = 0; i < 4; i++) {
        if (corners[i][3] <= threshold)
            continue;
        if (corners[i][3] != 255)
            consistent = 0;
        else if (!key)
            key = corners[i];
        else if (!near_key(corners[i], key))
            consistent = 0;
    }
    /* Rounded corners leave some edge midpoint as content; the key colour at
     * all four is the window's own square border. */
    int32_t mx = x0 + (x1 - x0) / 2, my = y0 + (y1 - y0) / 2;
    const uint8_t *mids[4] = { pixel_at(p, mx, y0), pixel_at(p, mx, y1), pixel_at(p, x0, my), pixel_at(p, x1, my) };
    int framed = 1;
    for (int i = 0; key && i < 4; i++)
        if (mids[i][3] != 255 || !near_key(mids[i], key))
            framed = 0;
    if (framed)
        consistent = 0;
    if (!key || !consistent)
        return;
    p->keyed = 1;
    p->key[0] = key[0];
    p->key[1] = key[1];
    p->key[2] = key[2];
    /* A square corner of content runs on to the middle. */
    int32_t w = x1 - x0 + 1, h = y1 - y0 + 1;
    int32_t half = (w < h ? w : h) / 2;
    static const int32_t dirs[4][2] = { { 1, 1 }, { -1, 1 }, { 1, -1 }, { -1, -1 } };
    const int32_t xs[4] = { x0, x1, x0, x1 }, ys[4] = { y0, y0, y1, y1 };
    for (int i = 0; i < 4; i++)
        if (corners[i][3] == 255 && diagonal_run(p, xs[i], ys[i], dirs[i][0], dirs[i][1], half) >= half)
            p->keyed = 0;
}

int snap_shape_trim(const uint8_t *pixels, size_t row_stride, int32_t width, int32_t height,
                    uint8_t threshold, SnapPixelRect *out, int32_t *radius, int *keyed)
{
    if (!pixels || !out || width <= 0 || height <= 0 || row_stride < (size_t)width * 4)
        return 0;
    AlphaPlane p = { pixels, row_stride, threshold, 0, { 0, 0, 0 } };
    int32_t x0 = 0, y0 = 0, x1 = width - 1, y1 = height - 1;
    /* Transparent margin first, then a backdrop at the corners it leaves. */
    if (!visible_bounds(&p, &x0, &y0, &x1, &y1))
        return 0;
    detect_backdrop(&p, x0, y0, x1, y1);
    /* Two opposite edges that are all backdrop are the window's own bands (a
     * letterbox); a popover's margin shows on one side at most. */
    if (p.keyed && ((extent(&p, 1, y0, x0, x1) == 0 && extent(&p, 1, y1, x0, x1) == 0) ||
                    (extent(&p, 0, x0, y0, y1) == 0 && extent(&p, 0, x1, y0, y1) == 0)))
        p.keyed = 0;
    if (p.keyed && !visible_bounds(&p, &x0, &y0, &x1, &y1))
        return 0;
    /* A popover's arrow: edge rows/columns far narrower than the body. */
    int32_t widest = 0;
    for (int32_t y = y0; y <= y1; y++) {
        int32_t e = extent(&p, 1, y, x0, x1);
        if (e > widest)
            widest = e;
    }
    while (y0 < y1 && extent(&p, 1, y0, x0, x1) * 2 < widest)
        y0++;
    while (y1 > y0 && extent(&p, 1, y1, x0, x1) * 2 < widest)
        y1--;
    int32_t tallest = 0;
    for (int32_t x = x0; x <= x1; x++) {
        int32_t e = extent(&p, 0, x, y0, y1);
        if (e > tallest)
            tallest = e;
    }
    while (x0 < x1 && extent(&p, 0, x0, y0, y1) * 2 < tallest)
        x0++;
    while (x1 > x0 && extent(&p, 0, x1, y0, y1) * 2 < tallest)
        x1--;
    *out = (SnapPixelRect){ x0, y0, x1 - x0 + 1, y1 - y0 + 1 };
    if (radius) {
        /* A circle of radius r leaves r * (1 - 1/sqrt 2) empty along the
         * diagonal; take the widest corner (one may hold content). */
        int32_t limit = (out->w < out->h ? out->w : out->h) / 2;
        int32_t run = diagonal_run(&p, x0, y0, 1, 1, limit);
        int32_t k = diagonal_run(&p, x1, y0, -1, 1, limit);
        if (k > run) run = k;
        k = diagonal_run(&p, x0, y1, 1, -1, limit);
        if (k > run) run = k;
        k = diagonal_run(&p, x1, y1, -1, -1, limit);
        if (k > run) run = k;
        int32_t r = run > 0 ? (int32_t)lround(run / (1.0 - M_SQRT1_2)) : 0;
        *radius = r < limit ? r : limit;
    }
    if (keyed)
        *keyed = p.keyed;
    return 1;
}
