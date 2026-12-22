// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/*
 * TMT Pulse - hourly network usage ledger (pure C99, no OS headers).
 *
 * A fixed ring of USAGE_LEDGER_HOURS hourly buckets keyed by UTC hour
 * (unix_sec / 3600). Callers pass wall-clock seconds; byte deltas come from
 * monotonic counters via usage_ledger_feed. Allocate once, never per tick.
 */
#ifndef TMT_PULSE_USAGE_LEDGER_H
#define TMT_PULSE_USAGE_LEDGER_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define USAGE_LEDGER_HOURS (400u * 24u)

typedef struct {
    uint32_t hour;   /* unix_sec / 3600; 0 = empty slot */
    uint64_t rx;
    uint64_t tx;
} UsageBucket;

typedef struct {
    UsageBucket buckets[USAGE_LEDGER_HOURS];
    uint64_t last_rx, last_tx;
    int has_last;
    int dirty;          /* set by add, cleared by save/load */
    uint32_t revision;  /* bumped on every data change (add, load); for UI caching */
} UsageLedger;

void usage_ledger_init(UsageLedger *l);

/* Adds bytes to the bucket of unix_sec's hour; replaces an older hour that
 * shares the slot. Times before 1970-01-01 01:00 UTC are ignored. */
void usage_ledger_add(UsageLedger *l, int64_t unix_sec, uint64_t rx, uint64_t tx);

/* Adds the delta from the previous totals. The first call, and any call
 * whose totals went backwards, only sets the baseline. */
void usage_ledger_feed(UsageLedger *l, int64_t unix_sec, uint64_t rx_total, uint64_t tx_total);

/* Next feed only sets a baseline (sleep/wake, sampler restart). */
void usage_ledger_reset_baseline(UsageLedger *l);

/* Sums buckets whose hour start lies in [from_sec, to_sec). */
void usage_ledger_sum(const UsageLedger *l, int64_t from_sec, int64_t to_sec, uint64_t *rx, uint64_t *tx);

/* One pass: bin i gets buckets whose hour start lies in [edges[i], edges[i+1]).
 * edges holds bin_count + 1 ascending values; rx/tx hold bin_count and are
 * zeroed first. Edges may be uneven (calendar days across DST). */
void usage_ledger_fill_bins(const UsageLedger *l, const int64_t *edges, unsigned bin_count, uint64_t *rx, uint64_t *tx);

/* Writes non-empty buckets to path (via path + ".tmp" and rename).
 * 0 on success; clears dirty. */
int usage_ledger_save(UsageLedger *l, const char *path);

/* Replaces the ledger with the file's contents. On any error the ledger is
 * left empty and -1 is returned. The baseline is always cleared. */
int usage_ledger_load(UsageLedger *l, const char *path);

#ifdef __cplusplus
}
#endif

#endif
