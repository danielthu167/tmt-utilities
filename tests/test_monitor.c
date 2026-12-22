// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "monitor.h"
#include "test_util.h"

static uint64_t g_now_ns;
static uint64_t g_rx, g_tx;
static int g_temp_calls;
static MonitorResult g_cpu_result = MONITOR_OK;

static MonitorResult fake_cpu(CPUStats *s) { s->total_usage = 12.0; return g_cpu_result; }
static MonitorResult fake_mem(MemoryStats *s) { s->usage_percent = 34.0; return MONITOR_OK; }
static MonitorResult fake_net(NetworkStats *s) { s->rx_bytes_total = g_rx; s->tx_bytes_total = g_tx; return MONITOR_OK; }
static MonitorResult fake_temp(TemperatureStats *s)
{
    g_temp_calls++;
    s->temperature_celsius = 50.0 + g_temp_calls;
    s->available = 1;
    return MONITOR_OK;
}
static uint64_t fake_clock(void) { return g_now_ns; }

static const MonitorBackend fake_backend = { fake_cpu, fake_mem, fake_net, fake_temp, fake_clock };

int main(void)
{
    MonitorContext ctx;
    MonitorSnapshot snap;

    monitor_init(&ctx, &fake_backend);

    /* Tick 0: baseline, no rate yet, temperature sampled. */
    g_rx = 1000; g_tx = 500; g_now_ns = 1000000000ull;
    monitor_sample(&ctx, &snap);
    CHECK(snap.status.network == MONITOR_OK);
    CHECK_NEAR(snap.network.rx_bytes_per_sec, 0.0, 1e-9);
    CHECK(g_temp_calls == 1);
    CHECK(snap.temperature.available == 1);

    /* Tick 1: +2000 rx / +1000 tx over 1 s; temperature reused, not re-sampled. */
    g_rx = 3000; g_tx = 1500; g_now_ns += 1000000000ull;
    monitor_sample(&ctx, &snap);
    CHECK_NEAR(snap.network.rx_bytes_per_sec, 2000.0, 1e-6);
    CHECK_NEAR(snap.network.tx_bytes_per_sec, 1000.0, 1e-6);
    CHECK(g_temp_calls == 1);
    CHECK_NEAR(snap.temperature.temperature_celsius, 51.0, 1e-9);

    /* Tick 2: temperature sampled again. */
    g_rx = 3000; g_now_ns += 2000000000ull;
    monitor_sample(&ctx, &snap);
    CHECK(g_temp_calls == 2);
    CHECK_NEAR(snap.network.rx_bytes_per_sec, 0.0, 1e-9);

    /* Counter went backwards (interface reset): rate 0, new baseline. */
    g_rx = 100; g_now_ns += 1000000000ull;
    monitor_sample(&ctx, &snap);
    CHECK_NEAR(snap.network.rx_bytes_per_sec, 0.0, 1e-9);
    g_rx = 1124; g_now_ns += 1000000000ull;
    monitor_sample(&ctx, &snap);
    CHECK_NEAR(snap.network.rx_bytes_per_sec, 1024.0, 1e-6);

    /* A failing metric does not affect the others. */
    g_cpu_result = MONITOR_ERROR;
    g_now_ns += 1000000000ull;
    monitor_sample(&ctx, &snap);
    CHECK(snap.status.cpu == MONITOR_ERROR);
    CHECK(snap.status.memory == MONITOR_OK);
    CHECK_NEAR(snap.memory.usage_percent, 34.0, 1e-9);

    /* reset_deltas drops the network baseline. */
    monitor_reset_deltas(&ctx);
    g_rx = 999999; g_now_ns += 1000000000ull;
    monitor_sample(&ctx, &snap);
    CHECK_NEAR(snap.network.rx_bytes_per_sec, 0.0, 1e-9);

    {
        PulseSettings st;
        pulse_settings_defaults(&st);
        CHECK(st.show_memory && st.show_cpu && st.show_temperature && st.show_network);
        CHECK(st.refresh_interval_sec == 1);
        CHECK(st.memory_shows_pressure == 0);
        CHECK(pulse_settings_valid_interval(2));
        CHECK(!pulse_settings_valid_interval(3));
    }

    return TEST_RESULT();
}
