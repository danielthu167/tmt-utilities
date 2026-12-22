// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "metrics_calc.h"
#include "test_util.h"

int main(void)
{
    CPUStats cpu = {0};
    MemoryStats mem = {0};

    CHECK(pulse_cpu_from_delta(30, 10, 60, &cpu) == MONITOR_OK);
    CHECK_NEAR(cpu.total_usage, 40.0, 1e-9);
    CHECK_NEAR(cpu.user_usage, 30.0, 1e-9);
    CHECK_NEAR(cpu.system_usage, 10.0, 1e-9);
    CHECK_NEAR(cpu.idle_usage, 60.0, 1e-9);
    CHECK(pulse_cpu_from_delta(0, 0, 0, &cpu) == MONITOR_UNAVAILABLE);

    CHECK(pulse_memory_from_used(16ull << 30, 8ull << 30, &mem) == MONITOR_OK);
    CHECK(mem.total_bytes == (16ull << 30));
    CHECK(mem.used_bytes == (8ull << 30));
    CHECK(mem.available_bytes == (8ull << 30));
    CHECK_NEAR(mem.usage_percent, 50.0, 1e-9);

    CHECK(pulse_memory_from_used(100, 150, &mem) == MONITOR_OK);
    CHECK(mem.used_bytes == 100);
    CHECK(mem.available_bytes == 0);
    CHECK_NEAR(mem.usage_percent, 100.0, 1e-9);

    CHECK(pulse_memory_from_used(0, 10, &mem) == MONITOR_ERROR);

    /* Pressure = memory that cannot be reclaimed quickly (wired + compressed). */
    CHECK_NEAR(pulse_memory_pressure_percent(16ull << 30, 4ull << 30), 25.0, 1e-9);
    CHECK_NEAR(pulse_memory_pressure_percent(100, 150), 100.0, 1e-9);
    CHECK_NEAR(pulse_memory_pressure_percent(0, 10), 0.0, 1e-9);

    return TEST_RESULT();
}
