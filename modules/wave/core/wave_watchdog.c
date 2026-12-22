// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "wave_watchdog.h"

void wave_watchdog_reset(WaveWatchdog *w)
{
    w->armed = 0;
    w->last_io = 0;
    w->io_since = 0;
    w->bins_since = 0;
    w->silent_since = 0;
    w->silent_restarted = 0;
    w->restarts = 0;
}

WaveWatchdogAction wave_watchdog_tick(WaveWatchdog *w, const WaveWatchdogInput *in)
{
    int io_moved, silent_playing;

    if (!in->running) {
        /* Starting or stopped: re-arm when it runs again, keep the budgets. */
        w->armed = 0;
        return WAVE_WD_NONE;
    }
    if (!w->armed) {
        w->armed = 1;
        w->last_io = in->io_count;
        w->io_since = in->now_ns;
        w->bins_since = in->now_ns;
        w->silent_since = 0;
        return WAVE_WD_NONE;
    }

    io_moved = in->io_count != w->last_io;
    if (io_moved) {
        w->last_io = in->io_count;
        w->io_since = in->now_ns;
    }
    if (in->bins > 0)
        w->bins_since = in->now_ns;
    if (io_moved && in->bins > 0)
        w->restarts = 0;   /* delivering again: full stall budget */

    silent_playing = in->silent && in->output_running;
    if (!in->silent)
        w->silent_restarted = 0;   /* audio seen: the silence rule may fire again later */
    if (!silent_playing)
        w->silent_since = 0;
    else if (w->silent_since == 0)
        w->silent_since = in->now_ns;

    /* Stalls are real faults: restart, and give up after the budget. */
    if (in->now_ns - w->io_since >= WAVE_WD_STALL_NS || in->now_ns - w->bins_since >= WAVE_WD_STALL_NS) {
        w->armed = 0;
        if (w->restarts >= WAVE_WD_MAX_RESTARTS)
            return WAVE_WD_GIVE_UP;
        w->restarts++;
        return WAVE_WD_RESTART;
    }
    /* Silence while output runs: one restart per streak, never a give-up. */
    if (w->silent_since && !w->silent_restarted && in->now_ns - w->silent_since >= WAVE_WD_SILENT_NS) {
        w->armed = 0;
        w->silent_restarted = 1;
        return WAVE_WD_RESTART;
    }
    return WAVE_WD_NONE;
}
