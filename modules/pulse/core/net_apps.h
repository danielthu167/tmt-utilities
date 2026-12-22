// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/*
 * TMT Pulse - per-app network table: cumulative byte counters -> rates and
 * top-N ranking.
 *
 * Pure C99, no OS headers. Driven through a PulseNetAppSource callback struct
 * so platform code supplies cumulative per-app counters and tests can supply
 * a fake source. Fixed capacity; sampling never allocates.
 */
#ifndef TMT_PULSE_NET_APPS_H
#define TMT_PULSE_NET_APPS_H

#include "monitor_types.h"

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define PULSE_NETAPPS_MAX 256
#define PULSE_NETAPPS_MAX_TOP 8

/* Cumulative bytes per app (key_pid = responsible pid) as reported by the
 * platform. Counters normally only grow; a decrease re-baselines the app. */
typedef struct {
    int32_t  key_pid;
    uint64_t rx_bytes;
    uint64_t tx_bytes;
} PulseNetAppCounters;

/* Ranked result handed to the UI. */
typedef struct {
    int32_t pid;
    double  rx_bytes_per_sec;
    double  tx_bytes_per_sec;
} PulseNetAppEntry;

typedef struct {
    /* Fill up to `capacity` counters, one per app, order irrelevant. Return
     * the number written, or -1 when unavailable. */
    long     (*list)(void *ctx, PulseNetAppCounters *out, size_t capacity);
    uint64_t (*monotonic_ns)(void *ctx);
    void *ctx;
} PulseNetAppSource;

typedef struct PulseNetAppTable PulseNetAppTable;

PulseNetAppTable *net_apps_create(const PulseNetAppSource *source);
void net_apps_destroy(PulseNetAppTable *table);

/* Drops every baseline: the next sample reports no rates. */
void net_apps_reset(PulseNetAppTable *table);

/* top_n is clamped to PULSE_NETAPPS_MAX_TOP. Every listed app that has had a
 * non-zero rate since it got its slot is ranked, at 0 B/s when idle; order is
 * rx + tx rate descending, then most recent activity. Apps never active are
 * left out; an app drops out when displaced or when absent for 2 samples.
 * Returns MONITOR_UNAVAILABLE (and *out_count 0) when the source is. */
MonitorResult net_apps_sample(PulseNetAppTable *table, PulseNetAppEntry *out,
                              size_t top_n, size_t *out_count);

#ifdef __cplusplus
}
#endif

#endif
