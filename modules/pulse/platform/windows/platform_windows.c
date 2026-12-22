// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "pulse_platform.h"
#include "platform_windows.h"
#include "calc_windows.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

/* QueryPerformanceCounter: monotonic, unaffected by wall-clock changes. */
static uint64_t monotonic_ns(void)
{
    static uint64_t frequency = 0;
    LARGE_INTEGER now;

    if (frequency == 0) {
        LARGE_INTEGER f;
        QueryPerformanceFrequency(&f); /* never fails on XP and later */
        frequency = (uint64_t)f.QuadPart;
    }
    QueryPerformanceCounter(&now);
    return pulse_win_ticks_to_ns((uint64_t)now.QuadPart, frequency);
}

static const MonitorBackend g_backend = {
    pulse_win_cpu_get_stats,
    pulse_win_memory_get_stats,
    pulse_win_network_get_stats,
    pulse_win_temperature_get_cpu,
    monotonic_ns
};

const MonitorBackend *pulse_platform_backend(void)
{
    return &g_backend;
}
