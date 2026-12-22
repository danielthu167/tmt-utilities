// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/*
 * In-memory clipboard history. No allocation: the list is a fixed array owned
 * by the caller. Pinned items (CLIP_ITEM_PINNED) come first, highest
 * pin_order first; the rest follow, newest first. Pinned items never leave
 * the list on their own: expiry, the size cap, eviction, clear and remove
 * all skip them. Every item that leaves the list is reported through
 * ClipRemovedFn so the caller can delete its blob.
 */
#ifndef TMT_CLIP_HISTORY_H
#define TMT_CLIP_HISTORY_H

#include "clip_types.h"

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    ClipItem items[CLIP_HISTORY_MAX];   /* pinned group first, then newest first */
    size_t count;
    uint64_t next_id;
} ClipHistory;

typedef enum {
    CLIP_ADD_INSERTED,
    CLIP_ADD_DEDUPED,
    CLIP_ADD_FULL        /* every slot is pinned: nothing added, item->id untouched */
} ClipAddResult;

typedef void (*ClipRemovedFn)(const ClipItem *item, void *ctx);

void clip_history_init(ClipHistory *h);

/* Inserts *item right under the pinned group and assigns item->id. If any
 * item already has the same kind and hash, no new item is added: that item
 * takes item's created_unix and source_app (keeping its id, blob and pin)
 * and moves to the top of the unpinned items (a pinned one stays where it
 * is); *item is overwritten with it and CLIP_ADD_DEDUPED is returned;
 * nothing is removed. Otherwise a full list evicts the oldest unpinned item
 * first, or returns CLIP_ADD_FULL when every item is pinned. */
ClipAddResult clip_history_add(ClipHistory *h, ClipItem *item, ClipRemovedFn on_removed, void *ctx);

/* Collapses duplicates (same kind + hash) left by older versions: keeps the
 * frontmost (newest) of each and removes the rest, reporting each removed
 * item. Returns the number removed. Meant to run once after loading. */
size_t clip_history_merge_duplicates(ClipHistory *h, ClipRemovedFn on_removed, void *ctx);

/* Sets created_unix = now and moves the item to the top of the unpinned
 * items (a pinned item keeps its place). 1 if found. */
int clip_history_touch(ClipHistory *h, uint64_t id, int64_t now);

/* 1 if the item existed and was removed; a pinned item is refused (0). */
int clip_history_remove(ClipHistory *h, uint64_t id, ClipRemovedFn on_removed, void *ctx);

const ClipItem *clip_history_find(const ClipHistory *h, uint64_t id);

/* Pins (to the top of the pinned group) or unpins (back among the unpinned
 * items by created_unix). 1 if the state changed. */
int clip_history_set_pinned(ClipHistory *h, uint64_t id, int pinned);

/* Moves pinned item `id` right above pinned item `before_id` (0 = bottom of
 * the pinned group) and renumbers the group's pin_order. 0 when either is
 * not pinned, unknown, or the same item. */
int clip_history_move_pinned(ClipHistory *h, uint64_t id, uint64_t before_id);

/* Removes unpinned items with now - created_unix > max_age_sec. Returns the count. */
size_t clip_history_expire(ClipHistory *h, int64_t now, int64_t max_age_sec,
                           ClipRemovedFn on_removed, void *ctx);

/* Removes the oldest unpinned items until their payload total is <= max_bytes
 * (pinned bytes are not counted). */
size_t clip_history_enforce_size(ClipHistory *h, uint64_t max_bytes,
                                 ClipRemovedFn on_removed, void *ctx);

/* Payload total of every item, pinned included. */
uint64_t clip_history_total_bytes(const ClipHistory *h);

/* Removes every unpinned item; next_id keeps counting so ids are never reused. */
void clip_history_clear(ClipHistory *h, ClipRemovedFn on_removed, void *ctx);

#ifdef __cplusplus
}
#endif

#endif
