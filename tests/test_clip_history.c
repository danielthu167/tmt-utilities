// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "clip_history.h"
#include "test_util.h"

#include <stdio.h>

static ClipHistory g_h;  /* large: keep off the stack */
static int g_removed;
static uint64_t g_last_removed_id;

static void on_removed(const ClipItem *item, void *ctx)
{
    (void)ctx;
    g_removed++;
    g_last_removed_id = item->id;
}

static ClipItem make(ClipKind kind, uint64_t hash, int64_t t, uint64_t size)
{
    ClipItem it;
    memset(&it, 0, sizeof(it));
    it.kind = kind;
    it.hash = hash;
    it.created_unix = t;
    it.byte_size = size;
    return it;
}

static uint64_t add_new(uint64_t hash, int64_t t, uint64_t size)
{
    ClipItem it = make(CLIP_KIND_TEXT, hash, t, size);
    CHECK(clip_history_add(&g_h, &it, on_removed, NULL) == CLIP_ADD_INSERTED);
    return it.id;
}

/* 1 when the list shows exactly these ids, front to back. */
static int order_is(const uint64_t *ids, size_t n)
{
    size_t i;
    if (g_h.count != n)
        return 0;
    for (i = 0; i < n; i++) {
        if (g_h.items[i].id != ids[i])
            return 0;
    }
    return 1;
}

static int is_pinned(uint64_t id)
{
    const ClipItem *it = clip_history_find(&g_h, id);
    return it && (it->flags & CLIP_ITEM_PINNED);
}

