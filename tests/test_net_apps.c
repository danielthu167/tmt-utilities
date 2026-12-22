// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "net_apps.h"
#include "test_util.h"

#include <string.h>

#define MAX_FAKE 300

static PulseNetAppCounters g_apps[MAX_FAKE];
static size_t g_count;
static uint64_t g_now;
static int g_fail;

static long fake_list(void *ctx, PulseNetAppCounters *out, size_t capacity)
{
    size_t n;
    (void)ctx;
    if (g_fail)
        return -1;
    n = g_count < capacity ? g_count : capacity;
    memcpy(out, g_apps, n * sizeof(PulseNetAppCounters));
    return (long)n;
}

static uint64_t fake_monotonic_ns(void *ctx)
{
    (void)ctx;
    return g_now;
}

static const PulseNetAppSource g_source = { fake_list, fake_monotonic_ns, NULL };

static void set_app(size_t i, int32_t pid, uint64_t rx, uint64_t tx)
{
    g_apps[i].key_pid = pid;
    g_apps[i].rx_bytes = rx;
    g_apps[i].tx_bytes = tx;
}

static int find_pid(const PulseNetAppEntry *out, size_t n, int32_t pid, PulseNetAppEntry *found)
{
    size_t i;
    for (i = 0; i < n; i++) {
        if (out[i].pid == pid) {
            *found = out[i];
            return 1;
        }
    }
    return 0;
}

