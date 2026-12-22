// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "break_fullscreen.h"

static int near(double a, double b)
{
    double d = a - b;
    return d <= BREAK_FULLSCREEN_SLOP && d >= -BREAK_FULLSCREEN_SLOP;
}

static int covers(const BreakRect *w, const BreakRect *d)
{
    return near(w->x, d->x) && near(w->y, d->y) && near(w->x + w->w, d->x + d->w) &&
           near(w->y + w->h, d->y + d->h);
}

static int centre_inside(const BreakRect *w, const BreakRect *d)
{
    double cx = w->x + w->w / 2.0, cy = w->y + w->h / 2.0;
    return cx >= d->x && cx < d->x + d->w && cy >= d->y && cy < d->y + d->h;
}

int break_fullscreen_window(const BreakWindow *wins, size_t n, int pid, unsigned app_flags,
                            const BreakDisplay *displays, size_t display_count)
{
    size_t i, j;
    if (pid <= 0)
        return 0;
    if (app_flags & BREAK_APP_FULLSCREEN)
        return 1;
    if (!wins || !displays)
        return 0;
    for (i = 0; i < n; i++) {
        const BreakWindow *w = &wins[i];
        if (w->pid != pid || w->layer < 0 || !(w->alpha > 0.0))
            continue;
        for (j = 0; j < display_count; j++) {
            const BreakDisplay *d = &displays[j];
            if (d->fullscreen_space && centre_inside(&w->bounds, &d->bounds))
                return 1;
            if (covers(&w->bounds, &d->bounds) &&
                (w->layer > 0 || (app_flags & BREAK_APP_HIDES_MENU_BAR)))
                return 1;
        }
    }
    return 0;
}
