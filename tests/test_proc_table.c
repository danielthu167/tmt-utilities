// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "proc_table.h"
#include "test_util.h"

#include <string.h>

#define MAX_FAKE_PROCS 32

static PulseProcRaw g_raws[MAX_FAKE_PROCS];
static size_t g_count;
static uint64_t g_now;
static unsigned g_ncpu;
static int g_fail;
static int g_list_calls;

static long fake_list(void *ctx, PulseProcRaw *raws, size_t capacity)
{
    size_t n;
    (void)ctx;
    g_list_calls++;
    if (g_fail)
        return -1;
    n = g_count < capacity ? g_count : capacity;
    memcpy(raws, g_raws, n * sizeof(PulseProcRaw));
    return (long)g_count;
}

static uint64_t fake_monotonic_ns(void *ctx)
{
    (void)ctx;
    return g_now;
}

static unsigned fake_cpu_count(void *ctx)
{
    (void)ctx;
    return g_ncpu;
}

static const PulseProcSource g_source = { fake_list, fake_monotonic_ns, fake_cpu_count, NULL };

static void set_proc(size_t i, int32_t pid, uint64_t cpu_time_ns, uint64_t resident_bytes)
{
    g_raws[i].pid = pid;
    g_raws[i].cpu_time_ns = cpu_time_ns;
    g_raws[i].resident_bytes = resident_bytes;
}

static int find_pid(const PulseProcEntry *out, size_t out_count, int32_t pid, PulseProcEntry *found)
{
    size_t i;
    for (i = 0; i < out_count; i++) {
        if (out[i].pid == pid) {
            *found = out[i];
            return 1;
        }
    }
    return 0;
}

