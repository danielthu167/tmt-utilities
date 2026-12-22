// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "proc_table.h"

#include <stdlib.h>

struct PulseProcTable {
    PulseProcSource source;

    /* Raw counters for the previous and current sample, swapped each round
     * (no copy). Both buffers always share the same capacity. */
    PulseProcRaw *prev;
    PulseProcRaw *cur;
    size_t capacity;
    size_t prev_count;
    uint64_t prev_ns;
};

static int cmp_raw_by_pid(const void *a, const void *b)
{
    int32_t pa = ((const PulseProcRaw *)a)->pid;
    int32_t pb = ((const PulseProcRaw *)b)->pid;
    if (pa < pb) return -1;
    if (pa > pb) return 1;
    return 0;
}

PulseProcTable *proc_table_create(const PulseProcSource *source, size_t initial_capacity)
{
    PulseProcTable *table;

    if (!source)
        return NULL;
    if (initial_capacity < 1)
        initial_capacity = 1;

    table = (PulseProcTable *)calloc(1, sizeof(*table));
    if (!table)
        return NULL;

    table->source = *source;
    table->capacity = initial_capacity;
    table->prev = (PulseProcRaw *)malloc(initial_capacity * sizeof(PulseProcRaw));
    table->cur = (PulseProcRaw *)malloc(initial_capacity * sizeof(PulseProcRaw));
    if (!table->prev || !table->cur) {
        free(table->prev);
        free(table->cur);
        free(table);
        return NULL;
    }
    table->prev_count = 0;
    table->prev_ns = 0;
    return table;
}

void proc_table_destroy(PulseProcTable *table)
{
    if (!table)
        return;
    free(table->prev);
    free(table->cur);
    free(table);
}

void proc_table_reset(PulseProcTable *table)
{
    if (!table)
        return;
    table->prev_count = 0;
    table->prev_ns = 0;
}

/* Grows both raw buffers to `needed_capacity`. Returns 0 on allocation
 * failure (table is left unchanged). */
static int proc_table_grow(PulseProcTable *table, size_t needed_capacity)
{
    PulseProcRaw *new_prev = (PulseProcRaw *)realloc(table->prev, needed_capacity * sizeof(PulseProcRaw));
    PulseProcRaw *new_cur;

    if (!new_prev)
        return 0;
    table->prev = new_prev;

    new_cur = (PulseProcRaw *)realloc(table->cur, needed_capacity * sizeof(PulseProcRaw));
    if (!new_cur)
        return 0;   /* prev may now be larger than capacity: intentional and safe (only capacity is used) */
    table->cur = new_cur;

    table->capacity = needed_capacity;
    return 1;
}

/* Ranking helper for the top-N partial insertion: true when `cand` should
 * rank ahead of `other` (higher metric, ties broken by lower pid). */
static int entry_ranks_higher(PulseProcSort sort, const PulseProcEntry *cand, const PulseProcEntry *other)
{
    double cv, ov;

    if (sort == PULSE_PROC_SORT_MEMORY) {
        cv = (double)cand->resident_bytes;
        ov = (double)other->resident_bytes;
    } else {
        cv = cand->cpu_percent;
        ov = other->cpu_percent;
    }
    if (cv != ov)
        return cv > ov;
    return cand->pid < other->pid;
}

/* Partial top-N insertion into out[0..*filled), sorted best-first by `sort`. */
static void top_insert(PulseProcSort sort, PulseProcEntry *out, size_t *filled, size_t top_n,
                       const PulseProcEntry *cand)
{
    size_t pos;

    if (top_n == 0)
        return;
    if (*filled < top_n) {
        pos = (*filled)++;
    } else if (entry_ranks_higher(sort, cand, &out[*filled - 1])) {
        pos = *filled - 1;
    } else {
        return;
    }
    while (pos > 0 && entry_ranks_higher(sort, cand, &out[pos - 1])) {
        out[pos] = out[pos - 1];
        pos--;
    }
    out[pos] = *cand;
}

