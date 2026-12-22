// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "clip_history.h"

#include <string.h>

static void report(const ClipItem *item, ClipRemovedFn on_removed, void *ctx)
{
    if (on_removed)
        on_removed(item, ctx);
}

static int is_pinned(const ClipItem *item)
{
    return (item->flags & CLIP_ITEM_PINNED) != 0;
}

static void remove_at(ClipHistory *h, size_t i)
{
    memmove(&h->items[i], &h->items[i + 1], (h->count - i - 1) * sizeof(ClipItem));
    h->count--;
}

static void insert_at(ClipHistory *h, size_t i, const ClipItem *item)
{
    memmove(&h->items[i + 1], &h->items[i], (h->count - i) * sizeof(ClipItem));
    h->items[i] = *item;
    h->count++;
}

/* Takes the item at `from` out and puts it back at `to` (an index in the
 * list without it). */
static void move_item(ClipHistory *h, size_t from, size_t to)
{
    ClipItem item = h->items[from];
    remove_at(h, from);
    insert_at(h, to, &item);
}

/* Pinned items always form the front of the list. */
static size_t pinned_count(const ClipHistory *h)
{
    size_t n = 0;
    while (n < h->count && is_pinned(&h->items[n]))
        n++;
    return n;
}

static long index_of(const ClipHistory *h, uint64_t id)
{
    size_t i;
    for (i = 0; i < h->count; i++) {
        if (h->items[i].id == id)
            return (long)i;
    }
    return -1;
}

void clip_history_init(ClipHistory *h)
{
    h->count = 0;
    h->next_id = 1;
}

/* Index of the first item (frontmost) with this kind + hash, or -1. */
static long index_of_same(const ClipHistory *h, ClipKind kind, uint64_t hash, size_t end)
{
    size_t i;
    for (i = 0; i < end; i++) {
        if (h->items[i].kind == kind && h->items[i].hash == hash)
            return (long)i;
    }
    return -1;
}

ClipAddResult clip_history_add(ClipHistory *h, ClipItem *item, ClipRemovedFn on_removed, void *ctx)
{
    long same = index_of_same(h, item->kind, item->hash, h->count);
    size_t pinned = pinned_count(h);

    if (same >= 0) {
        ClipItem *existing = &h->items[same];
        existing->created_unix = item->created_unix;
        memcpy(existing->source_app, item->source_app, sizeof existing->source_app);
        *item = *existing;
        if (!is_pinned(existing))
            move_item(h, (size_t)same, pinned);
        return CLIP_ADD_DEDUPED;
    }

    if (h->count == CLIP_HISTORY_MAX) {
        ClipItem evicted;
        if (pinned == h->count)
            return CLIP_ADD_FULL;
        evicted = h->items[h->count - 1];
        h->count--;
        report(&evicted, on_removed, ctx);
    }

    item->id = h->next_id++;
    insert_at(h, pinned, item);
    return CLIP_ADD_INSERTED;
}

size_t clip_history_merge_duplicates(ClipHistory *h, ClipRemovedFn on_removed, void *ctx)
{
    size_t removed = 0;
    size_t i = 1;

    while (i < h->count) {
        if (!is_pinned(&h->items[i]) && index_of_same(h, h->items[i].kind, h->items[i].hash, i) >= 0) {
            /* Report before remove_at shifts the next item into slot i. */
            ClipItem item = h->items[i];
            remove_at(h, i);
            report(&item, on_removed, ctx);
            removed++;
        } else {
            i++;
        }
    }
    return removed;
}

int clip_history_touch(ClipHistory *h, uint64_t id, int64_t now)
{
    long i = index_of(h, id);

    if (i < 0)
        return 0;
    h->items[i].created_unix = now;
    if (!is_pinned(&h->items[i]))
        move_item(h, (size_t)i, pinned_count(h));
    return 1;
}

