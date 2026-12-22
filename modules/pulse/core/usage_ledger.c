// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "usage_ledger.h"

#include <stdio.h>
#include <string.h>

#define SECONDS_PER_HOUR 3600

/* File format (little-endian): "TMUL", u32 version, u32 count, then count
 * records of u32 hour, u64 rx, u64 tx. Only non-empty buckets are written. */
#define LEDGER_MAGIC "TMUL"
#define LEDGER_VERSION 1u
#define RECORD_SIZE 20

void usage_ledger_init(UsageLedger *l)
{
    memset(l, 0, sizeof(*l));
}

void usage_ledger_add(UsageLedger *l, int64_t unix_sec, uint64_t rx, uint64_t tx)
{
    int64_t hour64 = unix_sec / SECONDS_PER_HOUR;
    UsageBucket *b;
    uint32_t hour;

    if (hour64 <= 0 || hour64 > (int64_t)UINT32_MAX || (rx == 0 && tx == 0))
        return;
    hour = (uint32_t)hour64;
    b = &l->buckets[hour % USAGE_LEDGER_HOURS];
    if (b->hour != hour) {
        b->hour = hour;
        b->rx = 0;
        b->tx = 0;
    }
    b->rx += rx;
    b->tx += tx;
    l->dirty = 1;
    l->revision++;
}

void usage_ledger_feed(UsageLedger *l, int64_t unix_sec, uint64_t rx_total, uint64_t tx_total)
{
    if (l->has_last && rx_total >= l->last_rx && tx_total >= l->last_tx)
        usage_ledger_add(l, unix_sec, rx_total - l->last_rx, tx_total - l->last_tx);
    l->last_rx = rx_total;
    l->last_tx = tx_total;
    l->has_last = 1;
}

void usage_ledger_reset_baseline(UsageLedger *l)
{
    l->has_last = 0;
}

void usage_ledger_sum(const UsageLedger *l, int64_t from_sec, int64_t to_sec, uint64_t *rx, uint64_t *tx)
{
    uint64_t sum_rx = 0, sum_tx = 0;
    unsigned i;

    for (i = 0; i < USAGE_LEDGER_HOURS; i++) {
        const UsageBucket *b = &l->buckets[i];
        int64_t start;
        if (b->hour == 0)
            continue;
        start = (int64_t)b->hour * SECONDS_PER_HOUR;
        if (start >= from_sec && start < to_sec) {
            sum_rx += b->rx;
            sum_tx += b->tx;
        }
    }
    *rx = sum_rx;
    *tx = sum_tx;
}

void usage_ledger_fill_bins(const UsageLedger *l, const int64_t *edges, unsigned bin_count, uint64_t *rx, uint64_t *tx)
{
    unsigned i;

    for (i = 0; i < bin_count; i++)
        rx[i] = tx[i] = 0;
    if (bin_count == 0)
        return;
    for (i = 0; i < USAGE_LEDGER_HOURS; i++) {
        const UsageBucket *b = &l->buckets[i];
        int64_t start;
        unsigned lo = 0, hi = bin_count;   /* find last edge <= start in [lo, hi) */
        if (b->hour == 0)
            continue;
        start = (int64_t)b->hour * SECONDS_PER_HOUR;
        if (start < edges[0] || start >= edges[bin_count])
            continue;
        while (hi - lo > 1) {
            unsigned mid = lo + (hi - lo) / 2;
            if (edges[mid] <= start)
                lo = mid;
            else
                hi = mid;
        }
        rx[lo] += b->rx;
        tx[lo] += b->tx;
    }
}

static void put_u32(unsigned char *p, uint32_t v)
{
    int i;
    for (i = 0; i < 4; i++)
        p[i] = (unsigned char)(v >> (8 * i));
}

static void put_u64(unsigned char *p, uint64_t v)
{
    int i;
    for (i = 0; i < 8; i++)
        p[i] = (unsigned char)(v >> (8 * i));
}

static uint32_t get_u32(const unsigned char *p)
{
    uint32_t v = 0;
    int i;
    for (i = 3; i >= 0; i--)
        v = (v << 8) | p[i];
    return v;
}

static uint64_t get_u64(const unsigned char *p)
{
    uint64_t v = 0;
    int i;
    for (i = 7; i >= 0; i--)
        v = (v << 8) | p[i];
    return v;
}

int usage_ledger_save(UsageLedger *l, const char *path)
{
    char tmp[1024];
    unsigned char header[12], rec[RECORD_SIZE];
    uint32_t count = 0;
    unsigned i;
    int ok;
    FILE *f;

    if (strlen(path) + 5 > sizeof(tmp))
        return -1;
    strcpy(tmp, path);
    strcat(tmp, ".tmp");

    for (i = 0; i < USAGE_LEDGER_HOURS; i++)
        if (l->buckets[i].hour != 0)
            count++;

    f = fopen(tmp, "wb");
    if (!f)
        return -1;
    memcpy(header, LEDGER_MAGIC, 4);
    put_u32(header + 4, LEDGER_VERSION);
    put_u32(header + 8, count);
    ok = fwrite(header, 1, sizeof(header), f) == sizeof(header);
    for (i = 0; ok && i < USAGE_LEDGER_HOURS; i++) {
        const UsageBucket *b = &l->buckets[i];
        if (b->hour == 0)
            continue;
        put_u32(rec, b->hour);
        put_u64(rec + 4, b->rx);
        put_u64(rec + 12, b->tx);
        ok = fwrite(rec, 1, sizeof(rec), f) == sizeof(rec);
    }
    if (fclose(f) != 0)
        ok = 0;
    if (ok && rename(tmp, path) != 0) {
        /* Windows rename does not replace an existing file. */
        remove(path);
        ok = rename(tmp, path) == 0;
    }
    if (!ok) {
        remove(tmp);
        return -1;
    }
    l->dirty = 0;
    return 0;
}

int usage_ledger_load(UsageLedger *l, const char *path)
{
    unsigned char header[12], rec[RECORD_SIZE];
    uint32_t count, i;
    uint32_t revision = l->revision + 1;   /* init zeroes it; keep it moving for UI caches */
    FILE *f;

    usage_ledger_init(l);
    l->revision = revision;
    f = fopen(path, "rb");
    if (!f)
        return -1;
    if (fread(header, 1, sizeof(header), f) != sizeof(header) || memcmp(header, LEDGER_MAGIC, 4) != 0
        || get_u32(header + 4) != LEDGER_VERSION || (count = get_u32(header + 8)) > USAGE_LEDGER_HOURS)
        goto fail;
    for (i = 0; i < count; i++) {
        uint32_t hour;
        UsageBucket *b;
        if (fread(rec, 1, sizeof(rec), f) != sizeof(rec))
            goto fail;
        hour = get_u32(rec);
        if (hour == 0)
            goto fail;
        b = &l->buckets[hour % USAGE_LEDGER_HOURS];
        if (b->hour != 0 && b->hour > hour)
            continue;   /* keep the newer hour on a slot collision */
        b->hour = hour;
        b->rx = get_u64(rec + 4);
        b->tx = get_u64(rec + 12);
    }
    fclose(f);
    return 0;

fail:
    fclose(f);
    usage_ledger_init(l);
    l->revision = revision;
    return -1;
}
