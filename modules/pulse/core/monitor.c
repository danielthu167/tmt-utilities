// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "monitor.h"

#include <string.h>

void monitor_init(MonitorContext *ctx, const MonitorBackend *backend)
{
    memset(ctx, 0, sizeof(*ctx));
    ctx->backend = backend;
    ctx->temperature_every = 2;
    ctx->last_temperature_result = MONITOR_UNAVAILABLE;
}

void monitor_reset_deltas(MonitorContext *ctx)
{
    ctx->has_prev_net = 0;
}

static void compute_network_rates(MonitorContext *ctx, NetworkStats *net)
{
    uint64_t now = ctx->backend->monotonic_ns();

    net->rx_bytes_per_sec = 0.0;
    net->tx_bytes_per_sec = 0.0;

    /* Counters going backwards means an interface went away or was reset:
     * treat that tick as a fresh baseline instead of reporting garbage. */
    if (ctx->has_prev_net && now > ctx->prev_net_ns &&
        net->rx_bytes_total >= ctx->prev_rx &&
        net->tx_bytes_total >= ctx->prev_tx) {
        double seconds = (double)(now - ctx->prev_net_ns) / 1e9;
        if (seconds > 0.05) {
            net->rx_bytes_per_sec = (double)(net->rx_bytes_total - ctx->prev_rx) / seconds;
            net->tx_bytes_per_sec = (double)(net->tx_bytes_total - ctx->prev_tx) / seconds;
        }
    }

    ctx->prev_rx = net->rx_bytes_total;
    ctx->prev_tx = net->tx_bytes_total;
    ctx->prev_net_ns = now;
    ctx->has_prev_net = 1;
}

void monitor_sample(MonitorContext *ctx, MonitorSnapshot *s)
{
    const MonitorBackend *b = ctx->backend;

    memset(s, 0, sizeof(*s));

    s->status.cpu = b->cpu_get_stats ? b->cpu_get_stats(&s->cpu) : MONITOR_UNAVAILABLE;
    s->status.memory = b->memory_get_stats ? b->memory_get_stats(&s->memory) : MONITOR_UNAVAILABLE;

    s->status.network = b->network_get_stats ? b->network_get_stats(&s->network) : MONITOR_UNAVAILABLE;
    if (s->status.network == MONITOR_OK)
        compute_network_rates(ctx, &s->network);
    else
        ctx->has_prev_net = 0;

    if (ctx->tick % (uint64_t)ctx->temperature_every == 0) {
        TemperatureStats t = {0};
        MonitorResult r = b->temperature_get_cpu ? b->temperature_get_cpu(&t) : MONITOR_UNAVAILABLE;
        if (r != MONITOR_OK)
            t.available = 0;
        ctx->last_temperature = t;
        ctx->last_temperature_result = r;
    }
    s->temperature = ctx->last_temperature;
    s->status.temperature = ctx->last_temperature_result;

    ctx->tick++;
}

void pulse_settings_defaults(PulseSettings *settings)
{
    settings->show_memory = 1;
    settings->show_cpu = 1;
    settings->show_temperature = 1;
    settings->show_network = 1;
    settings->memory_shows_pressure = 0;
    settings->refresh_interval_sec = 1;
    settings->launch_at_login = 0;
}

int pulse_settings_valid_interval(int seconds)
{
    return seconds == 1 || seconds == 2 || seconds == 5;
}
