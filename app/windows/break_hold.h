// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/*
 * Break hold rules fed with Windows values. Portable C with no <windows.h>
 * so it is unit tested on every OS; the host passes raw Win32 results.
 */
#ifndef TMT_BREAK_HOLD_H
#define TMT_BREAK_HOLD_H

#include <stddef.h>

#include "break_fullscreen.h"
#include "break_timer.h"

#ifdef __cplusplus
extern "C" {
#endif

/* QUERY_USER_NOTIFICATION_STATE values (shellapi.h) that matter here. */
#define BREAK_QUNS_BUSY 2
#define BREAK_QUNS_RUNNING_D3D_FULL_SCREEN 3
#define BREAK_QUNS_PRESENTATION_MODE 4

/* BreakWindow.layer: 1 for a top-most window (WS_EX_TOPMOST), else 0. */
int break_hold_window_layer(int topmost);

/* BreakDisplay.fullscreen_space: Windows has no fullscreen Spaces, always 0. */
int break_hold_fullscreen_space(void);

/* BREAK_APP_FULLSCREEN for a busy / D3D fullscreen / presentation state, plus
 * BREAK_APP_HIDES_MENU_BAR when the taskbar auto-hides. */
unsigned break_hold_app_flags(int notify_state, int taskbar_autohide);

/* 1 when the foreground app (pid) is fullscreen; windows must already carry
 * layers from break_hold_window_layer and displays from the monitor list. */
int break_hold_fullscreen(const BreakWindow *wins, size_t n, int pid, int notify_state,
                          int taskbar_autohide, const BreakDisplay *displays,
                          size_t display_count);

/* 1 when the screen is being shown to someone else, by the two signals Windows
 * documents and keeps reliable:
 *  - notify_state is BREAK_QUNS_PRESENTATION_MODE: Presentation Settings are on
 *    (the user, or a presenting app, said "I am giving a presentation");
 *  - remote_control != 0: GetSystemMetrics(SM_REMOTECONTROL), the session is
 *    being watched or controlled remotely (Remote Desktop shadowing).
 * BREAK_QUNS_BUSY does not count: it is also reported for any fullscreen app.
 * Windows has no documented way to ask whether another process captures the
 * screen (Graphics Capture, desktop duplication) and a duplicated or wireless
 * display can stay on all day, so neither is used. */
int break_hold_sharing(int notify_state, int remote_control);

/* BREAK_HOLD_* bits: meeting when a camera or microphone is in use, sharing
 * (break_hold_sharing) and fullscreen as given. */
unsigned break_hold_bits(int camera_in_use, int microphone_in_use, int sharing, int fullscreen);

#ifdef __cplusplus
}
#endif

#endif
