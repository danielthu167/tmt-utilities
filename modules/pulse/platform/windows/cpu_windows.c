// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/*
 * CPU usage from GetSystemTimes (machine-wide, all cores). The first call
 * only stores a baseline and reports unavailable.
 */
#include "platform_windows.h"
#include "calc_windows.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

static PulseWinCpuTimes g_prev;
static int g_has_prev = 0;

static uint64_t filetime_u64(FILETIME ft)
{
    return ((uint64_t)ft.dwHighDateTime << 32) | ft.dwLowDateTime;
}

MonitorResult pulse_win_cpu_get_stats(CPUStats *stats)
{
    FILETIME idle, kernel, user;
    PulseWinCpuTimes cur;
    MonitorResult r;

    if (!GetSystemTimes(&idle, &kernel, &user))
        return MONITOR_ERROR;

    cur.idle = filetime_u64(idle);
    cur.kernel = filetime_u64(kernel);
    cur.user = filetime_u64(user);

    r = g_has_prev ? pulse_win_cpu_from_times(&g_prev, &cur, stats) : MONITOR_UNAVAILABLE;
    g_prev = cur;
    g_has_prev = 1;
    return r;
}