/* One sample ranked into out_a by sort_a and, when out_b is set, into out_b by memory. */
static MonitorResult sample_ranked(PulseProcTable *table,
                                   PulseProcSort sort_a, PulseProcEntry *out_a, size_t *count_a,
                                   PulseProcEntry *out_b, size_t *count_b, size_t top_n)
{
    long n;
    size_t cur_count;
    uint64_t now_ns;
    uint64_t dt_ns;
    unsigned ncpu;
    size_t filled_a = 0, filled_b = 0;
    size_t i, j;

    if (count_a)
        *count_a = 0;
    if (count_b)
        *count_b = 0;
    if (!table)
        return MONITOR_ERROR;
    if (top_n > PULSE_PROCS_MAX_TOP)
        top_n = PULSE_PROCS_MAX_TOP;

    n = table->source.list(table->source.ctx, table->cur, table->capacity);
    if (n < 0)
        return MONITOR_UNAVAILABLE;

    if ((size_t)n > table->capacity) {
        size_t needed = (size_t)n;
        size_t grown = needed + needed / 4;
        if (grown < needed)
            grown = needed;
        if (!proc_table_grow(table, grown))
            return MONITOR_ERROR;
        n = table->source.list(table->source.ctx, table->cur, table->capacity);
        if (n < 0)
            return MONITOR_UNAVAILABLE;
        if ((size_t)n > table->capacity)
            n = (long)table->capacity;   /* defensive: source misbehaved on retry */
    }
    cur_count = (size_t)n;

    qsort(table->cur, cur_count, sizeof(PulseProcRaw), cmp_raw_by_pid);

    now_ns = table->source.monotonic_ns(table->source.ctx);
    ncpu = table->source.cpu_count(table->source.ctx);
    if (ncpu == 0)
        ncpu = 1;

    dt_ns = (now_ns > table->prev_ns) ? (now_ns - table->prev_ns) : 0;

    j = 0;
    i = 0;
    for (; j < cur_count; j++) {
        PulseProcEntry cand;
        const PulseProcRaw *cur_raw = &table->cur[j];

        cand.pid = cur_raw->pid;
        cand.resident_bytes = cur_raw->resident_bytes;
        cand.cpu_percent = 0.0;

        while (i < table->prev_count && table->prev[i].pid < cur_raw->pid)
            i++;
        if (i < table->prev_count && table->prev[i].pid == cur_raw->pid && dt_ns > 0) {
            const PulseProcRaw *prev_raw = &table->prev[i];
            if (cur_raw->cpu_time_ns >= prev_raw->cpu_time_ns) {
                uint64_t dcpu = cur_raw->cpu_time_ns - prev_raw->cpu_time_ns;
                double pct = 100.0 * (double)dcpu / ((double)dt_ns * (double)ncpu);
                if (pct < 0.0) pct = 0.0;
                if (pct > 100.0) pct = 100.0;
                cand.cpu_percent = pct;
            }
        }

        top_insert(sort_a, out_a, &filled_a, top_n, &cand);
        if (out_b)
            top_insert(PULSE_PROC_SORT_MEMORY, out_b, &filled_b, top_n, &cand);
    }

    /* Swap prev/cur buffers (no copy): cur (just filled and sorted) becomes
     * the baseline for the next sample. */
    {
        PulseProcRaw *tmp = table->prev;
        table->prev = table->cur;
        table->cur = tmp;
    }
    table->prev_count = cur_count;
    table->prev_ns = now_ns;

    if (count_a)
        *count_a = filled_a;
    if (count_b)
        *count_b = filled_b;
    return MONITOR_OK;
}

MonitorResult proc_table_sample(PulseProcTable *table, PulseProcSort sort,
                                 PulseProcEntry *out, size_t top_n, size_t *out_count)
{
    return sample_ranked(table, sort, out, out_count, NULL, NULL, top_n);
}

MonitorResult proc_table_sample_both(PulseProcTable *table,
                                     PulseProcEntry *by_cpu, size_t *cpu_count,
                                     PulseProcEntry *by_memory, size_t *memory_count,
                                     size_t top_n)
{
    if (!by_cpu || !by_memory) {
        if (cpu_count)
            *cpu_count = 0;
        if (memory_count)
            *memory_count = 0;
        return MONITOR_ERROR;
    }
    return sample_ranked(table, PULSE_PROC_SORT_CPU, by_cpu, cpu_count, by_memory, memory_count, top_n);
}
