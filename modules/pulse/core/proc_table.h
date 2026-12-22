// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/*
 * TMT Pulse - per-process table: CPU/memory delta tracking and top-N ranking.
 *
 * Pure C99, no OS headers. Driven entirely through a PulseProcSource callback
 * struct so platform code supplies raw counters and tests can supply a fake
 * source. Steady-state sampling is allocation-free; the internal raw buffers
 * only grow (rarely) when the live process count outgrows them.
 */
#ifndef TMT_PULSE_PROC_TABLE_H
#define TMT_PULSE_PROC_TABLE_H

#include "monitor_types.h"

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define PULSE_PROCS_MAX_TOP 16

typedef enum { PULSE_PROC_SORT_CPU = 0, PULSE_PROC_SORT_MEMORY } PulseProcSort;

/* Raw per-pid counters as reported by the platform. */
typedef struct {
    int32_t  pid;
    uint64_t cpu_time_ns;   /* user + system, cumulative, nanoseconds */
    uint64_t resident_bytes;
} PulseProcRaw;

/* Ranked result handed to the UI. */
typedef struct {
    int32_t  pid;
    double   cpu_percent;   /* share of the whole machine, 0..100 (same scale as CPUStats) */
    uint64_t resident_bytes;
} PulseProcEntry;

typedef struct {
    /* Fill up to `capacity` raws. Return the number of processes (may exceed
     * capacity -> the table grows and retries once), or -1 when unavailable.
     * Order does not matter. */
    long     (*list)(void *ctx, PulseProcRaw *raws, size_t capacity);
    uint64_t (*monotonic_ns)(void *ctx);
    unsigned (*cpu_count)(void *ctx);
    void *ctx;
} PulseProcSource;

typedef struct PulseProcTable PulseProcTable;

PulseProcTable *proc_table_create(const PulseProcSource *source, size_t initial_capacity);
void proc_table_destroy(PulseProcTable *table);

/* Drops the CPU baseline: next sample reports cpu_percent 0 for every pid. */
void proc_table_reset(PulseProcTable *table);

/* top_n is clamped to PULSE_PROCS_MAX_TOP. Allocation-free unless the process
 * count outgrows the buffers (then grown to needed + 25%, rarely). */
MonitorResult proc_table_sample(PulseProcTable *table, PulseProcSort sort,
                                 PulseProcEntry *out, size_t top_n, size_t *out_count);

/* One sample, two rankings of the same entries: by CPU and by resident
 * memory (ties by lower pid). top_n clamped to PULSE_PROCS_MAX_TOP. */
MonitorResult proc_table_sample_both(PulseProcTable *table,
                                     PulseProcEntry *by_cpu, size_t *cpu_count,
                                     PulseProcEntry *by_memory, size_t *memory_count,
                                     size_t top_n);

#ifdef __cplusplus
}
#endif

#endif
