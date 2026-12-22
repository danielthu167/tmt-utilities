// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/*
 * Internal Windows backend functions. All are driven only by the single
 * sampling worker, so their static delta state needs no locking.
 */
#ifndef TMT_PULSE_PLATFORM_WINDOWS_H
#define TMT_PULSE_PLATFORM_WINDOWS_H

#include "monitor_types.h"

MonitorResult pulse_win_cpu_get_stats(CPUStats *stats);
MonitorResult pulse_win_memory_get_stats(MemoryStats *stats);
MonitorResult pulse_win_network_get_stats(NetworkStats *stats);
MonitorResult pulse_win_temperature_get_cpu(TemperatureStats *stats);

#endif
