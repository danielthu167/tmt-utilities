// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "usage_ledger.h"
#include "test_util.h"

#include <stdlib.h>

#define H 3600
#define T0 ((int64_t)1790000000 / H * H)   /* an hour boundary in 2026 */

static void test_add_and_sum(UsageLedger *l)
{
    uint64_t rx, tx;
    usage_ledger_init(l);
    usage_ledger_add(l, T0 + 10, 100, 10);
    usage_ledger_add(l, T0 + 3599, 50, 5);      /* same hour */
    usage_ledger_add(l, T0 + H, 7, 1);          /* next hour */
    CHECK(l->dirty);
    usage_ledger_sum(l, T0, T0 + H, &rx, &tx);
    CHECK(rx == 150 && tx == 15);
    usage_ledger_sum(l, T0, T0 + 2 * H, &rx, &tx);
    CHECK(rx == 157 && tx == 16);
    usage_ledger_sum(l, T0 + H, T0 + 2 * H, &rx, &tx);
    CHECK(rx == 7 && tx == 1);
    usage_ledger_sum(l, T0 - 5 * H, T0, &rx, &tx);
    CHECK(rx == 0 && tx == 0);
    usage_ledger_sum(l, T0 + H, T0, &rx, &tx);  /* empty/reversed range */
    CHECK(rx == 0 && tx == 0);
}

static void test_ring_wraps(UsageLedger *l)
{
    uint64_t rx, tx;
    usage_ledger_init(l);
    usage_ledger_add(l, T0, 1000, 100);
    /* Same slot, USAGE_LEDGER_HOURS later: old hour is replaced. */
    usage_ledger_add(l, T0 + (int64_t)USAGE_LEDGER_HOURS * H, 3, 2);
    usage_ledger_sum(l, T0, T0 + H, &rx, &tx);
    CHECK(rx == 0 && tx == 0);
    usage_ledger_sum(l, T0, T0 + (int64_t)USAGE_LEDGER_HOURS * H + H, &rx, &tx);
    CHECK(rx == 3 && tx == 2);
}

static void test_feed_and_resets(UsageLedger *l)
{
    uint64_t rx, tx;
    usage_ledger_init(l);
    usage_ledger_feed(l, T0, 5000, 500);        /* baseline only */
    CHECK(!l->dirty);
    usage_ledger_feed(l, T0 + 1, 5600, 560);
    usage_ledger_feed(l, T0 + 2, 5600, 560);    /* no traffic */
    usage_ledger_sum(l, T0, T0 + H, &rx, &tx);
    CHECK(rx == 600 && tx == 60);

    usage_ledger_feed(l, T0 + 3, 10, 1);        /* counter went back: new baseline */
    usage_ledger_feed(l, T0 + 4, 30, 4);
    usage_ledger_sum(l, T0, T0 + H, &rx, &tx);
    CHECK(rx == 620 && tx == 63);

    usage_ledger_reset_baseline(l);             /* e.g. wake from sleep */
    usage_ledger_feed(l, T0 + H + 5, 999999, 99999);
    usage_ledger_sum(l, T0, T0 + 2 * H, &rx, &tx);
    CHECK(rx == 620 && tx == 63);
    usage_ledger_feed(l, T0 + H + 6, 1000099, 100009);
    usage_ledger_sum(l, T0 + H, T0 + 2 * H, &rx, &tx);
    CHECK(rx == 100 && tx == 10);
}

static void test_fill_bins(UsageLedger *l)
{
    /* Uneven bins: [T0, T0+2H) and [T0+2H, T0+5H); outside hours ignored. */
    const int64_t edges[3] = { T0, T0 + 2 * H, T0 + 5 * H };
    uint64_t rx[2] = { 99, 99 }, tx[2] = { 99, 99 };
    uint32_t rev;

    usage_ledger_init(l);
    rev = l->revision;
    usage_ledger_add(l, T0 - H, 1000, 1000);    /* before range */
    usage_ledger_add(l, T0, 1, 2);
    usage_ledger_add(l, T0 + H, 3, 4);
    usage_ledger_add(l, T0 + 2 * H, 5, 6);
    usage_ledger_add(l, T0 + 4 * H, 7, 8);
    usage_ledger_add(l, T0 + 5 * H, 1000, 1000); /* at the end edge: excluded */
    CHECK(l->revision != rev);
    usage_ledger_fill_bins(l, edges, 2, rx, tx);
    CHECK(rx[0] == 4 && tx[0] == 6);
    CHECK(rx[1] == 12 && tx[1] == 14);

    rev = l->revision;
    usage_ledger_add(l, T0, 0, 0);              /* no data: no change */
    CHECK(l->revision == rev);
}

static void test_file_round_trip(UsageLedger *l, UsageLedger *m)
{
    const char *path = "test_usage_ledger.bin";
    uint64_t rx, tx;
    FILE *f;

    usage_ledger_init(l);
    usage_ledger_add(l, T0, 123456789012ull, 42);
    usage_ledger_add(l, T0 + 30 * 24 * H, 5, 6);
    CHECK(usage_ledger_save(l, path) == 0);
    CHECK(!l->dirty);

    usage_ledger_init(m);
    CHECK(usage_ledger_load(m, path) == 0);
    CHECK(memcmp(m->buckets, l->buckets, sizeof(l->buckets)) == 0);
    CHECK(!m->has_last && !m->dirty);
    CHECK(m->revision != 0);   /* load bumps revision past init's 0 */

    /* Missing file: empty ledger, error. */
    remove(path);
    usage_ledger_add(m, T0, 1, 1);
    CHECK(usage_ledger_load(m, path) != 0);
    usage_ledger_sum(m, 0, INT64_MAX, &rx, &tx);
    CHECK(rx == 0 && tx == 0);

    /* Garbage: empty ledger, error. */
    f = fopen(path, "wb");
    CHECK(f != NULL);
    if (f) {
        fputs("not a ledger file at all", f);
        fclose(f);
    }
    CHECK(usage_ledger_load(m, path) != 0);
    usage_ledger_sum(m, 0, INT64_MAX, &rx, &tx);
    CHECK(rx == 0 && tx == 0);

    /* Truncated valid file: empty ledger, error. */
    CHECK(usage_ledger_save(l, path) == 0);
    f = fopen(path, "rb");
    CHECK(f != NULL);
    if (f) {
        unsigned char header[12];
        CHECK(fread(header, 1, sizeof(header), f) == sizeof(header));
        fclose(f);
        f = fopen(path, "wb");
        if (f) {
            fwrite(header, 1, sizeof(header), f);   /* count says 2, no records */
            fclose(f);
        }
    }
    CHECK(usage_ledger_load(m, path) != 0);
    usage_ledger_sum(m, 0, INT64_MAX, &rx, &tx);
    CHECK(rx == 0 && tx == 0);
    remove(path);
}

int main(void)
{
    UsageLedger *l = calloc(1, sizeof(*l));
    UsageLedger *m = calloc(1, sizeof(*m));
    CHECK(l != NULL && m != NULL);
    if (!l || !m) {
        free(l);
        free(m);
        return 1;
    }
    test_add_and_sum(l);
    test_ring_wraps(l);
    test_feed_and_resets(l);
    test_fill_bins(l);
    test_file_round_trip(l, m);
    free(m);
    free(l);
    return TEST_RESULT();
}
