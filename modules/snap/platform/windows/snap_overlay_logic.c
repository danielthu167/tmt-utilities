// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "snap_overlay_logic.h"

static int contains(SnapRect r, SnapPoint p)
{
    return p.x >= r.x && p.x < r.x + r.w && p.y >= r.y && p.y < r.y + r.h;
}

static double clamp_distance(double v, double lo, double hi)
{
    return v < lo ? lo - v : (v > hi ? v - hi : 0.0);
}

int snap_overlay_monitor_at(const SnapMonitorInfo *monitors, size_t count, SnapPoint p)
{
    int best = -1;
    double best_d = 0.0;
    for (size_t i = 0; i < count; i++) {
        double dx = clamp_distance(p.x, monitors[i].frame.x, monitors[i].frame.x + monitors[i].frame.w);
        double dy = clamp_distance(p.y, monitors[i].frame.y, monitors[i].frame.y + monitors[i].frame.h);
        double d = dx * dx + dy * dy;
        if (contains(monitors[i].frame, p))
            return (int)i;
        if (best < 0 || d < best_d) {
            best = (int)i;
            best_d = d;
        }
    }
    return best;
}

SnapRect snap_overlay_hover(const SnapWindowInfo *windows, size_t window_count,
                            const SnapMonitorInfo *monitors, size_t monitor_count,
                            SnapPoint p, uint32_t *window_id)
{
    SnapRect none = { 0, 0, 0, 0 };
    int m = snap_overlay_monitor_at(monitors, monitor_count, p);
    int hit;
    if (window_id)
        *window_id = 0;
    if (m < 0)
        return none;
    hit = snap_window_hit(windows, window_count, p);
    if (hit < 0)
        return monitors[m].frame;
    if (window_id)
        *window_id = windows[hit].id;
    return snap_rect_clamp(windows[hit].frame, monitors[m].frame);
}

SnapPick snap_overlay_resolve(const SnapWindowInfo *windows, size_t window_count,
                              const SnapMonitorInfo *monitors, size_t monitor_count,
                              SnapPoint down, SnapPoint up, int square)
{
    SnapPick pick = { SNAP_PICK_NONE, 0, 0, { 0, 0, 0, 0 }, { 0, 0, 0, 0 } };
    SnapRect region, bounds;
    int m;

    if (snap_is_click(down, up, SNAP_CLICK_THRESHOLD)) {
        m = snap_overlay_monitor_at(monitors, monitor_count, up);
        region = snap_overlay_hover(windows, window_count, monitors, monitor_count, up, &pick.window_id);
        pick.kind = pick.window_id ? SNAP_PICK_WINDOW : SNAP_PICK_DISPLAY;
    } else {
        m = snap_overlay_monitor_at(monitors, monitor_count, down);
        region = snap_rect_from_drag(down, up, square);
        pick.kind = SNAP_PICK_AREA;
    }
    if (m < 0) {
        pick.kind = SNAP_PICK_NONE;
        return pick;
    }
    bounds = monitors[m].frame;
    pick.monitor_id = monitors[m].id;
    if (!snap_capture_rect_for(region, bounds, 1.0, &pick.source, &pick.pixels)) {
        pick.kind = SNAP_PICK_NONE;
        pick.window_id = 0;
    }
    return pick;
}
