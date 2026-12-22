// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "clip_store.h"

#include <stdio.h>
#include <string.h>

#define CLIP_INDEX_MAGIC 0x504C4354u   /* "TCLP" little-endian */
#define CLIP_INDEX_VERSION 3u
#define CLIP_INDEX_VERSION_V1 1u
#define CLIP_INDEX_VERSION_V2 2u   /* same records as v3; kinds up to FILE only */

static void put_u16(unsigned char *p, uint16_t v)
{
    p[0] = (unsigned char)v;
    p[1] = (unsigned char)(v >> 8);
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

static uint16_t get_u16(const unsigned char *p)
{
    return (uint16_t)(p[0] | (p[1] << 8));
}

static uint32_t get_u32(const unsigned char *p)
{
    uint32_t v = 0;
    int i;
    for (i = 0; i < 4; i++)
        v |= (uint32_t)p[i] << (8 * i);
    return v;
}

static uint64_t get_u64(const unsigned char *p)
{
    uint64_t v = 0;
    int i;
    for (i = 0; i < 8; i++)
        v |= (uint64_t)p[i] << (8 * i);
    return v;
}

static size_t source_len(const char *s)
{
    size_t n = 0;
    while (n < CLIP_SOURCE_MAX - 1 && s[n] != '\0')
        n++;
    return n;
}

void clip_store_init(ClipStore *s, const ClipFileOps *ops)
{
    s->ops = ops;
}

void clip_blob_name(const ClipItem *item, char *buf, size_t size)
{
    const char *ext = item->kind == CLIP_KIND_IMAGE ? "png"
                    : item->kind == CLIP_KIND_PASSWORD ? "sec" : "txt";
    snprintf(buf, size, "%llu.%s", (unsigned long long)item->id, ext);
}

void clip_path_blob_name(const ClipItem *item, char *buf, size_t size)
{
    snprintf(buf, size, "%llu.path", (unsigned long long)item->id);
}

void clip_note_blob_name(const ClipItem *item, char *buf, size_t size)
{
    snprintf(buf, size, "%llu.note", (unsigned long long)item->id);
}

int clip_store_write_blob(ClipStore *s, const ClipItem *item, const void *data, size_t len)
{
    char name[32];
    clip_blob_name(item, name, sizeof(name));
    return s->ops->write_file(s->ops->ctx, name, data, len);
}

int clip_store_write_path(ClipStore *s, const ClipItem *item, const void *data, size_t len)
{
    char name[32];
    clip_path_blob_name(item, name, sizeof(name));
    return s->ops->write_file(s->ops->ctx, name, data, len);
}

int clip_store_write_note(ClipStore *s, const ClipItem *item, const void *note, size_t len)
{
    char name[32];
    clip_note_blob_name(item, name, sizeof(name));
    if (len == 0)
        return s->ops->remove_file(s->ops->ctx, name);
    return s->ops->write_file(s->ops->ctx, name, note, len);
}

int clip_store_remove_blob(ClipStore *s, const ClipItem *item)
{
    char name[32], path_name[32];
    int rc;

    clip_blob_name(item, name, sizeof(name));
    rc = s->ops->remove_file(s->ops->ctx, name);
    /* Absent for everything but Finder-copied images; remove_file already
     * treats "already absent" as success (see ClipFileOps contract). */
    clip_path_blob_name(item, path_name, sizeof(path_name));
    s->ops->remove_file(s->ops->ctx, path_name);
    clip_note_blob_name(item, path_name, sizeof(path_name));
    s->ops->remove_file(s->ops->ctx, path_name);
    return rc;
}

int clip_store_save(ClipStore *s, const ClipHistory *h)
{
    unsigned char *p = s->buf;
    size_t i;

    put_u32(p, CLIP_INDEX_MAGIC);
    put_u32(p + 4, CLIP_INDEX_VERSION);
    put_u32(p + 8, (uint32_t)h->count);
    put_u64(p + 12, h->next_id);
    p += CLIP_INDEX_HEADER_SIZE;

    for (i = 0; i < h->count; i++) {
        const ClipItem *it = &h->items[i];
        size_t len = source_len(it->source_app);

        put_u64(p, it->id);
        put_u32(p + 8, (uint32_t)it->kind);
        put_u64(p + 12, (uint64_t)it->created_unix);
        put_u32(p + 20, it->char_count);
        put_u32(p + 24, it->width);
        put_u32(p + 28, it->height);
        put_u64(p + 32, it->hash);
        put_u64(p + 40, it->byte_size);
        put_u16(p + 48, (uint16_t)len);
        put_u32(p + 50, it->flags);
        put_u64(p + 54, it->pin_order);
        memcpy(p + CLIP_INDEX_RECORD_FIXED, it->source_app, len);
        p += CLIP_INDEX_RECORD_FIXED + len;
    }

    if (s->ops->write_file(s->ops->ctx, CLIP_INDEX_TMP_NAME, s->buf, (size_t)(p - s->buf)) != 0)
        return -1;
    return s->ops->rename_file(s->ops->ctx, CLIP_INDEX_TMP_NAME, CLIP_INDEX_NAME) == 0 ? 0 : -1;
}

/* 1 when buf[0..n) is a complete, valid v1, v2 or v3 index. v1 records have
 * no flags/pin_order (loaded as unpinned); only v3 may hold Password items. */
static int parse(const unsigned char *buf, size_t n, ClipHistory *h)
{
    size_t pos = CLIP_INDEX_HEADER_SIZE;
    size_t fixed;
    uint32_t version, count, i, max_kind = CLIP_KIND_FILE;

    if (n < CLIP_INDEX_HEADER_SIZE || get_u32(buf) != CLIP_INDEX_MAGIC)
        return 0;
    version = get_u32(buf + 4);
    if (version == CLIP_INDEX_VERSION) {
        fixed = CLIP_INDEX_RECORD_FIXED;
        max_kind = CLIP_KIND_PASSWORD;
    } else if (version == CLIP_INDEX_VERSION_V2)
        fixed = CLIP_INDEX_RECORD_FIXED;
    else if (version == CLIP_INDEX_VERSION_V1)
        fixed = CLIP_INDEX_RECORD_FIXED_V1;
    else
        return 0;
    count = get_u32(buf + 8);
    if (count > CLIP_HISTORY_MAX)
        return 0;
    h->next_id = get_u64(buf + 12);

    for (i = 0; i < count; i++) {
        ClipItem *it = &h->items[i];
        const unsigned char *p = buf + pos;
        uint32_t kind;
        uint16_t len;

        if (n - pos < fixed)
            return 0;
        kind = get_u32(p + 8);
        len = get_u16(p + 48);
        if (kind < CLIP_KIND_TEXT || kind > max_kind || len >= CLIP_SOURCE_MAX ||
            n - pos - fixed < len)
            return 0;

        memset(it, 0, sizeof(*it));
        it->id = get_u64(p);
        it->kind = (ClipKind)kind;
        it->created_unix = (int64_t)get_u64(p + 12);
        it->char_count = get_u32(p + 20);
        it->width = get_u32(p + 24);
        it->height = get_u32(p + 28);
        it->hash = get_u64(p + 32);
        it->byte_size = get_u64(p + 40);
        if (fixed == CLIP_INDEX_RECORD_FIXED) {
            int pinned;
            it->flags = get_u32(p + 50) & (CLIP_ITEM_PINNED | CLIP_ITEM_ENCRYPTED);
            pinned = (it->flags & CLIP_ITEM_PINNED) != 0;
            it->pin_order = pinned ? get_u64(p + 54) : 0;
            /* Pinned items must lead the list (clip_history.h invariant). */
            if (pinned && i > 0 && !(h->items[i - 1].flags & CLIP_ITEM_PINNED))
                return 0;
        }
        memcpy(it->source_app, p + fixed, len);
        it->source_app[len] = '\0';
        if (it->id >= h->next_id)
            return 0;
        pos += fixed + len;
    }
    h->count = count;
    return pos == n;
}

ClipLoadResult clip_store_load(ClipStore *s, ClipHistory *h, int64_t now)
{
    long n;
    size_t i, kept;

    clip_history_init(h);
    n = s->ops->read_file(s->ops->ctx, CLIP_INDEX_NAME, s->buf, sizeof(s->buf));
    if (n < 0)
        return s->ops->file_exists(s->ops->ctx, CLIP_INDEX_NAME) ? CLIP_LOAD_ERROR : CLIP_LOAD_EMPTY;

    if (!parse(s->buf, (size_t)n, h)) {
        char aside[48];
        clip_history_init(h);
        /* The old item files are still there: never hand out their ids again. */
        if (now > 0)
            h->next_id = (uint64_t)now << 10;
        snprintf(aside, sizeof(aside), "index.corrupt-%lld", (long long)now);
        s->ops->rename_file(s->ops->ctx, CLIP_INDEX_NAME, aside);
        return CLIP_LOAD_CORRUPT;
    }

    /* Compacts in place, pinned items included (clip_history_remove refuses those). */
    kept = 0;
    for (i = 0; i < h->count; i++) {
        char name[32];
        clip_blob_name(&h->items[i], name, sizeof(name));
        if (s->ops->file_exists(s->ops->ctx, name))
            h->items[kept++] = h->items[i];
    }
    h->count = kept;
    return CLIP_LOAD_OK;
}

typedef struct {
    ClipStore *s;
    const ClipHistory *h;
    int64_t before_unix;
    int removed;
    int recent_aside;   /* a set-aside index younger than before_unix exists */
} OrphanScan;

static void find_recent_aside(void *arg, const char *name, int64_t modified_unix)
{
    OrphanScan *scan = arg;
    if (strncmp(name, "index.corrupt-", 14) == 0 && modified_unix >= scan->before_unix)
        scan->recent_aside = 1;
}

static void remove_if_orphan(void *arg, const char *name, int64_t modified_unix)
{
    OrphanScan *scan = arg;
    const char *p = name;
    uint64_t id = 0;
    size_t i;

    if (modified_unix >= scan->before_unix)
        return;
    if (strncmp(name, "index.corrupt-", 14) != 0) {
        /* "<id>.<ext>" only: anything else in the directory is not ours to remove. */
        for (; *p >= '0' && *p <= '9'; p++)
            id = id * 10 + (uint64_t)(*p - '0');
        if (p == name || *p != '.')
            return;
        for (i = 0; i < scan->h->count; i++)
            if (scan->h->items[i].id == id)
                return;
    }
    if (scan->s->ops->remove_file(scan->s->ops->ctx, name) == 0)
        scan->removed++;
}

void clip_store_remove_orphans(ClipStore *s, const ClipHistory *h, int64_t before_unix)
{
    OrphanScan scan;
    int passes = 8;

    scan.s = s;
    scan.h = h;
    scan.before_unix = before_unix;
    scan.recent_aside = 0;
    /* A damaged index was set aside recently: its item files (pinned ones can be older than
     * any age limit) stay until it has aged out too, so the history can still be restored. */
    s->ops->list_files(s->ops->ctx, find_recent_aside, &scan);
    if (scan.recent_aside)
        return;
    /* A directory listing may skip entries while files are removed from it: go again. */
    do {
        scan.removed = 0;
        s->ops->list_files(s->ops->ctx, remove_if_orphan, &scan);
    } while (scan.removed > 0 && --passes > 0);
}