int clip_history_remove(ClipHistory *h, uint64_t id, ClipRemovedFn on_removed, void *ctx)
{
    long i = index_of(h, id);
    ClipItem item;

    if (i < 0 || is_pinned(&h->items[i]))
        return 0;
    item = h->items[i];
    remove_at(h, (size_t)i);
    report(&item, on_removed, ctx);
    return 1;
}

const ClipItem *clip_history_find(const ClipHistory *h, uint64_t id)
{
    long i = index_of(h, id);
    return i < 0 ? NULL : &h->items[i];
}

int clip_history_set_pinned(ClipHistory *h, uint64_t id, int pinned)
{
    long i = index_of(h, id);
    size_t n, to;

    if (i < 0 || is_pinned(&h->items[i]) == (pinned != 0))
        return 0;
    if (pinned) {
        /* The top of the group holds the largest pin_order. */
        uint64_t top = h->items[0].flags & CLIP_ITEM_PINNED ? h->items[0].pin_order : 0;
        h->items[i].flags |= CLIP_ITEM_PINNED;
        h->items[i].pin_order = top + 1;
        move_item(h, (size_t)i, 0);
        return 1;
    }

    h->items[i].flags &= ~CLIP_ITEM_PINNED;
    h->items[i].pin_order = 0;
    {
        ClipItem item = h->items[i];
        remove_at(h, (size_t)i);
        n = pinned_count(h);
        for (to = n; to < h->count; to++) {
            if (h->items[to].created_unix <= item.created_unix)
                break;
        }
        insert_at(h, to, &item);
    }
    return 1;
}

int clip_history_move_pinned(ClipHistory *h, uint64_t id, uint64_t before_id)
{
    long from = index_of(h, id);
    long before = before_id ? index_of(h, before_id) : -1;
    size_t n, to, i;

    if (from < 0 || !is_pinned(&h->items[from]) || before_id == id)
        return 0;
    if (before_id && (before < 0 || !is_pinned(&h->items[before])))
        return 0;

    n = pinned_count(h);
    if (before_id)
        to = (size_t)(before > from ? before - 1 : before);
    else
        to = n - 1;
    move_item(h, (size_t)from, to);
    for (i = 0; i < n; i++)
        h->items[i].pin_order = (uint64_t)(n - i);
    return 1;
}

size_t clip_history_expire(ClipHistory *h, int64_t now, int64_t max_age_sec,
                           ClipRemovedFn on_removed, void *ctx)
{
    size_t removed = 0;
    size_t i = h->count;

    while (i > 0) {
        i--;
        if (!is_pinned(&h->items[i]) && now - h->items[i].created_unix > max_age_sec) {
            ClipItem item = h->items[i];
            remove_at(h, i);
            report(&item, on_removed, ctx);
            removed++;
        }
    }
    return removed;
}

uint64_t clip_history_total_bytes(const ClipHistory *h)
{
    uint64_t total = 0;
    size_t i;
    for (i = 0; i < h->count; i++)
        total += h->items[i].byte_size;
    return total;
}

size_t clip_history_enforce_size(ClipHistory *h, uint64_t max_bytes,
                                 ClipRemovedFn on_removed, void *ctx)
{
    size_t pinned = pinned_count(h);
    uint64_t total = 0;
    size_t removed = 0;
    size_t i;

    for (i = pinned; i < h->count; i++)
        total += h->items[i].byte_size;
    while (total > max_bytes && h->count > pinned) {
        ClipItem item = h->items[h->count - 1];
        h->count--;
        total -= item.byte_size;
        report(&item, on_removed, ctx);
        removed++;
    }
    return removed;
}

void clip_history_clear(ClipHistory *h, ClipRemovedFn on_removed, void *ctx)
{
    size_t pinned = pinned_count(h);
    size_t i;
    for (i = pinned; i < h->count; i++)
        report(&h->items[i], on_removed, ctx);
    h->count = pinned;
}
