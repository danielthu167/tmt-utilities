// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "pulse_procs.h"
#include "test_util.h"

#include <time.h>

/* Busy-loop for approximately `ms` milliseconds so the test process itself
 * accrues measurable CPU time between the two samples. */
static void busy_loop_ms(int ms)
{
    struct timespec start, now;
    long elapsed_ms;

    clock_gettime(CLOCK_MONOTONIC, &start);
    do {
        clock_gettime(CLOCK_MONOTONIC, &now);
        elapsed_ms = (now.tv_sec - start.tv_sec) * 1000 + (now.tv_nsec - start.tv_nsec) / 1000000;
    } while (elapsed_ms < ms);
}

int main(void)
{
    PulseProcTable *table;
    PulseProcEntry out[8];
    size_t out_count;
    MonitorResult r;
    size_t i;

    table = proc_table_create(pulse_procs_source(), 64);
    CHECK(table != NULL);

    /* First sample only establishes the CPU baseline. */
    r = proc_table_sample(table, PULSE_PROC_SORT_MEMORY, out, 8, &out_count);
    CHECK(r == MONITOR_OK);

    busy_loop_ms(50);

    r = proc_table_sample(table, PULSE_PROC_SORT_MEMORY, out, 8, &out_count);
    CHECK(r == MONITOR_OK);
    CHECK(out_count >= 1);
    CHECK(out[0].resident_bytes > 0);
    for (i = 0; i < out_count; i++)
        CHECK(out[i].cpu_percent >= 0.0 && out[i].cpu_percent <= 100.0);

    proc_table_destroy(table);
    return TEST_RESULT();
}
