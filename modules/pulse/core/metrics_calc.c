// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "metrics_calc.h"

MonitorResult pulse_cpu_from_delta(uint64_t user, uint64_t system, uint64_t idle, CPUStats *out)
{
    uint64_t total = user + system + idle;

    if (total == 0)
        return MONITOR_UNAVAILABLE;

    out->user_usage = 100.0 * (double)user / (double)total;
    out->system_usage = 100.0 * (double)system / (double)total;
    out->idle_usage = 100.0 * (double)idle / (double)total;
    out->total_usage = out->user_usage + out->system_usage;
    return MONITOR_OK;
}

MonitorResult pulse_memory_from_used(uint64_t total_bytes, uint64_t used_bytes, MemoryStats *out)
{
    if (total_bytes == 0)
        return MONITOR_ERROR;
    if (used_bytes > total_bytes)
        used_bytes = total_bytes;

    out->total_bytes = total_bytes;
    out->used_bytes = used_bytes;
    out->available_bytes = total_bytes - used_bytes;
    out->usage_percent = 100.0 * (double)used_bytes / (double)total_bytes;
    return MONITOR_OK;
}

double pulse_memory_pressure_percent(uint64_t total_bytes, uint64_t pressure_bytes)
{
    if (total_bytes == 0)
        return 0.0;
    if (pressure_bytes > total_bytes)
        pressure_bytes = total_bytes;
    return 100.0 * (double)pressure_bytes / (double)total_bytes;
}
