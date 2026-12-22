// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "wave_watchdog.h"
#include "test_util.h"

#define MS 1000000ull

/* One tick at time t (ms). io advances by `io_step`, `bins` read, flags as given. */
static WaveWatchdogAction tick(WaveWatchdog *w, uint64_t *io, unsigned io_step, size_t bins,
                               int silent, int output, uint64_t t_ms)
{
    WaveWatchdogInput in;
    *io += io_step;
    in.running = 1;
    in.io_count = *io;
    in.bins = bins;
    in.silent = silent;
    in.output_running = output;
    in.now_ns = t_ms * MS;
    return wave_watchdog_tick(w, &in);
}

int main(void)
{
    WaveWatchdog w;
    WaveWatchdogInput idle = { 0, 0, 0, 0, 0, 0 };
    uint64_t io = 0, t;
    WaveWatchdogAction a;

    /* healthy: callbacks and bins keep coming, music audible */
    wave_watchdog_reset(&w);
    for (t = 0; t <= 20000; t += 50)
        CHECK(tick(&w, &io, 5, 4, 0, 1, t) == WAVE_WD_NONE);

    /* nothing playing: silent bins keep coming, never a restart */
    wave_watchdog_reset(&w);
    for (t = 0; t <= 20000; t += 50)
        CHECK(tick(&w, &io, 5, 4, 1, 0, t) == WAVE_WD_NONE);

    /* callbacks stop: restart after the stall window, not before */
    wave_watchdog_reset(&w);
    CHECK(tick(&w, &io, 5, 4, 0, 1, 0) == WAVE_WD_NONE);
    CHECK(tick(&w, &io, 0, 0, 0, 1, 2900) == WAVE_WD_NONE);
    CHECK(tick(&w, &io, 0, 0, 0, 1, 3000) == WAVE_WD_RESTART);

    /* callbacks fire but no bins reach the reader: restart */
    wave_watchdog_reset(&w);
    CHECK(tick(&w, &io, 5, 4, 0, 1, 0) == WAVE_WD_NONE);
    for (t = 50; t < 3000; t += 50)
        CHECK(tick(&w, &io, 5, 0, 0, 1, t) == WAVE_WD_NONE);
    CHECK(tick(&w, &io, 5, 0, 0, 1, 3000) == WAVE_WD_RESTART);

    /* live but silent while another app plays (seen after wake): restart after 5 s */
    wave_watchdog_reset(&w);
    CHECK(tick(&w, &io, 5, 4, 1, 1, 0) == WAVE_WD_NONE);
    for (t = 50; t < 5050; t += 50)
        CHECK(tick(&w, &io, 5, 4, 1, 1, t) == WAVE_WD_NONE);
    CHECK(tick(&w, &io, 5, 4, 1, 1, 5100) == WAVE_WD_RESTART);

    /* an idle call app (output runs, silence) for a minute: one restart, never a give-up */
    wave_watchdog_reset(&w);
    {
        unsigned restarts = 0, give_ups = 0;
        for (t = 0; t <= 60000; t += 50) {
            a = tick(&w, &io, 5, 4, 1, 1, t);
            restarts += a == WAVE_WD_RESTART;
            give_ups += a == WAVE_WD_GIVE_UP;
        }
        CHECK(restarts == 1);
        CHECK(give_ups == 0);
        /* audio again, then a new silent streak may restart once more */
        CHECK(tick(&w, &io, 5, 4, 0, 1, 60050) == WAVE_WD_NONE);
        restarts = 0;
        for (t = 60100; t <= 70000; t += 50)
            restarts += tick(&w, &io, 5, 4, 1, 1, t) == WAVE_WD_RESTART;
        CHECK(restarts == 1);
    }

    /* a silent streak that ends before 5 s never restarts */
    wave_watchdog_reset(&w);
    for (t = 0; t <= 30000; t += 50)
        CHECK(tick(&w, &io, 5, 4, (t / 1000) % 8 < 4, 1, t) == WAVE_WD_NONE);

    /* not running (starting / stopped): never acts, re-arms when it runs */
    wave_watchdog_reset(&w);
    for (t = 0; t <= 10000; t += 500) {
        idle.now_ns = t * MS;
        CHECK(wave_watchdog_tick(&w, &idle) == WAVE_WD_NONE);
    }
    CHECK(tick(&w, &io, 0, 0, 0, 1, 10000) == WAVE_WD_NONE);   /* arms */
    CHECK(tick(&w, &io, 0, 0, 0, 1, 12000) == WAVE_WD_NONE);

    /* three restarts without recovery, then give up */
    wave_watchdog_reset(&w);
    t = 0;
    for (unsigned r = 0; r < WAVE_WD_MAX_RESTARTS; r++) {
        CHECK(tick(&w, &io, 0, 0, 0, 1, t) == WAVE_WD_NONE);          /* arms */
        t += 3000;
        CHECK(tick(&w, &io, 0, 0, 0, 1, t) == WAVE_WD_RESTART);
    }
    CHECK(tick(&w, &io, 0, 0, 0, 1, t) == WAVE_WD_NONE);
    t += 3000;
    CHECK(tick(&w, &io, 0, 0, 0, 1, t) == WAVE_WD_GIVE_UP);

    /* a recovery in between restores the full budget */
    wave_watchdog_reset(&w);
    t = 0;
    CHECK(tick(&w, &io, 0, 0, 0, 1, t) == WAVE_WD_NONE);
    t += 3000;
    CHECK(tick(&w, &io, 0, 0, 0, 1, t) == WAVE_WD_RESTART);
    CHECK(tick(&w, &io, 0, 0, 0, 1, t) == WAVE_WD_NONE);             /* re-arms */
    CHECK(tick(&w, &io, 5, 4, 0, 1, t + 50) == WAVE_WD_NONE);        /* recovered */
    CHECK(w.restarts == 0);
    for (unsigned r = 0; r < WAVE_WD_MAX_RESTARTS; r++) {
        t += 100;
        CHECK(tick(&w, &io, 0, 0, 0, 1, t) == WAVE_WD_NONE);
        t += 3000;
        CHECK(tick(&w, &io, 0, 0, 0, 1, t) == WAVE_WD_RESTART);
    }
    t += 100;
    CHECK(tick(&w, &io, 0, 0, 0, 1, t) == WAVE_WD_NONE);
    a = tick(&w, &io, 0, 0, 0, 1, t + 3000);
    CHECK(a == WAVE_WD_GIVE_UP);
    /* still stalled: keeps answering give-up */
    CHECK(tick(&w, &io, 0, 0, 0, 1, t + 3000) == WAVE_WD_NONE);
    CHECK(tick(&w, &io, 0, 0, 0, 1, t + 6000) == WAVE_WD_GIVE_UP);
    return TEST_RESULT();
}
