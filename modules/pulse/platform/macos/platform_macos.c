// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "pulse_platform.h"
#include "platform_macos.h"

#include <time.h>

/* Monotonic, not affected by wall-clock changes; pauses during sleep. */
static uint64_t monotonic_ns(void)
{
    return clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
}

static const MonitorBackend g_backend = {
    pulse_macos_cpu_get_stats,
    pulse_macos_memory_get_stats,
    pulse_macos_network_get_stats,
    pulse_macos_temperature_get_cpu,
    monotonic_ns
};

const MonitorBackend *pulse_platform_backend(void)
{
    return &g_backend;
}
