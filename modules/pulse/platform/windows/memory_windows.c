// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/*
 * Memory from GlobalMemoryStatusEx: used = total - available. Windows has
 * no macOS-style pressure figure; pressure mirrors used so the shared
 * snapshot stays well defined (the Windows UI does not offer that mode).
 */
#include "platform_windows.h"
#include "metrics_calc.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

MonitorResult pulse_win_memory_get_stats(MemoryStats *stats)
{
    MEMORYSTATUSEX ms;
    MonitorResult r;

    ms.dwLength = sizeof(ms);
    if (!GlobalMemoryStatusEx(&ms))
        return MONITOR_ERROR;

    r = pulse_memory_from_used(ms.ullTotalPhys, ms.ullTotalPhys - ms.ullAvailPhys, stats);
    if (r == MONITOR_OK)
        stats->pressure_percent = pulse_memory_pressure_percent(stats->total_bytes, stats->used_bytes);
    return r;
}
