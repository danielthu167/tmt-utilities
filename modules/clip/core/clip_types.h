// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/*
 * TMT Clip - shared data model.
 *
 * Pure C99. Must not include any platform/UI header. Payload bytes live in
 * blob files; ClipItem holds metadata only.
 */
#ifndef TMT_CLIP_TYPES_H
#define TMT_CLIP_TYPES_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define CLIP_SOURCE_MAX 128                  /* source app id incl. NUL */
#define CLIP_HISTORY_MAX 4096                /* hard cap; oldest evicted */
#define CLIP_MAX_AGE_SEC (30 * 24 * 3600)    /* 30 days */
#define CLIP_MAX_ITEM_BYTES (10u * 1024u * 1024u)
#define CLIP_MAX_TOTAL_BYTES (500ull * 1024ull * 1024ull)

typedef enum {
    CLIP_KIND_TEXT = 1,
    CLIP_KIND_IMAGE = 2,
    CLIP_KIND_LINK = 3,   /* single http(s) URL; payload = UTF-8 URL */
    CLIP_KIND_FILE = 4,   /* payload = file URLs, one per line; char_count = file count */
    CLIP_KIND_PASSWORD = 5 /* one-line secret; payload stored encrypted (CLIP_ITEM_ENCRYPTED) */
} ClipKind;

#define CLIP_PASSWORD_MAX_CHARS 128u

typedef struct {
    uint64_t id;                  /* assigned by clip_history_add, never reused */
    ClipKind kind;
    int64_t created_unix;         /* seconds since epoch; refreshed on dedupe/touch */
    char source_app[CLIP_SOURCE_MAX];
    uint32_t char_count;          /* text: characters */
    uint32_t width;               /* image: pixels; unused for text/link/file */
    uint32_t height;              /* image: pixels; text/link: line count (clip_text_line_count) */
    uint64_t hash;                /* clip_hash_bytes of the payload; keyed by the app layer for passwords */
    uint64_t byte_size;           /* payload size on disk */
    uint32_t flags;               /* CLIP_ITEM_* */
    uint64_t pin_order;           /* pinned: larger = higher in the pinned group; else 0 */
} ClipItem;

#define CLIP_ITEM_PINNED 0x1u     /* kept on top, never removed automatically or by delete */
#define CLIP_ITEM_ENCRYPTED 0x2u  /* blob holds ciphertext the app layer must decrypt */

#ifdef __cplusplus
}
#endif

#endif
