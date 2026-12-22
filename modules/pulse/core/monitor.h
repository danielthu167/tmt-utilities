// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/*
 * TMT Pulse - sampling core.
 *
 * The core owns no thread and no timer. The platform layer drives it from a
 * single worker by calling monitor_sample() once per tick.
 */
#ifndef TMT_PULSE_MONITOR_H
#define TMT_PULSE_MONITOR_H

#include "monitor_types.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    const MonitorBackend *backend;

    uint64_t tick;
    int temperature_every;      /* sample temperature every N ticks (>= 1) */

    /* Network delta state. */
    int has_prev_net;
    uint64_t prev_rx;
    uint64_t prev_tx;
    uint64_t prev_net_ns;

    /* Last temperature, reused on ticks where it is not sampled. */
    TemperatureStats last_temperature;
    MonitorResult last_temperature_result;
} MonitorContext;

void monitor_init(MonitorContext *ctx, const MonitorBackend *backend);

/* Collect one snapshot. Never fails as a whole: see snapshot->status. */
void monitor_sample(MonitorContext *ctx, MonitorSnapshot *snapshot);

/* Forget delta state, e.g. after the machine wakes from sleep. */
void monitor_reset_deltas(MonitorContext *ctx);

/* Platform-agnostic defaults for the Show/Refresh settings. */
typedef struct {
    int show_memory;
    int show_cpu;
    int show_temperature;
    int show_network;
    int memory_shows_pressure;  /* 0 = used memory (default), 1 = pressure */
    int refresh_interval_sec;   /* 1, 2 or 5 */
    int launch_at_login;
} PulseSettings;

void pulse_settings_defaults(PulseSettings *settings);
int pulse_settings_valid_interval(int seconds);

#ifdef __cplusplus
}
#endif

#endif
