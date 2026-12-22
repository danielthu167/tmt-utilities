// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/*
 * Persistent clipboard history: a small binary index (metadata only) plus
 * one blob file per item. All file access goes through ClipFileOps, which
 * the platform layer provides, so this file needs no OS headers.
 */
#ifndef TMT_CLIP_STORE_H
#define TMT_CLIP_STORE_H

#include "clip_history.h"

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Names are relative to the store directory owned by the ops. */
typedef struct {
    void *ctx;
    /* Bytes read (at most cap), or -1 when missing or unreadable. */
    long (*read_file)(void *ctx, const char *name, unsigned char *buf, size_t cap);
    int (*write_file)(void *ctx, const char *name, const unsigned char *data, size_t len);
    /* Replaces `to` if it exists. */
    int (*rename_file)(void *ctx, const char *from, const char *to);
    /* 0 when removed or already absent. */
    int (*remove_file)(void *ctx, const char *name);
    int (*file_exists)(void *ctx, const char *name);
    /* Calls fn for every plain file in the directory; fn may remove that file. */
    void (*list_files)(void *ctx, void (*fn)(void *arg, const char *name, int64_t modified_unix), void *arg);
} ClipFileOps;

#define CLIP_INDEX_NAME "index"
#define CLIP_INDEX_TMP_NAME "index.tmp"
#define CLIP_INDEX_HEADER_SIZE 20
#define CLIP_INDEX_RECORD_FIXED 62       /* v2: v1 fields + flags u32 + pin_order u64 */
#define CLIP_INDEX_RECORD_FIXED_V1 50    /* read only: older indexes */
#define CLIP_INDEX_MAX_BYTES \
    (CLIP_INDEX_HEADER_SIZE + CLIP_HISTORY_MAX * (CLIP_INDEX_RECORD_FIXED + CLIP_SOURCE_MAX))

typedef struct {
    const ClipFileOps *ops;
    unsigned char buf[CLIP_INDEX_MAX_BYTES];   /* reused for every load/save */
} ClipStore;

typedef enum {
    CLIP_LOAD_OK,
    CLIP_LOAD_EMPTY,     /* no index yet */
    CLIP_LOAD_CORRUPT,   /* invalid index renamed to index.corrupt-<now> */
    CLIP_LOAD_ERROR      /* the index exists but could not be read: do not save over it */
} ClipLoadResult;

void clip_store_init(ClipStore *s, const ClipFileOps *ops);

/* Always leaves *h valid. Entries whose blob is missing are dropped. Reads
 * index versions 1 (nothing pinned), 2 and 3 (adds Password items). */
ClipLoadResult clip_store_load(ClipStore *s, ClipHistory *h, int64_t now);

/* Writes index.tmp (always version 3), then renames it over index. 0 on success. */
int clip_store_save(ClipStore *s, const ClipHistory *h);

/* "<id>.txt" or "<id>.png". */
void clip_blob_name(const ClipItem *item, char *buf, size_t size);

/* "<id>.path": optional UTF-8 sidecar holding the original file path(s) of an
 * item copied from the file system (one per line). Absent for everything
 * else; clip_store_load does not require it. */
void clip_path_blob_name(const ClipItem *item, char *buf, size_t size);
/* "<id>.note": optional UTF-8 sidecar holding the user's note on the item. */
void clip_note_blob_name(const ClipItem *item, char *buf, size_t size);

int clip_store_write_blob(ClipStore *s, const ClipItem *item, const void *data, size_t len);
int clip_store_write_path(ClipStore *s, const ClipItem *item, const void *data, size_t len);
/* Writes the note sidecar; len 0 removes it (already absent is success). */
int clip_store_write_note(ClipStore *s, const ClipItem *item, const void *note, size_t len);
/* Also removes the "<id>.path" and "<id>.note" sidecars, if any (ignored when
 * already absent). */
int clip_store_remove_blob(ClipStore *s, const ClipItem *item);
/* Removes item files that no entry of h names, and set-aside indexes, when last modified
 * before `before_unix` (INT64_MAX: all). A corrupt index leaves such files behind. Nothing is
 * removed while a set-aside index younger than `before_unix` exists. */
void clip_store_remove_orphans(ClipStore *s, const ClipHistory *h, int64_t before_unix);

#ifdef __cplusplus
}
#endif

#endif
