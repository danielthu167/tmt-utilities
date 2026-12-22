// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/*
 * Single sampling worker. One implementation per OS:
 *   macOS   - GCD serial queue + dispatch timer (sampler_macos.c)
 *   Windows - one thread + waitable timer (sampler_windows.c)
 * The callback is always invoked on the UI thread with a copy of the
 * latest snapshot; if the UI is busy, intermediate snapshots are coalesced.
 */
#ifndef TMT_PULSE_SAMPLER_H
#define TMT_PULSE_SAMPLER_H

#include "monitor_types.h"
#include "proc_table.h"
#include "net_apps.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Lifetime: user_data is not retained. The owner must call
 * pulse_sampler_destroy() on the UI thread before user_data goes away;
 * destroy stops callbacks first, so no callback runs afterwards.
 * pulse_sampler_set_interval() may be called while the timer runs. */
typedef struct PulseSampler PulseSampler;
typedef void (*PulseSnapshotCallback)(const MonitorSnapshot *snapshot, void *user_data);
typedef void (*PulseProcsCallback)(const PulseProcEntry *by_cpu, size_t cpu_count,
                                   const PulseProcEntry *by_memory, size_t memory_count,
                                   MonitorResult result, void *user_data);
typedef void (*PulseNetAppsCallback)(const PulseNetAppEntry *entries, size_t count,
                                     MonitorResult result, void *user_data);

PulseSampler *pulse_sampler_create(const MonitorBackend *backend,
                                   PulseSnapshotCallback callback, void *user_data);
/* Starts the worker (or is a no-op if already started). Returns 1 when the
 * sampler is running (started now or already running), 0 on failure (e.g.
 * the worker thread could not be created) so the caller can surface a
 * startup error instead of silently never sampling. */
int pulse_sampler_start(PulseSampler *sampler, unsigned int interval_sec);
void pulse_sampler_set_interval(PulseSampler *sampler, unsigned int interval_sec);
/* Drop rate baselines, e.g. after wake from sleep. Thread-safe. */
void pulse_sampler_reset_deltas(PulseSampler *sampler);
/* Optional per-process job that runs on the existing worker, delivered on
 * the UI thread (same user_data as pulse_sampler_create). table == NULL or
 * callback == NULL stops the job. The table is not owned by the sampler;
 * it must outlive the sampler. This holds even after disabling the job (a
 * NULL/NULL call): a sample tick may already be in flight holding the
 * previous table, so the caller must not free it until pulse_sampler_destroy
 * returns, not merely after this call returns. Enabling with a table
 * pointer that differs from the previously configured one (including the
 * first enable) resets that table's CPU baseline on the worker; calling
 * again with the same table pointer (e.g. only to change top_n) does not
 * reset it. top_n is clamped to PULSE_PROCS_MAX_TOP. Each tick delivers the
 * same sample ranked by CPU and by memory. Must be called on the UI thread. */
void pulse_sampler_set_procs(PulseSampler *sampler, PulseProcTable *table,
                             size_t top_n, PulseProcsCallback callback);
/* Optional per-app network job, same contract as pulse_sampler_set_procs:
 * runs on the worker, delivered on the UI thread, NULL table/callback stops
 * it, the table must outlive the sampler (free it only after
 * pulse_sampler_destroy returns), a new table pointer resets its baselines
 * on the worker, top_n is clamped to PULSE_NETAPPS_MAX_TOP. UI thread only. */
void pulse_sampler_set_netapps(PulseSampler *sampler, PulseNetAppTable *table, size_t top_n,
                               PulseNetAppsCallback callback);
/* Must be called on the UI thread. May block up to the netapps query
 * timeout (~500 ms) if a per-app network query is in flight. */
void pulse_sampler_destroy(PulseSampler *sampler);

#ifdef __cplusplus
}
#endif

#endif
