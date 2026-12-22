// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "snap_overlay_logic.h"
#include "test_util.h"

int main(void)
{
    /* Two monitors side by side; the second is taller and starts above the first. */
    SnapMonitorInfo mon[2] = { { 1, { 0, 0, 1920, 1080 } }, { 2, { 1920, -200, 1280, 1280 } } };
    SnapWindowInfo win[2] = {
        { 10, { 100, 100, 400, 300 }, 1, 0, 0 },          /* front */
        { 11, { 1800, 50, 400, 300 }, 2, 0, 0 }           /* straddles both monitors */
    };
    SnapPick pick;
    SnapRect r;
    uint32_t id = 99;

    CHECK(snap_overlay_monitor_at(mon, 2, (SnapPoint){ 10, 10 }) == 0);
    CHECK(snap_overlay_monitor_at(mon, 2, (SnapPoint){ 2000, -100 }) == 1);
    CHECK(snap_overlay_monitor_at(mon, 2, (SnapPoint){ -50, 500 }) == 0);       /* nearest */
    CHECK(snap_overlay_monitor_at(mon, 2, (SnapPoint){ 3300, 500 }) == 1);
    CHECK(snap_overlay_monitor_at(mon, 0, (SnapPoint){ 0, 0 }) == -1);

    /* Hover: a window, a window clipped to its monitor, the bare desktop. */
    r = snap_overlay_hover(win, 2, mon, 2, (SnapPoint){ 150, 150 }, &id);
    CHECK(id == 10 && r.x == 100 && r.w == 400);
    r = snap_overlay_hover(win, 2, mon, 2, (SnapPoint){ 1850, 100 }, &id);
    CHECK(id == 11 && r.x == 1800 && r.w == 120);                               /* clipped at 1920 */
    r = snap_overlay_hover(win, 2, mon, 2, (SnapPoint){ 900, 900 }, &id);
    CHECK(id == 0 && r.w == 1920 && r.h == 1080);

    /* A click captures exactly what hover showed. */
    pick = snap_overlay_resolve(win, 2, mon, 2, (SnapPoint){ 150, 150 }, (SnapPoint){ 151, 150 }, 0);
    CHECK(pick.kind == SNAP_PICK_WINDOW && pick.window_id == 10 && pick.monitor_id == 1);
    r = snap_overlay_hover(win, 2, mon, 2, (SnapPoint){ 151, 150 }, &id);
    CHECK(pick.source.x == r.x && pick.source.w == r.w && pick.pixels.w == 400 && pick.pixels.h == 300);
    pick = snap_overlay_resolve(win, 2, mon, 2, (SnapPoint){ 900, 900 }, (SnapPoint){ 900, 900 }, 0);
    CHECK(pick.kind == SNAP_PICK_DISPLAY && pick.pixels.w == 1920);

    /* A drag is clipped to the monitor where it started; either direction works. */
    pick = snap_overlay_resolve(win, 2, mon, 2, (SnapPoint){ 600, 400 }, (SnapPoint){ 200, 100 }, 0);
    CHECK(pick.kind == SNAP_PICK_AREA && pick.pixels.x == 200 && pick.pixels.y == 100 &&
          pick.pixels.w == 400 && pick.pixels.h == 300);
    pick = snap_overlay_resolve(win, 2, mon, 2, (SnapPoint){ 1800, 500 }, (SnapPoint){ 2400, 700 }, 0);
    CHECK(pick.kind == SNAP_PICK_AREA && pick.monitor_id == 1 && pick.pixels.w == 120);

    /* Shift: a square on the shorter edge, anchored where the drag started. */
    pick = snap_overlay_resolve(win, 2, mon, 2, (SnapPoint){ 600, 400 }, (SnapPoint){ 200, 200 }, 1);
    CHECK(pick.kind == SNAP_PICK_AREA && pick.pixels.x == 400 && pick.pixels.y == 200 &&
          pick.pixels.w == 200 && pick.pixels.h == 200);

    /* Nothing to capture without monitors. */
    pick = snap_overlay_resolve(win, 2, mon, 0, (SnapPoint){ 1, 1 }, (SnapPoint){ 90, 90 }, 0);
    CHECK(pick.kind == SNAP_PICK_NONE);
    return g_test_failures ? 1 : 0;
}
