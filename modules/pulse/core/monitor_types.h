// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/*
 * TMT Pulse - shared data model.
 *
 * Pure C99. Must not include any platform/UI header (AppKit, Foundation,
 * Win32, ...). Everything platform specific lives behind MonitorBackend.
 */
#ifndef TMT_PULSE_MONITOR_TYPES_H
#define TMT_PULSE_MONITOR_TYPES_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    MONITOR_OK = 0,
    MONITOR_UNAVAILABLE,
    MONITOR_ERROR
} MonitorResult;

/* All usage values are percentages in [0, 100] of the whole machine. */
typedef struct {
    double total_usage;
    double user_usage;
    double system_usage;
    double idle_usage;
} CPUStats;

typedef struct {
    uint64_t total_bytes;
    uint64_t used_bytes;
    uint64_t available_bytes;
    double usage_percent;
    /* Share of RAM that cannot be reclaimed quickly (see metrics_calc.h). */
    double pressure_percent;
} MemoryStats;

typedef struct {
    /* Monotonic byte counters summed over the selected interfaces. */
    uint64_t rx_bytes_total;
    uint64_t tx_bytes_total;

    /* Filled by the core (monitor.c) from counter deltas. */
    double rx_bytes_per_sec;
    double tx_bytes_per_sec;
} NetworkStats;

typedef struct {
    double temperature_celsius;
    int available;
} TemperatureStats;

/* Per-metric result of the last sample, so the UI can show "--" on failure. */
typedef struct {
    MonitorResult cpu;
    MonitorResult memory;
    MonitorResult network;
    MonitorResult temperature;
} MonitorStatus;

typedef struct {
    CPUStats cpu;
    MemoryStats memory;
    NetworkStats network;
    TemperatureStats temperature;
    MonitorStatus status;
} MonitorSnapshot;

/*
 * Platform backend. Every function must be:
 *   - non-blocking in practice (a few microseconds of syscalls),
 *   - allocation free in the steady state,
 *   - called only from the single sampling worker.
 * Backends may keep private delta state (previous CPU ticks etc.) because
 * they are only ever driven by that one worker.
 */
typedef struct {
    MonitorResult (*cpu_get_stats)(CPUStats *stats);
    MonitorResult (*memory_get_stats)(MemoryStats *stats);
    /* Only rx/tx_bytes_total are required; rates are computed by the core. */
    MonitorResult (*network_get_stats)(NetworkStats *stats);
    MonitorResult (*temperature_get_cpu)(TemperatureStats *stats);
    /* Monotonic clock in nanoseconds (never wall clock). */
    uint64_t (*monotonic_ns)(void);
} MonitorBackend;

#ifdef __cplusplus
}
#endif

#endif
