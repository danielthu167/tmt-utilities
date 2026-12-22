// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/*
 * Picker search: folds text for case- and Vietnamese-diacritic-insensitive
 * matching, parses a query into words, and matches a query against an item's
 * kind and its folded haystack. Pure C99, no allocation.
 */
#ifndef TMT_CLIP_SEARCH_H
#define TMT_CLIP_SEARCH_H

#include "clip_types.h"

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define CLIP_SEARCH_MAX_WORDS 8
#define CLIP_SEARCH_WORD_MAX 64

typedef struct {
    char words[CLIP_SEARCH_MAX_WORDS][CLIP_SEARCH_WORD_MAX];   /* folded, NUL-terminated */
    size_t count;
} ClipSearchQuery;

/* Folds UTF-8 for matching: ASCII lowercase; Latin-1, Latin Extended-A,
 * O/U-horn and Vietnamese U+1EA0..U+1EF9 letters -> base ASCII letter
 * (d-stroke -> 'd'); combining marks U+0300..U+036F dropped (NFD file names);
 * any other code point or invalid byte copied through. Writes at most cap-1
 * bytes plus a NUL (nothing when cap is 0) and never splits a code point.
 * Returns the bytes written, excluding the NUL. */
size_t clip_search_fold(const char *utf8, size_t len, char *out, size_t cap);

/* Splits on ASCII whitespace and folds each word; words past
 * CLIP_SEARCH_MAX_WORDS are dropped, long words truncated. Returns the word
 * count (0 for an empty query). */
size_t clip_search_parse(ClipSearchQuery *q, const char *utf8, size_t len);

/* 1 when every query word matches the item: the word (or the word joined with
 * its neighbour, so "van ban" reads as "vanban") is a 2+ char prefix of one of
 * the kind's keywords, or the word is a substring of `folded` (an already
 * folded haystack of len bytes). Keywords: TEXT {text, vanban}; LINK {link,
 * lienket}; IMAGE {image, anh, hinh}; FILE {file, tep}; PASSWORD
 * {password, matkhau}. An empty query
 * matches everything. */
int clip_search_match(const ClipSearchQuery *q, ClipKind kind, const char *folded, size_t len);

#ifdef __cplusplus
}
#endif

#endif