static void test_pinning(void)
{
    uint64_t a, b, c, d;

    clip_history_init(&g_h);
    a = add_new(1, 100, 10);
    b = add_new(2, 200, 20);
    c = add_new(3, 300, 30);
    d = add_new(4, 400, 40);
    { const uint64_t o[] = { d, c, b, a }; CHECK(order_is(o, 4)); }

    /* Pin: goes to the top, newest pin first. */
    CHECK(clip_history_set_pinned(&g_h, b, 1) == 1);
    CHECK(clip_history_set_pinned(&g_h, b, 1) == 0);   /* already pinned */
    CHECK(clip_history_set_pinned(&g_h, a, 1) == 1);
    CHECK(clip_history_set_pinned(&g_h, 999, 1) == 0);
    { const uint64_t o[] = { a, b, d, c }; CHECK(order_is(o, 4)); }
    CHECK(is_pinned(a) && is_pinned(b) && !is_pinned(c));
    CHECK(g_h.items[0].pin_order > g_h.items[1].pin_order);

    /* New copies land under the pinned group. */
    {
        uint64_t e = add_new(5, 500, 50);
        const uint64_t o[] = { a, b, e, d, c };
        CHECK(order_is(o, 5));
        /* Dedupe of an unpinned item moves it to the top of the unpinned group. */
        {
            ClipItem again = make(CLIP_KIND_TEXT, 3, 600, 30);
            const uint64_t o2[] = { a, b, c, e, d };
            CHECK(clip_history_add(&g_h, &again, on_removed, NULL) == CLIP_ADD_DEDUPED);
            CHECK(order_is(o2, 5));
        }
        /* Dedupe of a pinned item keeps it pinned and in place, refreshes time/source. */
        {
            ClipItem again = make(CLIP_KIND_TEXT, 2, 700, 20);
            const uint64_t o2[] = { a, b, c, e, d };
            snprintf(again.source_app, sizeof again.source_app, "%s", "com.y");
            CHECK(clip_history_add(&g_h, &again, on_removed, NULL) == CLIP_ADD_DEDUPED);
            CHECK(again.id == b && (again.flags & CLIP_ITEM_PINNED));
            CHECK(order_is(o2, 5));
            CHECK(clip_history_find(&g_h, b)->created_unix == 700);
            CHECK(strcmp(clip_history_find(&g_h, b)->source_app, "com.y") == 0);
        }
        /* Touch of a pinned item does not reorder; of an unpinned one it goes under the pins. */
        {
            const uint64_t o2[] = { a, b, d, c, e };
            CHECK(clip_history_touch(&g_h, b, 800) == 1);
            CHECK(clip_history_touch(&g_h, d, 800) == 1);
            CHECK(order_is(o2, 5));
        }

        /* Reorder: b to the top, then a to the bottom (before_id 0). */
        CHECK(clip_history_move_pinned(&g_h, b, a) == 1);
        { const uint64_t o2[] = { b, a, d, c, e }; CHECK(order_is(o2, 5)); }
        CHECK(clip_history_move_pinned(&g_h, b, 0) == 1);
        { const uint64_t o2[] = { a, b, d, c, e }; CHECK(order_is(o2, 5)); }
        CHECK(g_h.items[0].pin_order > g_h.items[1].pin_order && g_h.items[1].pin_order > 0);
        /* Middle move with the source above the target: pinned d lands between a and b. */
        CHECK(clip_history_set_pinned(&g_h, d, 1) == 1);
        { const uint64_t o2[] = { d, a, b, c, e }; CHECK(order_is(o2, 5)); }
        CHECK(clip_history_move_pinned(&g_h, d, b) == 1);
        { const uint64_t o2[] = { a, d, b, c, e }; CHECK(order_is(o2, 5)); }
        CHECK(g_h.items[0].pin_order == 3 && g_h.items[1].pin_order == 2 && g_h.items[2].pin_order == 1);
        CHECK(clip_history_set_pinned(&g_h, d, 0) == 1);
        { const uint64_t o2[] = { a, b, d, c, e }; CHECK(order_is(o2, 5)); }
        /* Refusals: unpinned item, unpinned target, itself, unknown id. */
        CHECK(clip_history_move_pinned(&g_h, d, a) == 0);
        CHECK(clip_history_move_pinned(&g_h, a, d) == 0);
        CHECK(clip_history_move_pinned(&g_h, a, a) == 0);
        CHECK(clip_history_move_pinned(&g_h, 999, 0) == 0);

        /* Pinned items survive remove, expire, size cap and clear. */
        g_removed = 0;
        CHECK(clip_history_remove(&g_h, a, on_removed, NULL) == 0);
        CHECK(clip_history_expire(&g_h, 100000, 10, on_removed, NULL) == 3);
        { const uint64_t o2[] = { a, b }; CHECK(order_is(o2, 2)); }
        e = add_new(6, 100000, 50);
        /* Pinned bytes (10 + 20) do not count against the cap. */
        CHECK(clip_history_enforce_size(&g_h, 50, on_removed, NULL) == 0);
        CHECK(clip_history_enforce_size(&g_h, 49, on_removed, NULL) == 1);
        { const uint64_t o2[] = { a, b }; CHECK(order_is(o2, 2)); }
        add_new(7, 100001, 1);
        g_removed = 0;
        clip_history_clear(&g_h, on_removed, NULL);
        CHECK(g_removed == 1);
        { const uint64_t o2[] = { a, b }; CHECK(order_is(o2, 2)); }
    }

    /* Unpin: back among the unpinned by time, deletable again. */
    {
        uint64_t f = add_new(8, 150, 1);   /* older than b (800), newer than a (100) */
        CHECK(clip_history_set_pinned(&g_h, b, 0) == 1);
        CHECK(clip_history_set_pinned(&g_h, a, 0) == 1);
        { const uint64_t o[] = { b, f, a }; CHECK(order_is(o, 3)); }
        CHECK(!is_pinned(a) && clip_history_find(&g_h, a)->pin_order == 0);
        CHECK(clip_history_remove(&g_h, a, on_removed, NULL) == 1);
        clip_history_clear(&g_h, on_removed, NULL);
        CHECK(g_h.count == 0);
    }
}

/* Every slot pinned: a new copy is dropped, nothing is evicted. */
static void test_pinned_full(void)
{
    size_t i;
    clip_history_init(&g_h);
    for (i = 0; i < CLIP_HISTORY_MAX; i++) {
        uint64_t id = add_new(90000 + i, (int64_t)i, 1);
        CHECK(clip_history_set_pinned(&g_h, id, 1) == 1);
    }
    {
        ClipItem extra = make(CLIP_KIND_TEXT, 1, 5, 1);
        g_removed = 0;
        CHECK(clip_history_add(&g_h, &extra, on_removed, NULL) == CLIP_ADD_FULL);
        CHECK(extra.id == 0 && g_removed == 0 && g_h.count == CLIP_HISTORY_MAX);
    }
    /* A duplicate of a pinned item is still a dedupe. */
    {
        ClipItem dup = make(CLIP_KIND_TEXT, 90000, 9, 1);
        CHECK(clip_history_add(&g_h, &dup, on_removed, NULL) == CLIP_ADD_DEDUPED);
    }
}

