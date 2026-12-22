// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "clip_store.h"
#include "test_util.h"

#include <stdio.h>

/* In-memory fake file system. */
#define FAKE_FILES 16
#define FAKE_CAP 8192
typedef struct {
    int used;
    char name[64];
    unsigned char data[FAKE_CAP];
    size_t len;
} FakeFile;

static FakeFile g_files[FAKE_FILES];
static int g_fail_writes, g_fail_reads;
static int64_t g_mtime;   /* reported for every file */
static const char *g_recent_name;   /* this file is reported 1000 s newer */

static FakeFile *find(const char *name)
{
    int i;
    for (i = 0; i < FAKE_FILES; i++)
        if (g_files[i].used && strcmp(g_files[i].name, name) == 0)
            return &g_files[i];
    return NULL;
}

static long fake_read(void *ctx, const char *name, unsigned char *buf, size_t cap)
{
    FakeFile *f = find(name);
    size_t n;
    (void)ctx;
    if (!f || g_fail_reads)
        return -1;
    n = f->len < cap ? f->len : cap;
    memcpy(buf, f->data, n);
    return (long)n;
}

static int fake_write(void *ctx, const char *name, const unsigned char *data, size_t len)
{
    FakeFile *f = find(name);
    int i;
    (void)ctx;
    if (g_fail_writes || len > FAKE_CAP)
        return -1;
    for (i = 0; !f && i < FAKE_FILES; i++) {
        if (!g_files[i].used) {
            f = &g_files[i];
            f->used = 1;
            snprintf(f->name, sizeof(f->name), "%s", name);
        }
    }
    if (!f)
        return -1;
    memcpy(f->data, data, len);
    f->len = len;
    return 0;
}

static int fake_remove(void *ctx, const char *name)
{
    FakeFile *f = find(name);
    (void)ctx;
    if (f)
        f->used = 0;
    return 0;
}

static int fake_rename(void *ctx, const char *from, const char *to)
{
    FakeFile *f = find(from);
    (void)ctx;
    if (!f)
        return -1;
    fake_remove(NULL, to);
    snprintf(f->name, sizeof(f->name), "%s", to);
    return 0;
}

static int fake_exists(void *ctx, const char *name)
{
    (void)ctx;
    return find(name) != NULL;
}

static void fake_list(void *ctx, void (*fn)(void *, const char *, int64_t), void *arg)
{
    int i;
    (void)ctx;
    for (i = 0; i < FAKE_FILES; i++) {
        if (g_files[i].used) {
            char name[64];
            snprintf(name, sizeof(name), "%s", g_files[i].name);   /* fn may remove the file */
            fn(arg, name, g_mtime + (g_recent_name && strcmp(name, g_recent_name) == 0 ? 1000 : 0));
        }
    }
}

static const ClipFileOps g_ops = { NULL, fake_read, fake_write, fake_rename, fake_remove, fake_exists, fake_list };
static ClipStore g_store;
static ClipHistory g_h, g_loaded;

static void reset_fs(void)
{
    memset(g_files, 0, sizeof(g_files));
    g_fail_writes = 0;
    g_fail_reads = 0;
    g_mtime = 0;
}

static ClipItem make(ClipKind kind, uint64_t hash, const char *source)
{
    ClipItem it;
    memset(&it, 0, sizeof(it));
    it.kind = kind;
    it.hash = hash;
    it.created_unix = 1700000000 + (int64_t)hash;
    it.char_count = 5;
    it.width = kind == CLIP_KIND_IMAGE ? 602 : 0;
    it.height = kind == CLIP_KIND_IMAGE ? 210 : 0;
    it.byte_size = 5;
    snprintf(it.source_app, sizeof(it.source_app), "%s", source);
    return it;
}

