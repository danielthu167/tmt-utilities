// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/*
 * What the capture overlay highlights and what it captures, as one rule so the two cannot
 * differ. Coordinates are virtual-screen pixels (the app is per-monitor DPI aware, so one
 * point is one pixel). No Win32 types: tested on every OS.
 */
#ifndef TMT_SNAP_OVERLAY_LOGIC_H
#define TMT_SNAP_OVERLAY_LOGIC_H

#include "snap_geometry.h"
#include "snap_window.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint32_t id;
    SnapRect frame;   /* position and size in virtual-screen pixels */
} SnapMonitorInfo;

typedef enum {
    SNAP_PICK_NONE = 0,   /* nothing usable (empty drag, no monitor) */
    SNAP_PICK_AREA,       /* a dragged region */
    SNAP_PICK_WINDOW,     /* a clicked window */
    SNAP_PICK_DISPLAY     /* a click on the bare desktop: the whole monitor */
} SnapPickKind;

typedef struct {
    SnapPickKind kind;
    uint32_t window_id;     /* SNAP_PICK_WINDOW */
    uint32_t monitor_id;
    SnapRect source;        /* the region to capture, virtual-screen pixels */
    SnapPixelRect pixels;   /* the same region, size in pixels */
} SnapPick;

/* Index of the monitor containing p, else the nearest one; -1 when there is none. */
int snap_overlay_monitor_at(const SnapMonitorInfo *monitors, size_t count, SnapPoint p);

/* The region under the pointer when nothing is dragged: the hit window clipped to its
 * monitor, or that monitor. *window_id is the window, or 0 for a monitor. */
SnapRect snap_overlay_hover(const SnapWindowInfo *windows, size_t window_count,
                            const SnapMonitorInfo *monitors, size_t monitor_count,
                            SnapPoint p, uint32_t *window_id);

/* The capture for a press at `down` and a release at `up`: a click (snap_is_click) captures
 * exactly snap_overlay_hover, a drag captures the dragged rectangle (a square when square != 0,
 * see snap_rect_from_drag) clipped to the monitor of `down`. */
SnapPick snap_overlay_resolve(const SnapWindowInfo *windows, size_t window_count,
                              const SnapMonitorInfo *monitors, size_t monitor_count,
                              SnapPoint down, SnapPoint up, int square);

#ifdef __cplusplus
}
#endif

#endif