int main(void)
{
    PulseProcTable *table;
    PulseProcEntry out[PULSE_PROCS_MAX_TOP];
    size_t out_count;
    MonitorResult r;
    PulseProcEntry e;

    /* 1. First sample, sort MEMORY: all cpu 0, ranked by resident bytes. */
    g_count = 3;
    set_proc(0, 10, 0, 300);
    set_proc(1, 11, 0, 100);
    set_proc(2, 12, 0, 200);
    g_now = 1000000000ULL;
    g_ncpu = 1;

    table = proc_table_create(&g_source, 8);
    CHECK(table != NULL);

    r = proc_table_sample(table, PULSE_PROC_SORT_MEMORY, out, 16, &out_count);
    CHECK(r == MONITOR_OK);
    CHECK(out_count == 3);
    CHECK(out[0].pid == 10);
    CHECK(out[1].pid == 12);
    CHECK(out[2].pid == 11);
    CHECK_NEAR(out[0].cpu_percent, 0.0, 1e-6);
    CHECK_NEAR(out[1].cpu_percent, 0.0, 1e-6);
    CHECK_NEAR(out[2].cpu_percent, 0.0, 1e-6);

    /* 2. Second sample +1s, ncpu 4: cpu deltas -> ranked by CPU. */
    set_proc(0, 10, 2000000000ULL, 300);   /* +2s */
    set_proc(1, 11, 1000000000ULL, 100);   /* +1s */
    set_proc(2, 12, 0, 200);               /* +0 */
    g_now += 1000000000ULL;                /* +1s */
    g_ncpu = 4;

    r = proc_table_sample(table, PULSE_PROC_SORT_CPU, out, 16, &out_count);
    CHECK(r == MONITOR_OK);
    CHECK(out_count == 3);
    CHECK(out[0].pid == 10);
    CHECK(out[1].pid == 11);
    CHECK(out[2].pid == 12);
    CHECK_NEAR(out[0].cpu_percent, 50.0, 1e-6);
    CHECK_NEAR(out[1].cpu_percent, 25.0, 1e-6);
    CHECK_NEAR(out[2].cpu_percent, 0.0, 1e-6);

    /* 3. Pid 11 exits, pid 13 appears. */
    g_count = 3;
    set_proc(0, 10, 2000000000ULL, 300);   /* unchanged -> +0 */
    set_proc(1, 12, 0, 200);               /* unchanged -> +0 */
    set_proc(2, 13, 0, 50);                /* brand new pid */
    g_now += 1000000000ULL;

    r = proc_table_sample(table, PULSE_PROC_SORT_CPU, out, 16, &out_count);
    CHECK(r == MONITOR_OK);
    CHECK(out_count == 3);
    CHECK(find_pid(out, out_count, 11, &e) == 0);
    CHECK(find_pid(out, out_count, 13, &e) == 1);
    CHECK_NEAR(e.cpu_percent, 0.0, 1e-6);

    /* 4. Pid reuse: cpu time smaller than before -> 0%. */
    set_proc(0, 10, 100, 300);             /* went backwards vs. 2000000000 */
    set_proc(1, 12, 500000000ULL, 200);
    set_proc(2, 13, 0, 50);
    g_now += 1000000000ULL;

    r = proc_table_sample(table, PULSE_PROC_SORT_CPU, out, 16, &out_count);
    CHECK(r == MONITOR_OK);
    CHECK(out_count == 3);
    CHECK(find_pid(out, out_count, 10, &e) == 1);
    CHECK_NEAR(e.cpu_percent, 0.0, 1e-6);

    /* 5. top_n clamping. */
    r = proc_table_sample(table, PULSE_PROC_SORT_CPU, out, 2, &out_count);
    CHECK(r == MONITOR_OK);
    CHECK(out_count == 2);

    r = proc_table_sample(table, PULSE_PROC_SORT_CPU, out, 100, &out_count);
    CHECK(r == MONITOR_OK);
    CHECK(out_count == 3);

    proc_table_destroy(table);

    /* 6. Growth: initial capacity 2, source reports 5. */
    g_count = 5;
    set_proc(0, 20, 0, 10);
    set_proc(1, 21, 0, 20);
    set_proc(2, 22, 0, 30);
    set_proc(3, 23, 0, 40);
    set_proc(4, 24, 0, 50);
    g_now += 1000000000ULL;

    table = proc_table_create(&g_source, 2);
    CHECK(table != NULL);

    g_list_calls = 0;
    r = proc_table_sample(table, PULSE_PROC_SORT_MEMORY, out, 8, &out_count);
    CHECK(r == MONITOR_OK);
    CHECK(out_count == 5);
    CHECK(g_list_calls == 2);

    g_list_calls = 0;
    g_now += 1000000000ULL;
    r = proc_table_sample(table, PULSE_PROC_SORT_MEMORY, out, 8, &out_count);
    CHECK(r == MONITOR_OK);
    CHECK(out_count == 5);
    CHECK(g_list_calls == 1);

    /* 7. Source failure. */
    g_fail = 1;
    r = proc_table_sample(table, PULSE_PROC_SORT_MEMORY, out, 8, &out_count);
    CHECK(r == MONITOR_UNAVAILABLE);
    CHECK(out_count == 0);
    g_fail = 0;

    /* 8. proc_table_reset drops the CPU baseline. */
    g_now += 1000000000ULL;
    r = proc_table_sample(table, PULSE_PROC_SORT_MEMORY, out, 8, &out_count); /* re-establish baseline */
    CHECK(r == MONITOR_OK);

    proc_table_reset(table);
    set_proc(0, 20, 5000000000ULL, 10);    /* large cpu jump, would be nonzero without reset */
    g_now += 1000000000ULL;

    r = proc_table_sample(table, PULSE_PROC_SORT_MEMORY, out, 8, &out_count);
    CHECK(r == MONITOR_OK);
    CHECK(out_count == 5);
    {
        size_t i;
        for (i = 0; i < out_count; i++)
            CHECK_NEAR(out[i].cpu_percent, 0.0, 1e-6);
    }

    /* 9. sample_both: same pass, two rankings; idle processes fill the list. */
    {
        PulseProcEntry by_cpu[PULSE_PROCS_MAX_TOP], by_mem[PULSE_PROCS_MAX_TOP];
        size_t n_cpu = 99, n_mem = 99;
        proc_table_reset(table);
        g_count = 4;
        g_ncpu = 1;
        set_proc(0, 30, 0, 100);
        set_proc(1, 31, 0, 400);
        set_proc(2, 32, 0, 300);
        set_proc(3, 33, 0, 200);
        g_now += 1000000000ULL;
        r = proc_table_sample_both(table, by_cpu, &n_cpu, by_mem, &n_mem, 8);
        CHECK(r == MONITOR_OK);
        CHECK(n_cpu == 4);          /* all at 0 %: still listed, pid order */
        CHECK(by_cpu[0].pid == 30);
        CHECK(by_cpu[3].pid == 33);
        CHECK(n_mem == 4);
        CHECK(by_mem[0].pid == 31);
        CHECK(by_mem[3].pid == 30);

        set_proc(0, 30, 0, 100);
        set_proc(1, 31, 0, 400);
        set_proc(2, 32, 500000000ULL, 300);   /* 50 % */
        set_proc(3, 33, 0, 200);
        g_now += 1000000000ULL;
        r = proc_table_sample_both(table, by_cpu, &n_cpu, by_mem, &n_mem, 2);
        CHECK(r == MONITOR_OK);
        CHECK(n_cpu == 2);
        CHECK(by_cpu[0].pid == 32);
        CHECK_NEAR(by_cpu[0].cpu_percent, 50.0, 1e-6);
        CHECK(by_cpu[1].pid == 30);
        CHECK(n_mem == 2);
        CHECK(by_mem[0].pid == 31);
        CHECK(by_mem[1].pid == 32);
        CHECK_NEAR(by_mem[1].cpu_percent, 50.0, 1e-6);   /* same entry data in both lists */

        g_fail = 1;
        r = proc_table_sample_both(table, by_cpu, &n_cpu, by_mem, &n_mem, 8);
        CHECK(r == MONITOR_UNAVAILABLE);
        CHECK(n_cpu == 0 && n_mem == 0);
        g_fail = 0;
    }

    proc_table_destroy(table);

    return TEST_RESULT();
}