int main(void)
{
    ClipItem a = make(CLIP_KIND_TEXT, 1, "com.microsoft.VSCode");
    ClipItem b = make(CLIP_KIND_IMAGE, 2, "");
    char name[64];

    clip_store_init(&g_store, &g_ops);

    /* Missing index: empty history. */
    reset_fs();
    CHECK(clip_store_load(&g_store, &g_loaded, 0) == CLIP_LOAD_EMPTY);
    CHECK(g_loaded.count == 0);

    /* Blob names. */
    a.id = 7;
    clip_blob_name(&a, name, sizeof(name));
    CHECK_STR(name, "7.txt");
    clip_path_blob_name(&a, name, sizeof(name));
    CHECK_STR(name, "7.path");
    b.id = 8;
    clip_blob_name(&b, name, sizeof(name));
    CHECK_STR(name, "8.png");

    /* Round trip. */
    reset_fs();
    clip_history_init(&g_h);
    clip_history_add(&g_h, &a, NULL, NULL);
    clip_history_add(&g_h, &b, NULL, NULL);
    CHECK(clip_store_write_blob(&g_store, &a, "hello", 5) == 0);
    CHECK(clip_store_write_blob(&g_store, &b, "\x89PNG!", 5) == 0);
    CHECK(clip_store_save(&g_store, &g_h) == 0);
    CHECK(fake_exists(NULL, CLIP_INDEX_NAME) && !fake_exists(NULL, CLIP_INDEX_TMP_NAME));
    CHECK(clip_store_load(&g_store, &g_loaded, 0) == CLIP_LOAD_OK);
    CHECK(g_loaded.count == 2 && g_loaded.next_id == g_h.next_id);
    CHECK(g_loaded.items[0].id == b.id && g_loaded.items[0].kind == CLIP_KIND_IMAGE);
    CHECK(g_loaded.items[0].width == 602 && g_loaded.items[0].height == 210);
    CHECK(g_loaded.items[1].created_unix == a.created_unix && g_loaded.items[1].hash == 1);
    CHECK_STR(g_loaded.items[1].source_app, "com.microsoft.VSCode");
    CHECK_STR(g_loaded.items[0].source_app, "");

    /* A missing blob drops its entry on load. */
    clip_store_remove_blob(&g_store, &a);
    CHECK(clip_store_load(&g_store, &g_loaded, 0) == CLIP_LOAD_OK);
    CHECK(g_loaded.count == 1 && g_loaded.items[0].id == b.id);

    /* A failed write keeps the previous index intact. */
    g_fail_writes = 1;
    CHECK(clip_store_save(&g_store, &g_h) != 0);
    g_fail_writes = 0;
    CHECK(fake_exists(NULL, CLIP_INDEX_NAME));

    /* Corrupt index (bad magic): empty history, file renamed aside. */
    find(CLIP_INDEX_NAME)->data[0] ^= 0xFF;
    CHECK(clip_store_load(&g_store, &g_loaded, 123) == CLIP_LOAD_CORRUPT);
    /* The item files are still there: their ids are not handed out again. */
    CHECK(g_loaded.count == 0 && g_loaded.next_id == ((uint64_t)123 << 10));
    CHECK(!fake_exists(NULL, CLIP_INDEX_NAME));
    CHECK(fake_exists(NULL, "index.corrupt-123"));

    /* Unknown version and truncated files are corrupt too. */
    CHECK(clip_store_save(&g_store, &g_h) == 0);
    find(CLIP_INDEX_NAME)->data[4] = 4;
    CHECK(clip_store_load(&g_store, &g_loaded, 124) == CLIP_LOAD_CORRUPT);
    CHECK(clip_store_save(&g_store, &g_h) == 0);
    find(CLIP_INDEX_NAME)->len -= 3;
    CHECK(clip_store_load(&g_store, &g_loaded, 125) == CLIP_LOAD_CORRUPT);

    /* Path sidecar: written next to the blob; write+remove removes both, and
     * removing again (sidecar already absent) is not an error. */
    {
        ClipItem img = make(CLIP_KIND_IMAGE, 6, "com.apple.finder");
        char blob[64], sidecar[64];
        reset_fs();
        clip_history_init(&g_h);
        clip_history_add(&g_h, &img, NULL, NULL);
        clip_blob_name(&img, blob, sizeof(blob));
        clip_path_blob_name(&img, sidecar, sizeof(sidecar));
        CHECK(clip_store_write_blob(&g_store, &img, "\x89PNG!", 5) == 0);
        CHECK(clip_store_write_path(&g_store, &img, "/Users/x/Desktop/a.png", 22) == 0);
        CHECK(fake_exists(NULL, blob) && fake_exists(NULL, sidecar));
        CHECK(clip_store_remove_blob(&g_store, &img) == 0);
        CHECK(!fake_exists(NULL, blob) && !fake_exists(NULL, sidecar));
        CHECK(clip_store_remove_blob(&g_store, &img) == 0);
    }

    /* Note sidecar: "<id>.note"; empty note removes it; remove_blob removes it too. */
    {
        ClipItem img = make(CLIP_KIND_IMAGE, 9, "com.apple.finder");
        char blob[64], note[64];
        img.id = 9;
        clip_note_blob_name(&img, note, sizeof(note));
        CHECK_STR(note, "9.note");
        reset_fs();
        clip_blob_name(&img, blob, sizeof(blob));
        CHECK(clip_store_write_blob(&g_store, &img, "\x89PNG!", 5) == 0);
        CHECK(clip_store_write_note(&g_store, &img, "h\xc3\xb3\x61 \xc4\x91\xc6\xa1n", 10) == 0);
        CHECK(fake_exists(NULL, note) && find(note)->len == 10);
        CHECK(clip_store_write_note(&g_store, &img, "", 0) == 0);
        CHECK(!fake_exists(NULL, note));
        CHECK(clip_store_write_note(&g_store, &img, "", 0) == 0);   /* already absent */
        CHECK(clip_store_write_note(&g_store, &img, "x", 1) == 0);
        CHECK(clip_store_remove_blob(&g_store, &img) == 0);
        CHECK(!fake_exists(NULL, blob) && !fake_exists(NULL, note));
    }

    /* clip_store_load does not require the sidecar: a missing .path file is normal. */
    {
        ClipItem img = make(CLIP_KIND_IMAGE, 7, "com.apple.finder");
        reset_fs();
        clip_history_init(&g_h);
        clip_history_add(&g_h, &img, NULL, NULL);
        CHECK(clip_store_write_blob(&g_store, &img, "\x89PNG!", 5) == 0);
        CHECK(clip_store_save(&g_store, &g_h) == 0);
        CHECK(clip_store_load(&g_store, &g_loaded, 0) == CLIP_LOAD_OK);
        CHECK(g_loaded.count == 1 && g_loaded.items[0].id == img.id);
    }

    /* Link and File kinds round-trip and use .txt blobs. */
    {
        ClipItem l = make(CLIP_KIND_LINK, 3, "com.google.Chrome");
        ClipItem f = make(CLIP_KIND_FILE, 4, "com.apple.finder");
        reset_fs();
        clip_history_init(&g_h);
        clip_history_add(&g_h, &l, NULL, NULL);
        clip_history_add(&g_h, &f, NULL, NULL);
        clip_blob_name(&l, name, sizeof(name));
        CHECK(strstr(name, ".txt") != NULL);
        clip_blob_name(&f, name, sizeof(name));
        CHECK(strstr(name, ".txt") != NULL);
        CHECK(clip_store_write_blob(&g_store, &l, "https://a.b", 11) == 0);
        CHECK(clip_store_write_blob(&g_store, &f, "file:///x", 9) == 0);
        CHECK(clip_store_save(&g_store, &g_h) == 0);
        CHECK(clip_store_load(&g_store, &g_loaded, 0) == CLIP_LOAD_OK);
        CHECK(g_loaded.count == 2);
        CHECK(g_loaded.items[0].kind == CLIP_KIND_FILE && g_loaded.items[1].kind == CLIP_KIND_LINK);
    }

    /* Password: ".sec" blob, kind and ENCRYPTED flag round-trip, pinned or not. */
    {
        ClipItem s = make(CLIP_KIND_PASSWORD, 21, "com.1password.1password");
        ClipItem t = make(CLIP_KIND_PASSWORD, 22, "com.apple.Passwords");
        s.flags = CLIP_ITEM_ENCRYPTED;
        t.flags = CLIP_ITEM_ENCRYPTED;
        reset_fs();
        clip_history_init(&g_h);
        clip_history_add(&g_h, &s, NULL, NULL);
        clip_history_add(&g_h, &t, NULL, NULL);
        CHECK(clip_history_set_pinned(&g_h, s.id, 1) == 1);
        clip_blob_name(&s, name, sizeof(name));
        CHECK(strstr(name, ".sec") != NULL);
        CHECK(clip_store_write_blob(&g_store, &s, "cipher-s", 8) == 0);
        CHECK(clip_store_write_blob(&g_store, &t, "cipher-t", 8) == 0);
        CHECK(clip_store_save(&g_store, &g_h) == 0);
        CHECK(clip_store_load(&g_store, &g_loaded, 0) == CLIP_LOAD_OK);
        CHECK(g_loaded.count == 2);
        CHECK(g_loaded.items[0].id == s.id && g_loaded.items[0].kind == CLIP_KIND_PASSWORD);
        CHECK(g_loaded.items[0].flags == (CLIP_ITEM_PINNED | CLIP_ITEM_ENCRYPTED));
        CHECK(g_loaded.items[0].pin_order != 0);
        CHECK(g_loaded.items[1].flags == CLIP_ITEM_ENCRYPTED && g_loaded.items[1].pin_order == 0);

        /* An encrypted, unpinned item after a pinned one keeps the pin invariant. */
        CHECK(g_loaded.items[1].id == t.id && !(g_loaded.items[1].flags & CLIP_ITEM_PINNED));

        /* PASSWORD only exists from v3: the same records labelled v2 are corrupt. */
        find(CLIP_INDEX_NAME)->data[4] = 2;
        CHECK(clip_store_load(&g_store, &g_loaded, 128) == CLIP_LOAD_CORRUPT);
        CHECK(clip_store_save(&g_store, &g_h) == 0);

        /* A kind past PASSWORD is corrupt. */
        find(CLIP_INDEX_NAME)->data[CLIP_INDEX_HEADER_SIZE + 8] = (unsigned char)(CLIP_KIND_PASSWORD + 1);
        CHECK(clip_store_load(&g_store, &g_loaded, 127) == CLIP_LOAD_CORRUPT);
    }

    /* Pins round-trip: flags, pin_order and order are kept; saves write v3. */
    {
        ClipItem p = make(CLIP_KIND_TEXT, 11, "com.a");
        ClipItem q = make(CLIP_KIND_TEXT, 12, "com.b");
        ClipItem r = make(CLIP_KIND_TEXT, 13, "com.c");
        reset_fs();
        clip_history_init(&g_h);
        clip_history_add(&g_h, &p, NULL, NULL);
        clip_history_add(&g_h, &q, NULL, NULL);
        clip_history_add(&g_h, &r, NULL, NULL);
        CHECK(clip_history_set_pinned(&g_h, p.id, 1) == 1);
        CHECK(clip_history_set_pinned(&g_h, q.id, 1) == 1);
        CHECK(clip_store_write_blob(&g_store, &p, "p", 1) == 0);
        CHECK(clip_store_write_blob(&g_store, &q, "q", 1) == 0);
        CHECK(clip_store_write_blob(&g_store, &r, "r", 1) == 0);
        CHECK(clip_store_save(&g_store, &g_h) == 0);
        CHECK(find(CLIP_INDEX_NAME)->data[4] == 3);
        CHECK(clip_store_load(&g_store, &g_loaded, 0) == CLIP_LOAD_OK);
        CHECK(g_loaded.count == 3);
        CHECK(g_loaded.items[0].id == q.id && g_loaded.items[1].id == p.id && g_loaded.items[2].id == r.id);
        CHECK(g_loaded.items[0].flags == CLIP_ITEM_PINNED && g_loaded.items[1].flags == CLIP_ITEM_PINNED);
        CHECK(g_loaded.items[2].flags == 0 && g_loaded.items[2].pin_order == 0);
        CHECK(g_loaded.items[0].pin_order == g_h.items[0].pin_order &&
              g_loaded.items[1].pin_order == g_h.items[1].pin_order);
        CHECK_STR(g_loaded.items[2].source_app, "com.c");

        /* A pinned record after an unpinned one breaks the invariant: corrupt. */
        {
            ClipItem tmp = g_h.items[1];
            g_h.items[1] = g_h.items[2];
            g_h.items[2] = tmp;
            CHECK(clip_store_save(&g_store, &g_h) == 0);
            CHECK(clip_store_load(&g_store, &g_loaded, 126) == CLIP_LOAD_CORRUPT);
        }
    }

    /* A v1 index (built byte by byte, as older versions wrote it) loads with
     * nothing pinned, and saving it again upgrades the file to v3. */
    {
        static const char *const sources[2] = { "com.x", "" };
        unsigned char v1[CLIP_INDEX_HEADER_SIZE + 2 * (CLIP_INDEX_RECORD_FIXED_V1 + 5)];
        unsigned char *w = v1;
        ClipItem blob_item;
        int k, j;
        memset(v1, 0, sizeof(v1));
        /* Header: magic "TCLP", version 1, count 2, next_id 22 (little-endian). */
        w[0] = 'T'; w[1] = 'C'; w[2] = 'L'; w[3] = 'P';
        w[4] = 1;
        w[8] = 2;
        w[12] = 22;
        w += CLIP_INDEX_HEADER_SIZE;
        for (k = 0; k < 2; k++) {
            size_t len = strlen(sources[k]);
            w[0] = (unsigned char)(20 + k);                /* id */
            w[8] = CLIP_KIND_TEXT;                         /* kind */
            for (j = 0; j < 8; j++)                        /* created_unix = 0x0102030405060708 */
                w[12 + j] = (unsigned char)(8 - j);
            w[20] = 9;                                     /* char_count */
            w[28] = 1;                                     /* height (lines) */
            w[32] = (unsigned char)(0x40 + k);             /* hash */
            w[40] = 9;                                     /* byte_size */
            w[48] = (unsigned char)len;                    /* source length */
            memcpy(w + CLIP_INDEX_RECORD_FIXED_V1, sources[k], len);
            w += CLIP_INDEX_RECORD_FIXED_V1 + len;
        }
        reset_fs();
        CHECK(fake_write(NULL, CLIP_INDEX_NAME, v1, (size_t)(w - v1)) == 0);
        memset(&blob_item, 0, sizeof(blob_item));
        blob_item.kind = CLIP_KIND_TEXT;
        blob_item.id = 20;
        CHECK(clip_store_write_blob(&g_store, &blob_item, "x", 1) == 0);
        blob_item.id = 21;
        CHECK(clip_store_write_blob(&g_store, &blob_item, "y", 1) == 0);

        CHECK(clip_store_load(&g_store, &g_loaded, 0) == CLIP_LOAD_OK);
        CHECK(g_loaded.count == 2 && g_loaded.next_id == 22);
        CHECK(g_loaded.items[0].id == 20 && g_loaded.items[1].id == 21);
        CHECK(g_loaded.items[0].created_unix == 0x0102030405060708LL);
        CHECK(g_loaded.items[0].char_count == 9 && g_loaded.items[0].height == 1);
        CHECK(g_loaded.items[1].hash == 0x41 && g_loaded.items[1].byte_size == 9);
        CHECK_STR(g_loaded.items[0].source_app, "com.x");
        CHECK_STR(g_loaded.items[1].source_app, "");
        CHECK(g_loaded.items[0].flags == 0 && g_loaded.items[1].flags == 0);
        CHECK(g_loaded.items[0].pin_order == 0);

        CHECK(clip_store_save(&g_store, &g_loaded) == 0);
        CHECK(find(CLIP_INDEX_NAME)->data[4] == 3);
        CHECK(clip_store_load(&g_store, &g_h, 0) == CLIP_LOAD_OK);
        CHECK(g_h.count == 2 && g_h.next_id == 22);
        CHECK(memcmp(&g_h.items[0], &g_loaded.items[0], sizeof(ClipItem)) == 0);
        CHECK(memcmp(&g_h.items[1], &g_loaded.items[1], sizeof(ClipItem)) == 0);
    }

    /* An index that exists but cannot be read is an error, never an empty history to save. */
    reset_fs();
    clip_history_init(&g_h);
    CHECK(clip_store_save(&g_store, &g_h) == 0);
    g_fail_reads = 1;
    CHECK(clip_store_load(&g_store, &g_loaded, 0) == CLIP_LOAD_ERROR);
    CHECK(fake_exists(NULL, CLIP_INDEX_NAME));
    g_fail_reads = 0;
    CHECK(clip_store_load(&g_store, &g_loaded, 0) == CLIP_LOAD_OK);

    /* Files no entry names (left by a corrupt index) go once they are old enough. */
    {
        ClipItem item;
        reset_fs();
        memset(&item, 0, sizeof(item));
        item.kind = CLIP_KIND_TEXT;
        item.id = 5;
        CHECK(clip_store_write_blob(&g_store, &item, "x", 1) == 0);
        clip_history_init(&g_h);
        g_h.items[0] = item;
        g_h.count = 1;
        g_h.next_id = 7;
        item.id = 6;
        CHECK(clip_store_write_blob(&g_store, &item, "y", 1) == 0);
        CHECK(clip_store_write_path(&g_store, &item, "/p", 2) == 0);
        CHECK(fake_write(NULL, "index.corrupt-9", (const unsigned char *)"z", 1) == 0);
        CHECK(fake_write(NULL, "notes.txt", (const unsigned char *)"z", 1) == 0);
        CHECK(clip_store_save(&g_store, &g_h) == 0);
        g_mtime = 100;
        clip_store_remove_orphans(&g_store, &g_h, 100);
        CHECK(fake_exists(NULL, "6.txt") && fake_exists(NULL, "index.corrupt-9"));
        /* Old item files stay while the set-aside index is still recent. */
        g_mtime = 50;
        CHECK(fake_write(NULL, "index.corrupt-9", (const unsigned char *)"z", 1) == 0);
        g_recent_name = "index.corrupt-9";
        clip_store_remove_orphans(&g_store, &g_h, 100);
        CHECK(fake_exists(NULL, "6.txt") && fake_exists(NULL, "6.path"));
        g_recent_name = NULL;
        g_mtime = 100;
        clip_store_remove_orphans(&g_store, &g_h, 101);
        CHECK(!fake_exists(NULL, "6.txt") && !fake_exists(NULL, "6.path") && !fake_exists(NULL, "index.corrupt-9"));
        CHECK(fake_exists(NULL, "5.txt") && fake_exists(NULL, "notes.txt") && fake_exists(NULL, CLIP_INDEX_NAME));
    }

    return TEST_RESULT();
}
