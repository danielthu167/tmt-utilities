// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "break_hold.h"

int break_hold_window_layer(int topmost)
{
    return topmost ? 1 : 0;
}

int break_hold_fullscreen_space(void)
{
    return 0;
}

unsigned break_hold_app_flags(int notify_state, int taskbar_autohide)
{
    unsigned flags = 0;
    if (notify_state == BREAK_QUNS_BUSY || notify_state == BREAK_QUNS_RUNNING_D3D_FULL_SCREEN ||
        notify_state == BREAK_QUNS_PRESENTATION_MODE)
        flags |= BREAK_APP_FULLSCREEN;
    if (taskbar_autohide)
        flags |= BREAK_APP_HIDES_MENU_BAR;
    return flags;
}

int break_hold_fullscreen(const BreakWindow *wins, size_t n, int pid, int notify_state,
                          int taskbar_autohide, const BreakDisplay *displays,
                          size_t display_count)
{
    return break_fullscreen_window(wins, n, pid, break_hold_app_flags(notify_state, taskbar_autohide),
                                   displays, display_count);
}

int break_hold_sharing(int notify_state, int remote_control)
{
    return notify_state == BREAK_QUNS_PRESENTATION_MODE || remote_control != 0;
}

unsigned break_hold_bits(int camera_in_use, int microphone_in_use, int sharing, int fullscreen)
{
    unsigned bits = 0;
    if (camera_in_use || microphone_in_use)
        bits |= BREAK_HOLD_MEETING;
    if (sharing)
        bits |= BREAK_HOLD_SHARING;
    if (fullscreen)
        bits |= BREAK_HOLD_FULLSCREEN;
    return bits;
}
