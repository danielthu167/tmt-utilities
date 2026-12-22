// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "break_hold.h"
#include "test_util.h"

static BreakDisplay disp(void)
{
    BreakDisplay d = { { 0, 0, 1920, 1080 }, break_hold_fullscreen_space() };
    return d;
}

static int run(int topmost, BreakRect r, int state, int autohide)
{
    BreakDisplay d = disp();
    BreakWindow w = { 42, break_hold_window_layer(topmost), 1.0, r };
    return break_hold_fullscreen(&w, 1, 42, state, autohide, &d, 1);
}

int main(void)
{
    BreakRect full = { 0, 0, 1920, 1080 };
    BreakRect small = { 100, 100, 800, 600 };
    BreakRect work = { 0, 0, 1920, 1040 };

    CHECK(break_hold_window_layer(1) == 1);
    CHECK(break_hold_window_layer(0) == 0);
    CHECK(break_hold_fullscreen_space() == 0);

    CHECK(break_hold_app_flags(0, 0) == 0);
    CHECK(break_hold_app_flags(5, 0) == 0); /* accepts notifications */
    CHECK(break_hold_app_flags(BREAK_QUNS_BUSY, 0) == BREAK_APP_FULLSCREEN);
    CHECK(break_hold_app_flags(BREAK_QUNS_RUNNING_D3D_FULL_SCREEN, 0) == BREAK_APP_FULLSCREEN);
    CHECK(break_hold_app_flags(BREAK_QUNS_PRESENTATION_MODE, 0) == BREAK_APP_FULLSCREEN);
    CHECK(break_hold_app_flags(0, 1) == BREAK_APP_HIDES_MENU_BAR);
    CHECK(break_hold_app_flags(BREAK_QUNS_BUSY, 1) == (BREAK_APP_FULLSCREEN | BREAK_APP_HIDES_MENU_BAR));

    /* Notification states count on their own, even without a window list. */
    {
        BreakDisplay d = disp();
        CHECK(break_hold_fullscreen(NULL, 0, 42, BREAK_QUNS_BUSY, 0, &d, 1) == 1);
        CHECK(break_hold_fullscreen(NULL, 0, 42, BREAK_QUNS_RUNNING_D3D_FULL_SCREEN, 0, &d, 1) == 1);
        CHECK(break_hold_fullscreen(NULL, 0, 42, BREAK_QUNS_PRESENTATION_MODE, 0, &d, 1) == 1);
        CHECK(break_hold_fullscreen(NULL, 0, 42, 5, 0, &d, 1) == 0);
        CHECK(break_hold_fullscreen(NULL, 0, 0, BREAK_QUNS_BUSY, 0, &d, 1) == 0); /* no pid */
    }

    /* Top-most borderless window covering a display. */
    CHECK(run(1, full, 5, 0) == 1);
    /* Maximized window with an auto-hide taskbar fills the display. */
    CHECK(run(0, full, 5, 1) == 1);
    /* Maximized window with a visible taskbar leaves the work area only. */
    CHECK(run(0, work, 5, 0) == 0);
    /* Normal window, and an ordinary window covering the display without auto-hide. */
    CHECK(run(0, small, 5, 0) == 0);
    CHECK(run(0, full, 5, 0) == 0);
    CHECK(run(0, small, 5, 1) == 0);

    /* A window of another process never counts. */
    {
        BreakDisplay d = disp();
        BreakWindow w = { 7, 1, 1.0, full };
        CHECK(break_hold_fullscreen(&w, 1, 42, 5, 0, &d, 1) == 0);
    }

    /* Sharing: Presentation Settings on, or the session is remotely controlled. */
    CHECK(break_hold_sharing(BREAK_QUNS_PRESENTATION_MODE, 0) == 1);
    CHECK(break_hold_sharing(5, 1) == 1);
    CHECK(break_hold_sharing(BREAK_QUNS_PRESENTATION_MODE, 1) == 1);
    CHECK(break_hold_sharing(5, 0) == 0);
    CHECK(break_hold_sharing(0, 0) == 0);
    /* A fullscreen app alone is not a shared screen. */
    CHECK(break_hold_sharing(BREAK_QUNS_BUSY, 0) == 0);
    CHECK(break_hold_sharing(BREAK_QUNS_RUNNING_D3D_FULL_SCREEN, 0) == 0);

    CHECK(break_hold_bits(0, 0, 0, 0) == 0);
    CHECK(break_hold_bits(1, 0, 0, 0) == BREAK_HOLD_MEETING);
    CHECK(break_hold_bits(0, 1, 0, 0) == BREAK_HOLD_MEETING);
    CHECK(break_hold_bits(1, 1, 0, 0) == BREAK_HOLD_MEETING);
    CHECK(break_hold_bits(0, 0, 0, 1) == BREAK_HOLD_FULLSCREEN);
    CHECK(break_hold_bits(1, 0, 0, 1) == (BREAK_HOLD_MEETING | BREAK_HOLD_FULLSCREEN));
    CHECK((break_hold_bits(1, 1, 0, 1) & BREAK_HOLD_SHARING) == 0);
    CHECK(break_hold_bits(0, 0, 1, 0) == BREAK_HOLD_SHARING);
    CHECK(break_hold_bits(1, 0, 1, 1) == (BREAK_HOLD_MEETING | BREAK_HOLD_SHARING | BREAK_HOLD_FULLSCREEN));

    return g_test_failures ? 1 : 0;
}
