// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "net_apps.h"

#include <stdlib.h>
#include <string.h>

typedef struct {
    int32_t  key_pid;
    uint64_t rx_bytes;
    uint64_t tx_bytes;
    unsigned missing;   /* consecutive samples the app was absent */
    int      used;
    int      seen;      /* set during the current sample */
    int      has_rate;  /* rate valid for the current sample */
    double   rx_rate;
    double   tx_rate;
    uint64_t last_active_ns;   /* last sample with a non-zero rate, 0 = never */
} NetAppSlot;

struct PulseNetAppTable {
    PulseNetAppSource source;
    NetAppSlot slots[PULSE_NETAPPS_MAX];
    PulseNetAppCounters scratch[PULSE_NETAPPS_MAX];
    uint64_t last_ns;
    int has_last;
};

#define EVICT_AFTER_MISSING 2

PulseNetAppTable *net_apps_create(const PulseNetAppSource *source)
{
    PulseNetAppTable *t;
    if (!source || !source->list || !source->monotonic_ns)
        return NULL;
    t = calloc(1, sizeof(*t));
    if (!t)
        return NULL;
    t->source = *source;
    return t;
}

void net_apps_destroy(PulseNetAppTable *table)
{
    free(table);
}

void net_apps_reset(PulseNetAppTable *table)
{
    if (!table)
        return;
    memset(table->slots, 0, sizeof(table->slots));
    table->has_last = 0;
    table->last_ns = 0;
}

static NetAppSlot *find_slot(PulseNetAppTable *t, int32_t key)
{
    size_t i;
    for (i = 0; i < PULSE_NETAPPS_MAX; i++) {
        if (t->slots[i].used && t->slots[i].key_pid == key)
            return &t->slots[i];
    }
    return NULL;
}

static NetAppSlot *free_slot(PulseNetAppTable *t)
{
    size_t i;
    for (i = 0; i < PULSE_NETAPPS_MAX; i++) {
        if (!t->slots[i].used)
            return &t->slots[i];
    }
    return NULL;
}

/* True when (total, act) ranks ahead of e: higher rate, then more recent activity. */
static int ranks_ahead(double total, uint64_t act, const PulseNetAppEntry *e, uint64_t e_act)
{
    double et = e->rx_bytes_per_sec + e->tx_bytes_per_sec;
    if (total != et)
        return total > et;
    return act > e_act;
}

/* Inserts `slot` into out[0..*count) (acts[] parallel), keeping at most top_n. */
static void insert_ranked(PulseNetAppEntry *out, uint64_t *acts, size_t *count, size_t top_n,
                          const NetAppSlot *slot)
{
    double total = slot->rx_rate + slot->tx_rate;
    size_t pos = *count;
    size_t j;

    while (pos > 0 && ranks_ahead(total, slot->last_active_ns, &out[pos - 1], acts[pos - 1]))
        pos--;
    if (pos >= top_n)
        return;
    j = *count < top_n ? *count : top_n - 1;
    for (; j > pos; j--) {
        out[j] = out[j - 1];
        acts[j] = acts[j - 1];
    }
    out[pos].pid = slot->key_pid;
    out[pos].rx_bytes_per_sec = slot->rx_rate;
    out[pos].tx_bytes_per_sec = slot->tx_rate;
    acts[pos] = slot->last_active_ns;
    if (*count < top_n)
        (*count)++;
}

MonitorResult net_apps_sample(PulseNetAppTable *t, PulseNetAppEntry *out,
                              size_t top_n, size_t *out_count)
{
    long listed;
    uint64_t now;
    double dt = 0.0;
    size_t i, count = 0;
    uint64_t acts[PULSE_NETAPPS_MAX_TOP];

    if (out_count)
        *out_count = 0;
    if (!t || !out || !out_count)
        return MONITOR_ERROR;
    if (top_n > PULSE_NETAPPS_MAX_TOP)
        top_n = PULSE_NETAPPS_MAX_TOP;

    listed = t->source.list(t->source.ctx, t->scratch, PULSE_NETAPPS_MAX);
    if (listed < 0)
        return MONITOR_UNAVAILABLE;
    if ((size_t)listed > PULSE_NETAPPS_MAX)
        listed = PULSE_NETAPPS_MAX;

    now = t->source.monotonic_ns(t->source.ctx);
    if (t->has_last && now > t->last_ns)
        dt = (double)(now - t->last_ns) / 1e9;
    t->last_ns = now;
    t->has_last = 1;

    for (i = 0; i < PULSE_NETAPPS_MAX; i++) {
        t->slots[i].seen = 0;
        t->slots[i].has_rate = 0;
        t->slots[i].rx_rate = 0.0;
        t->slots[i].tx_rate = 0.0;
    }

    for (i = 0; i < (size_t)listed; i++) {
        const PulseNetAppCounters *c = &t->scratch[i];
        NetAppSlot *slot = find_slot(t, c->key_pid);
        if (!slot) {
            slot = free_slot(t);
            if (!slot)
                continue;   /* table full: ignore until a slot frees up */
            memset(slot, 0, sizeof(*slot));
            slot->used = 1;
            slot->key_pid = c->key_pid;
        } else if (c->rx_bytes >= slot->rx_bytes && c->tx_bytes >= slot->tx_bytes && dt > 0.0) {
            slot->rx_rate = (double)(c->rx_bytes - slot->rx_bytes) / dt;
            slot->tx_rate = (double)(c->tx_bytes - slot->tx_bytes) / dt;
            slot->has_rate = 1;
            if (slot->rx_rate + slot->tx_rate > 0.0)
                slot->last_active_ns = now ? now : 1;
        }
        /* new app, counter decrease or dt 0: (re-)baseline only. A decrease
         * in either direction (rx or tx) re-baselines both. */
        slot->rx_bytes = c->rx_bytes;
        slot->tx_bytes = c->tx_bytes;
        slot->missing = 0;
        slot->seen = 1;
    }

    for (i = 0; i < PULSE_NETAPPS_MAX; i++) {
        NetAppSlot *slot = &t->slots[i];
        if (!slot->used)
            continue;
        if (!slot->seen) {
            if (++slot->missing >= EVICT_AFTER_MISSING)
                slot->used = 0;
            continue;
        }
        /* Once active, an app keeps its row (at 0 when idle or re-baselined)
         * until displaced or evicted. */
        if (top_n > 0 && slot->last_active_ns != 0)
            insert_ranked(out, acts, &count, top_n, slot);
    }

    *out_count = count;
    return MONITOR_OK;
}
