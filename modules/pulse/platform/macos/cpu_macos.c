// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/*
 * CPU usage from HOST_CPU_LOAD_INFO: aggregated ticks of all cores, so the
 * result is naturally 0-100% of the whole machine. Equivalent to summing
 * host_processor_info() per core, without a per-tick vm_deallocate.
 */
#include "platform_macos.h"
#include "metrics_calc.h"

#include <mach/mach.h>
#include <string.h>

static mach_port_t g_host = MACH_PORT_NULL;
static int g_has_prev = 0;
static natural_t g_prev[CPU_STATE_MAX];

MonitorResult pulse_macos_cpu_get_stats(CPUStats *stats)
{
    host_cpu_load_info_data_t info;
    mach_msg_type_number_t count = HOST_CPU_LOAD_INFO_COUNT;
    natural_t delta[CPU_STATE_MAX];
    int i;

    if (g_host == MACH_PORT_NULL)
        g_host = mach_host_self();

    if (host_statistics(g_host, HOST_CPU_LOAD_INFO, (host_info_t)&info, &count) != KERN_SUCCESS) {
        g_has_prev = 0;
        return MONITOR_ERROR;
    }

    if (!g_has_prev) {
        memcpy(g_prev, info.cpu_ticks, sizeof(g_prev));
        g_has_prev = 1;
        return MONITOR_UNAVAILABLE;
    }

    /* natural_t is 32-bit: unsigned subtraction stays correct across wraparound. */
    for (i = 0; i < CPU_STATE_MAX; i++)
        delta[i] = info.cpu_ticks[i] - g_prev[i];
    memcpy(g_prev, info.cpu_ticks, sizeof(g_prev));

    return pulse_cpu_from_delta((uint64_t)delta[CPU_STATE_USER] + delta[CPU_STATE_NICE],
                                delta[CPU_STATE_SYSTEM],
                                delta[CPU_STATE_IDLE],
                                stats);
}
