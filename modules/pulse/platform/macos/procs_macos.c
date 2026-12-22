// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/*
 * Per-process source via libproc. pid list from proc_listallpids (static
 * buffer, grown by +25% only when the live process count outgrows it);
 * per-pid counters from proc_pid_rusage(RUSAGE_INFO_V2). Pids that fail
 * (EPERM for another user's process, ESRCH for one that just exited) are
 * skipped silently -- normal, not an error.
 *
 * On Apple Silicon, ri_user_time/ri_system_time are mach absolute-time
 * ticks, not nanoseconds (about 41.6x off at the default 125/3 timebase),
 * so they are converted through mach_timebase_info like any other mach
 * time value.
 */
#include "pulse_procs.h"

#include <libproc.h>
#include <mach/mach_time.h>
#include <stdlib.h>
#include <sys/sysctl.h>
#include <sys/types.h>
#include <time.h>

/* Static, unlocked buffer: safe only because PulseProcSource.list() (like
 * every other backend/source function in this codebase) is driven solely by
 * the single sampling worker -- see pulse_sampler.h / sampler_macos.c. */
static pid_t *g_pids = NULL;
static size_t g_pids_cap = 0;

static double g_ns_per_tick = 0.0;

static double ns_per_tick(void)
{
    if (g_ns_per_tick == 0.0) {
        mach_timebase_info_data_t info = { 1, 1 };
        mach_timebase_info(&info);
        g_ns_per_tick = (double)info.numer / (double)info.denom;
    }
    return g_ns_per_tick;
}

/* Grows the static pid buffer to at least `needed` entries (+25%). Returns
 * 0 on allocation failure (buffer left unchanged). */
static int grow_pids(size_t needed)
{
    size_t grown = needed + needed / 4;
    pid_t *p;

    if (grown < needed)
        grown = needed;
    p = (pid_t *)realloc(g_pids, grown * sizeof(pid_t));
    if (!p)
        return 0;
    g_pids = p;
    g_pids_cap = grown;
    return 1;
}

static long procs_list(void *ctx, PulseProcRaw *raws, size_t capacity)
{
    int needed, actual;
    size_t i, filled = 0;
    double scale;

    (void)ctx;

    needed = proc_listallpids(NULL, 0);
    if (needed <= 0)
        return -1;

    if ((size_t)needed > g_pids_cap && !grow_pids((size_t)needed))
        return -1;

    actual = proc_listallpids(g_pids, (int)(g_pids_cap * sizeof(pid_t)));
    if (actual <= 0)
        return -1;
    if ((size_t)actual > g_pids_cap)
        actual = (int)g_pids_cap; /* defensive: kernel reported more than the buffer holds */

    scale = ns_per_tick();

    for (i = 0; i < (size_t)actual; i++) {
        struct rusage_info_v2 ri;
        pid_t pid = g_pids[i];

        if (proc_pid_rusage(pid, RUSAGE_INFO_V2, (rusage_info_t *)&ri) != 0)
            continue; /* EPERM/ESRCH: skip silently */

        if (filled < capacity) {
            raws[filled].pid = (int32_t)pid;
            raws[filled].cpu_time_ns = (uint64_t)((double)(ri.ri_user_time + ri.ri_system_time) * scale);
            raws[filled].resident_bytes = ri.ri_phys_footprint;
        }
        filled++;
    }

    return (long)filled;
}

static uint64_t procs_monotonic_ns(void *ctx)
{
    (void)ctx;
    /* Same clock as the sampler backend (platform_macos.c): monotonic,
     * pauses during sleep. */
    return clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
}

static unsigned procs_cpu_count(void *ctx)
{
    static unsigned g_ncpu = 0;

    (void)ctx;
    if (g_ncpu == 0) {
        int n = 0;
        size_t len = sizeof(n);
        if (sysctlbyname("hw.logicalcpu", &n, &len, NULL, 0) == 0 && n > 0)
            g_ncpu = (unsigned)n;
        else
            g_ncpu = 1;
    }
    return g_ncpu;
}

static const PulseProcSource g_source = { procs_list, procs_monotonic_ns, procs_cpu_count, NULL };

const PulseProcSource *pulse_procs_source(void)
{
    return &g_source;
}
