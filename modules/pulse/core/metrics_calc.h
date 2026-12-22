// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/*
 * Pure metric math shared by all platforms (no OS headers).
 */
#ifndef TMT_PULSE_METRICS_CALC_H
#define TMT_PULSE_METRICS_CALC_H

#include "monitor_types.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Tick/time deltas since the previous sample. "system" must exclude idle
 * (on Windows: kernel - idle). Returns MONITOR_UNAVAILABLE when all are 0. */
MonitorResult pulse_cpu_from_delta(uint64_t user, uint64_t system, uint64_t idle, CPUStats *out);

/* Fills total/used/available/percent. used is clamped to total. */
MonitorResult pulse_memory_from_used(uint64_t total_bytes, uint64_t used_bytes, MemoryStats *out);

/* Memory pressure: share of RAM the OS cannot reclaim quickly (macOS:
 * wired + compressed, the same basis Activity Monitor and iStat use).
 * Clamped to 0..100; 0 when total is 0. */
double pulse_memory_pressure_percent(uint64_t total_bytes, uint64_t pressure_bytes);

#ifdef __cplusplus
}
#endif

#endif