int main(void)
{
    PulseNetAppTable *table = net_apps_create(&g_source);
    PulseNetAppEntry out[PULSE_NETAPPS_MAX_TOP];
    PulseNetAppEntry e;
    size_t n = 99;
    size_t i;
    MonitorResult r;

    CHECK(table != NULL);

    /* 1. First sample only sets baselines: no rows. */
    g_now = 1000000000ULL;
    g_count = 3;
    set_app(0, 10, 1000, 100);
    set_app(1, 20, 5000, 0);
    set_app(2, 30, 0, 0);
    r = net_apps_sample(table, out, 5, &n);
    CHECK(r == MONITOR_OK);
    CHECK(n == 0);

    /* 2. Rates = delta / dt; sorted by rx+tx; idle app 30 hidden. */
    g_now += 2000000000ULL;                 /* 2 s */
    set_app(0, 10, 1000 + 4000, 100 + 2000); /* 2000 + 1000 B/s */
    set_app(1, 20, 5000 + 1000, 0);          /* 500 B/s */
    set_app(2, 30, 0, 0);
    r = net_apps_sample(table, out, 5, &n);
    CHECK(r == MONITOR_OK);
    CHECK(n == 2);
    CHECK(out[0].pid == 10);
    CHECK_NEAR(out[0].rx_bytes_per_sec, 2000.0, 1e-6);
    CHECK_NEAR(out[0].tx_bytes_per_sec, 1000.0, 1e-6);
    CHECK(out[1].pid == 20);
    CHECK_NEAR(out[1].rx_bytes_per_sec, 500.0, 1e-6);
    CHECK(!find_pid(out, n, 30, &e));

    /* 3. Counter going backwards re-baselines that app (no row this tick),
     *    new app seen for the first time also has no row. */
    g_now += 1000000000ULL;
    g_count = 3;
    set_app(0, 10, 10, 10);                 /* decreased */
    set_app(1, 20, 6000 + 300, 0);          /* 300 B/s */
    set_app(2, 40, 999999, 999999);         /* new */
    r = net_apps_sample(table, out, 5, &n);
    CHECK(n == 2);                          /* 10 re-baselined: kept at 0 */
    CHECK(out[0].pid == 20);
    CHECK_NEAR(out[0].rx_bytes_per_sec, 300.0, 1e-6);
    CHECK(out[1].pid == 10);
    CHECK_NEAR(out[1].rx_bytes_per_sec + out[1].tx_bytes_per_sec, 0.0, 1e-9);
    CHECK(!find_pid(out, n, 40, &e));       /* never active: not listed */

    /* 4. After re-baseline, app 10 reports again from its new base. */
    g_now += 1000000000ULL;
    set_app(0, 10, 10 + 100, 10);
    set_app(1, 20, 6300, 0);
    set_app(2, 40, 999999, 999999);
    r = net_apps_sample(table, out, 5, &n);
    CHECK(n == 2);
    CHECK(find_pid(out, n, 10, &e));
    CHECK_NEAR(e.rx_bytes_per_sec, 100.0, 1e-6);
    CHECK(out[0].pid == 10);
    CHECK(find_pid(out, n, 20, &e));        /* went quiet: stays at 0 */
    CHECK_NEAR(e.rx_bytes_per_sec, 0.0, 1e-9);

    /* 5. Eviction: app 20 missing for 2 samples is forgotten; when it comes
     *    back its first sighting is a baseline again (no row). */
    g_count = 2;
    set_app(0, 10, 110, 10);
    set_app(1, 40, 999999, 999999);
    g_now += 1000000000ULL;
    net_apps_sample(table, out, 5, &n);
    g_now += 1000000000ULL;
    net_apps_sample(table, out, 5, &n);
    g_count = 3;
    set_app(2, 20, 100000000, 0);
    g_now += 1000000000ULL;
    r = net_apps_sample(table, out, 5, &n);
    CHECK(!find_pid(out, n, 20, &e));

    /* 6. top_n clamp + ordering over many apps. */
    net_apps_reset(table);
    g_count = 12;
    for (i = 0; i < g_count; i++)
        set_app(i, (int32_t)(100 + i), 0, 0);
    g_now += 1000000000ULL;
    net_apps_sample(table, out, 5, &n);
    for (i = 0; i < g_count; i++)
        set_app(i, (int32_t)(100 + i), (uint64_t)(i + 1) * 1000, 0);
    g_now += 1000000000ULL;
    r = net_apps_sample(table, out, 100, &n);
    CHECK(n == PULSE_NETAPPS_MAX_TOP);
    CHECK(out[0].pid == 111);
    CHECK(out[PULSE_NETAPPS_MAX_TOP - 1].pid == 104);
    for (i = 1; i < n; i++)
        CHECK(out[i - 1].rx_bytes_per_sec + out[i - 1].tx_bytes_per_sec >=
              out[i].rx_bytes_per_sec + out[i].tx_bytes_per_sec);

    /* 7. Table full: fill all PULSE_NETAPPS_MAX slots, then replace 40 keys
     *    with new pids while the old slots are still held (missing = 1).
     *    The new keys find no free slot and are ignored (no rows) until the
     *    old slots are evicted after 2 missing samples. */
    net_apps_reset(table);
    g_count = PULSE_NETAPPS_MAX;
    for (i = 0; i < g_count; i++)
        set_app(i, (int32_t)(1000 + i), 0, 0);
    g_now += 1000000000ULL;
    r = net_apps_sample(table, out, 5, &n);
    CHECK(r == MONITOR_OK);
    for (i = 0; i < 40; i++)
        set_app(i, (int32_t)(5000 + i), 0, 0);        /* new keys, table full */
    g_now += 1000000000ULL;
    r = net_apps_sample(table, out, 5, &n);           /* ignored: no slot */
    CHECK(r == MONITOR_OK);
    for (i = 0; i < 40; i++)
        set_app(i, (int32_t)(5000 + i), 1000000, 0);
    g_now += 1000000000ULL;
    r = net_apps_sample(table, out, 5, &n);           /* old slots evicted now; new keys still unknown */
    CHECK(r == MONITOR_OK);
    CHECK(!find_pid(out, n, 5000, &e));
    for (i = 0; i < 40; i++)
        set_app(i, (int32_t)(5000 + i), 1000000, 0);
    g_now += 1000000000ULL;
    r = net_apps_sample(table, out, 5, &n);           /* new keys get slots: baseline only */
    CHECK(!find_pid(out, n, 5000, &e));
    for (i = 0; i < 40; i++)
        set_app(i, (int32_t)(5000 + i), 2000000, 0);
    g_now += 1000000000ULL;
    r = net_apps_sample(table, out, 5, &n);           /* rates now */
    CHECK(r == MONITOR_OK);
    CHECK(n == 5);
    CHECK(out[0].pid >= 5000 && out[0].pid < 5040);
    CHECK_NEAR(out[0].rx_bytes_per_sec, 1000000.0, 1e-6);

    /* 8. Same timestamp (dt 0): no division by zero; active apps kept at 0. */
    r = net_apps_sample(table, out, 5, &n);
    CHECK(r == MONITOR_OK);
    CHECK(n == 5);
    CHECK_NEAR(out[0].rx_bytes_per_sec + out[0].tx_bytes_per_sec, 0.0, 1e-9);

    /* 9. Unavailable source. */
    g_fail = 1;
    r = net_apps_sample(table, out, 5, &n);
    CHECK(r == MONITOR_UNAVAILABLE);
    CHECK(n == 0);
    g_fail = 0;

    /* 10. Retention and ordering: quiet apps keep their row (0), most recent
     *     activity first among equals, displaced by busier apps, gone on exit. */
    net_apps_reset(table);
    g_count = 3;
    set_app(0, 1, 0, 0);
    set_app(1, 2, 0, 0);
    set_app(2, 3, 0, 0);
    g_now += 1000000000ULL;
    net_apps_sample(table, out, 2, &n);                 /* baseline */
    set_app(1, 2, 200, 0);                              /* 2 active */
    g_now += 1000000000ULL;
    net_apps_sample(table, out, 2, &n);
    CHECK(n == 1 && out[0].pid == 2);
    set_app(0, 1, 100, 0);                              /* 1 active, 2 quiet */
    g_now += 1000000000ULL;
    net_apps_sample(table, out, 2, &n);
    CHECK(n == 2 && out[0].pid == 1 && out[1].pid == 2);
    CHECK_NEAR(out[1].rx_bytes_per_sec, 0.0, 1e-9);
    g_now += 1000000000ULL;                             /* all quiet */
    net_apps_sample(table, out, 2, &n);
    CHECK(n == 2 && out[0].pid == 1 && out[1].pid == 2); /* 1 active more recently */
    set_app(2, 3, 50, 0);                               /* 3 active: displaces 2 */
    g_now += 1000000000ULL;
    net_apps_sample(table, out, 2, &n);
    CHECK(n == 2 && out[0].pid == 3 && out[1].pid == 1);
    CHECK(!find_pid(out, n, 2, &e));
    g_count = 2;                                        /* 3 exits (drop last entry) */
    set_app(0, 1, 100, 0);
    set_app(1, 2, 200, 0);
    g_now += 1000000000ULL;
    net_apps_sample(table, out, 2, &n);                 /* 3 missing once: slot kept, not listed */
    CHECK(!find_pid(out, n, 3, &e));
    CHECK(n == 2 && out[0].pid == 1 && out[1].pid == 2);
    g_now += 1000000000ULL;
    net_apps_sample(table, out, 2, &n);                 /* evicted */
    CHECK(!find_pid(out, n, 3, &e));

    net_apps_destroy(table);
    net_apps_destroy(NULL);
    return TEST_RESULT();
}
