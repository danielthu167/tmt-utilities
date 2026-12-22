// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/*
 * Window picking for the selection overlay. Frames are points, origin
 * top-left, all in one coordinate space chosen by the caller. No OS headers.
 */
#ifndef TMT_SNAP_WINDOW_H
#define TMT_SNAP_WINDOW_H

#include <stddef.h>
#include <stdint.h>

#include "snap_geometry.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Pointer travel (points) up to which a press + release is a click, not a drag. */
#define SNAP_CLICK_THRESHOLD 4.0

typedef struct {
    uint32_t id;      /* OS window id */
    SnapRect frame;
    int32_t pid;      /* owning process, 0 when unknown */
    int32_t flags;    /* SNAP_WINDOW_* */
    double body_y;    /* SNAP_WINDOW_GROUP: top of the content window; above it is the header */
} SnapWindowInfo;

/* 1 when p is in a group's header (Chrome's tab strip / toolbar windows, above
 * the page): the whole window, never a region inside it. */
int snap_window_in_header(const SnapWindowInfo *window, SnapPoint p);

/* Not a real window of its own (e.g. the Dock bar inside the Dock's
 * screen-sized window): picked as a plain screen area. */
#define SNAP_WINDOW_AREA_ONLY 1
/* Above the normal window level (a popover, a menu bar app's panel). */
#define SNAP_WINDOW_FLOATING 2
/* Several windows of one app drawn as one (see snap_window_merge_stacks):
 * frame is their union, picked as a plain screen area like AREA_ONLY. */
#define SNAP_WINDOW_GROUP 4

/* Merges, in place, windows one app draws as a single window: same pid and
 * level flags, left edge and width within 1 pt, overlapping vertically
 * (touching is not enough, so windows tiled edge to edge stay apart), one of
 * the two at most half the other's height (a strip: two maximized windows
 * of one app stay apart) — e.g.
 * Chrome's tab strip and toolbar, windows of their own over the page. The
 * backmost member keeps its place and id, takes the union frame and
 * SNAP_WINDOW_GROUP, so another app's window in front of any member still
 * wins the hit; the others are dropped. AREA_ONLY entries never merge.
 * Returns the new count. */
size_t snap_window_merge_stacks(SnapWindowInfo *list, size_t count);

/* Region detection inside a window: an element under the pointer and its
 * ancestors, classified by the platform layer. */
typedef enum {
    SNAP_ELEMENT_WINDOW,      /* the window itself */
    SNAP_ELEMENT_LEAF,        /* control, text, image: never a region of its own */
    SNAP_ELEMENT_CONTAINER,   /* group, pane, editor, list…: a region candidate */
    SNAP_ELEMENT_TOOLBAR      /* the whole window when it heads the window, else like a leaf */
} SnapElementKind;

typedef struct {
    SnapElementKind kind;
    SnapRect frame;
} SnapElementNode;

/* In a floating window, a region whose every edge is within this many points
 * of the window's is the window itself (a popover's body inside its padded
 * frame). Normal windows pass 0: a dialog's inset table stays a region. */
#define SNAP_WINDOW_BODY_MARGIN 24.0

/* Header zone: full-width bars ending this close (points) to the top of the
 * window (or of their parent) are its header, never a region of their own. */
#define SNAP_HEADER_ZONE 200.0

/* Regions smaller than this (points, either side) climb to their parent. */
#define SNAP_ELEMENT_MIN_SIDE 40.0

/* chain[0] is the element under the pointer, then its ancestors. Index of the
 * region to highlight: the first CONTAINER with both sides >= min_side that
 * covers less than 90 % of window's area, is not the window's body (every
 * edge within body_margin > 0 of the window's) and is not a header — a full-width
 * bar in the top SNAP_HEADER_ZONE pt (under half the height) of the window (whole
 * window) or of its parent (climbs to the parent: tabs over an editor). -1
 * means the whole window: a WINDOW node, a container of >= 90 %, or a window
 * header is reached first, or the chain runs out. */
int snap_element_pick(const SnapElementNode *chain, size_t count, SnapRect window, double min_side,
                      double body_margin);

/* Index of the first (topmost; list is front to back) non-empty window whose
 * frame contains p (left/top edges inside, right/bottom outside), or -1. */
int snap_window_hit(const SnapWindowInfo *list, size_t count, SnapPoint p);

typedef enum {
    SNAP_FILTER_SKIP,          /* not pickable */
    SNAP_FILTER_KEEP,          /* a normal pickable window */
    SNAP_FILTER_SYSTEM_LAYER   /* above normal and screen-sized: skipped, or the Dock bar */
} SnapWindowFilter;

/* Whether a listed window is pickable, from its OS level numbers. pinned
 * (app-supplied, always pickable) bypasses the screen-saver level and system
 * layer rules; a fully transparent window is skipped either way. */
SnapWindowFilter snap_window_filter(long layer, long normal_level, long screen_saver_level,
                                    double alpha, int covers_display, int pinned);

/* 1 when id is one of the count ids. */
int snap_window_id_in(const uint32_t *ids, size_t count, uint32_t id);

/* Alpha above this counts as window content when trimming a window capture. */
#define SNAP_TRIM_ALPHA_MIN 8

/* Tight crop of a single-window capture (pixels, origin top-left), 4 bytes
 * per pixel with alpha at byte 3, rows row_stride bytes apart. A pixel is
 * empty when its alpha is <= threshold or, when the opaque image corners
 * (at least one; transparent ones aside) are all one colour — a square
 * backdrop behind rounded corners — when it matches that colour. Drops empty straight
 * margins, then edge rows/columns whose content spans less than half the
 * widest one (a popover's arrow). A backdrop covering two whole opposite
 * edges is the window's own bands (a letterbox), not a backdrop. *radius (may be NULL;
 * only meaningful when *keyed) gets the corner
 * radius estimated from the empty run along each corner's diagonal, and
 * *keyed whether the corner colour counted as empty (the caller must then
 * mask the corners itself). 0 when nothing is visible. */
int snap_shape_trim(const uint8_t *pixels, size_t row_stride, int32_t width, int32_t height,
                    uint8_t threshold, SnapPixelRect *out, int32_t *radius, int *keyed);

/* 1 when up is within threshold points of down. */
int snap_is_click(SnapPoint down, SnapPoint up, double threshold);

#ifdef __cplusplus
}
#endif

#endif
