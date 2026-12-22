// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/*
 * Decides when a running system-audio capture has stopped delivering and must
 * be restarted (e.g. after the Mac wakes from sleep). Pure C99: the caller
 * feeds plain values once per UI tick; no OS types, no allocation.
 */
#ifndef TMT_WAVE_WATCHDOG_H
#define TMT_WAVE_WATCHDOG_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The audio callback stopped firing (it fires even for silence). */
#define WAVE_WD_STALL_NS 3000000000ull
/* Callbacks fire but deliver only silence while another app runs output. That
 * is ambiguous (a call app idling, or permission denied), so it restarts at
 * most once per silent streak and never gives up; audio re-arms it. */
#define WAVE_WD_SILENT_NS 5000000000ull
/* Stall restarts in a row without recovery before giving up. */
#define WAVE_WD_MAX_RESTARTS 3u

typedef enum {
    WAVE_WD_NONE = 0,
    WAVE_WD_RESTART,
    WAVE_WD_GIVE_UP
} WaveWatchdogAction;

typedef struct {
    int running;          /* capture reports it is running */
    uint64_t io_count;    /* audio callbacks so far (monotonic counter) */
    size_t bins;          /* bins read this tick */
    int silent;           /* meter is silent */
    int output_running;   /* another process is playing audio */
    uint64_t now_ns;      /* monotonic clock */
} WaveWatchdogInput;

typedef struct {
    int armed;
    uint64_t last_io;
    uint64_t io_since;
    uint64_t bins_since;
    uint64_t silent_since;   /* 0 when not silent-while-playing */
    int silent_restarted;    /* this silent streak already caused its one restart */
    unsigned restarts;       /* stall restarts without recovery */
} WaveWatchdog;

void wave_watchdog_reset(WaveWatchdog *w);
WaveWatchdogAction wave_watchdog_tick(WaveWatchdog *w, const WaveWatchdogInput *in);

#ifdef __cplusplus
}
#endif

#endif
