// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/*
 * Locale-neutral values for a card's header and footer: how old an item is
 * (a unit and a count; the UI layer supplies the words) and a payload size
 * ("870 B", "13 KB", "1.5 MB"). Pure C99, no allocation.
 */
#ifndef TMT_CLIP_FORMAT_H
#define TMT_CLIP_FORMAT_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    CLIP_AGE_NOW,       /* under a minute, or a creation time in the future */
    CLIP_AGE_MINUTES,   /* 1..59 */
    CLIP_AGE_HOURS,     /* 1..23 */
    CLIP_AGE_DAYS       /* 1 and up */
} ClipAgeUnit;

/* Age of an item created at created_unix, seen at now_unix. *value receives
 * the count in the returned unit (0 for CLIP_AGE_NOW), rounded down. */
ClipAgeUnit clip_format_age(int64_t created_unix, int64_t now_unix, uint32_t *value);

/* Writes a short size: bytes below 1024 as "N B", below 10 units with one
 * decimal ("1.5 MB"), otherwise whole units ("13 KB"), up to GB; 1024-based,
 * rounded down. Returns the length written (excluding the NUL), 0 when buf is
 * too small. */
size_t clip_format_bytes(uint64_t bytes, char *buf, size_t size);

#ifdef __cplusplus
}
#endif

#endif
