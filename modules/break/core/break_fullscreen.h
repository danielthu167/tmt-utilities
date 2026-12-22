// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/* Fullscreen rule on a window list (bounds, layer, owner pid only; titles are never needed). */
#ifndef TMT_BREAK_FULLSCREEN_H
#define TMT_BREAK_FULLSCREEN_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct BreakRect {
    double x, y, w, h; /* global, top-left origin */
} BreakRect;

typedef struct BreakWindow {
    int pid;
    int layer;
    double alpha;
    BreakRect bounds;
} BreakWindow;

typedef struct BreakDisplay {
    BreakRect bounds;
    int fullscreen_space; /* 1 when the display shows a fullscreen Space right now */
} BreakDisplay;

/* What the frontmost app asks of the system (its presentation options). */
#define BREAK_APP_FULLSCREEN 1u      /* the app is in native fullscreen */
#define BREAK_APP_HIDES_MENU_BAR 2u  /* the app hides the menu bar (kiosk, slideshow, game) */

#define BREAK_FULLSCREEN_SLOP 1.0 /* points on every edge */

/* 1 when the frontmost app (pid) is fullscreen. The caller passes only the frontmost app's pid:
 * system overlays also span a display. Counts, for a window of pid with layer >= 0 and alpha > 0:
 *   - its centre lies on a display that shows a fullscreen Space (native fullscreen, which on a
 *     notch display leaves the menu bar strip uncovered);
 *   - it covers a display within the slop and either sits above normal windows (layer > 0:
 *     slideshows, captured-display games) or the app hides the menu bar.
 * app_flags with BREAK_APP_FULLSCREEN counts on its own. An ordinary window (layer 0) that
 * covers a display is not fullscreen: zoomed with an auto-hidden menu bar, or on a display
 * without a menu bar, it fills the display exactly. */
int break_fullscreen_window(const BreakWindow *wins, size_t n, int pid, unsigned app_flags,
                            const BreakDisplay *displays, size_t display_count);

#ifdef __cplusplus
}
#endif

#endif