int main(void)
{
    ClipItem a = make(CLIP_KIND_TEXT, 1, 100, 10);
    ClipItem b = make(CLIP_KIND_TEXT, 2, 200, 20);
    ClipItem dup = make(CLIP_KIND_TEXT, 2, 300, 20);
    ClipItem img = make(CLIP_KIND_IMAGE, 2, 400, 30);   /* same hash, other kind */
    size_t i;

    clip_history_init(&g_h);
    CHECK(g_h.count == 0 && g_h.next_id == 1);

    /* Insert: newest first, ids increase. */
    CHECK(clip_history_add(&g_h, &a, on_removed, NULL) == CLIP_ADD_INSERTED);
    CHECK(a.id == 1);
    CHECK(clip_history_add(&g_h, &b, on_removed, NULL) == CLIP_ADD_INSERTED);
    CHECK(b.id == 2);
    CHECK(g_h.count == 2 && g_h.items[0].id == 2 && g_h.items[1].id == 1);

    /* Same hash + kind as newest: dedupe, timestamp refreshed, id reported. */
    CHECK(clip_history_add(&g_h, &dup, on_removed, NULL) == CLIP_ADD_DEDUPED);
    CHECK(dup.id == 2 && g_h.count == 2 && g_h.items[0].created_unix == 300);

    /* Same content as an OLDER item (a, hash 1): that card moves to the front
     * with the new time and source app; no new card, nothing removed. */
    {
        ClipItem again = make(CLIP_KIND_TEXT, 1, 350, 10);
        snprintf(again.source_app, sizeof again.source_app, "%s", "com.x");
        g_removed = 0;
        CHECK(clip_history_add(&g_h, &again, on_removed, NULL) == CLIP_ADD_DEDUPED);
        CHECK(again.id == 1 && g_h.count == 2 && g_removed == 0);
        CHECK(g_h.items[0].id == 1 && g_h.items[0].created_unix == 350);
        CHECK(strcmp(g_h.items[0].source_app, "com.x") == 0);
        CHECK(g_h.items[1].id == 2);
        /* Restore the order the rest of this test expects (b newest). */
        CHECK(clip_history_touch(&g_h, 2, 300) == 1);
    }

    /* Same hash, different kind: not a duplicate. */
    CHECK(clip_history_add(&g_h, &img, on_removed, NULL) == CLIP_ADD_INSERTED);
    CHECK(g_h.count == 3 && g_h.items[0].kind == CLIP_KIND_IMAGE);
    CHECK(clip_history_total_bytes(&g_h) == 60);

    /* Touch moves an older item to the front with a new time. */
    CHECK(clip_history_touch(&g_h, 1, 500) == 1);
    CHECK(g_h.items[0].id == 1 && g_h.items[0].created_unix == 500);
    CHECK(clip_history_touch(&g_h, 999, 500) == 0);
    CHECK(clip_history_find(&g_h, 2) != NULL && clip_history_find(&g_h, 999) == NULL);

    /* Expire (now=1000, max age 650): only b (t=300, age 700) leaves; img (t=400) stays. */
    g_removed = 0;
    CHECK(clip_history_expire(&g_h, 1000, 650, on_removed, NULL) == 1);
    CHECK(g_removed == 1 && g_last_removed_id == 2);
    CHECK(g_h.count == 2);

    /* Size cap removes oldest (last) first until under the cap. total = 10 + 30 = 40. */
    g_removed = 0;
    CHECK(clip_history_enforce_size(&g_h, 35, on_removed, NULL) == 1);
    CHECK(g_h.count == 1 && g_h.items[0].id == 1 && g_removed == 1);
    CHECK(clip_history_enforce_size(&g_h, 35, on_removed, NULL) == 0);

    /* Remove by id. */
    CHECK(clip_history_remove(&g_h, 1, on_removed, NULL) == 1);
    CHECK(g_h.count == 0);
    CHECK(clip_history_remove(&g_h, 1, on_removed, NULL) == 0);

    /* Picker id-based lookup: an id keeps resolving to the same item (same
     * hash) even after the history changes underneath it (new insert at the
     * front, another item expiring) -- this is what the picker panel relies
     * on instead of a row index, since the index of an item can shift while
     * the panel is open. */
    {
        /* y is the oldest (created_unix 10000) so it is the one that expires
         * below; x and z are recent enough to survive that expiry. */
        ClipItem x = make(CLIP_KIND_TEXT, 5001, 20000, 5);
        ClipItem y = make(CLIP_KIND_TEXT, 5002, 10000, 5);
        ClipItem z;
        const ClipItem *found;

        CHECK(clip_history_add(&g_h, &x, on_removed, NULL) == CLIP_ADD_INSERTED);
        CHECK(clip_history_add(&g_h, &y, on_removed, NULL) == CLIP_ADD_INSERTED);
        CHECK(g_h.items[0].id == y.id && g_h.items[1].id == x.id);

        /* A new capture inserts at the front, shifting x's index from 1 to 2:
         * looking x up by id must still find the same item (by hash). */
        z = make(CLIP_KIND_TEXT, 5003, 20001, 5);
        CHECK(clip_history_add(&g_h, &z, on_removed, NULL) == CLIP_ADD_INSERTED);
        CHECK(g_h.items[2].id == x.id);
        found = clip_history_find(&g_h, x.id);
        CHECK(found != NULL && found->hash == 5001);

        /* Expiring y (an unrelated, much older item) must not disturb x's id
         * lookup: x still resolves to the same item after the array shifts. */
        g_removed = 0;
        CHECK(clip_history_expire(&g_h, 20002, 100, on_removed, NULL) == 1);
        CHECK(g_last_removed_id == y.id);
        found = clip_history_find(&g_h, x.id);
        CHECK(found != NULL && found->hash == 5001);
        /* y is gone: its id no longer resolves. */
        CHECK(clip_history_find(&g_h, y.id) == NULL);

        /* Leave the history empty again for the hard-cap test below. */
        clip_history_clear(&g_h, on_removed, NULL);
        CHECK(g_h.count == 0);
    }

    /* Load-time merge: keep the frontmost of each kind+hash, report the rest. */
    {
        ClipItem m0 = make(CLIP_KIND_TEXT, 7, 40, 1);
        ClipItem m1 = make(CLIP_KIND_TEXT, 8, 30, 1);
        ClipItem m2 = make(CLIP_KIND_TEXT, 7, 20, 1);
        ClipItem m3 = make(CLIP_KIND_IMAGE, 7, 10, 1);
        m0.id = 10;
        m1.id = 11;
        m2.id = 12;
        m3.id = 13;
        g_h.items[0] = m0;
        g_h.items[1] = m1;
        g_h.items[2] = m2;
        g_h.items[3] = m3;
        g_h.count = 4;
        g_h.next_id = 14;
        g_removed = 0;
        CHECK(clip_history_merge_duplicates(&g_h, on_removed, NULL) == 1);
        CHECK(g_removed == 1 && g_last_removed_id == 12);
        CHECK(g_h.count == 3);
        CHECK(g_h.items[0].id == 10 && g_h.items[1].id == 11 && g_h.items[2].id == 13);
        CHECK(clip_history_merge_duplicates(&g_h, on_removed, NULL) == 0);
        clip_history_clear(&g_h, on_removed, NULL);
    }

    /* Hard cap: the oldest item is evicted and reported. */
    g_removed = 0;
    for (i = 0; i < CLIP_HISTORY_MAX + 1; i++) {
        ClipItem it = make(CLIP_KIND_TEXT, 1000 + i, (int64_t)i, 1);
        clip_history_add(&g_h, &it, on_removed, NULL);
    }
    CHECK(g_h.count == CLIP_HISTORY_MAX);
    CHECK(g_removed == 1);
    CHECK(g_h.items[CLIP_HISTORY_MAX - 1].hash == 1001);   /* hash 1000 was evicted */

    /* Clear reports every item. */
    g_removed = 0;
    clip_history_clear(&g_h, on_removed, NULL);
    CHECK(g_h.count == 0 && g_removed == CLIP_HISTORY_MAX);
    CHECK(g_h.next_id > 1);   /* ids are never reused */

    test_pinning();
    test_pinned_full();

    return TEST_RESULT();
}
