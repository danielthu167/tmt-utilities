// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/*
 * Paste targets that only accept a pasted image as a file (they ignore raw
 * image data on the pasteboard). Pure C99, no allocation.
 */
#ifndef TMT_CLIP_PASTE_H
#define TMT_CLIP_PASTE_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* 1 when the app with this bundle id only takes a pasted image as a file;
 * 0 for NULL, empty or any other id (exact, case-sensitive match). */
int clip_paste_target_wants_file(const char *bundle_id);

/* 1 when the app with this bundle id reads RTFD (rich text with image
 * attachments) from a paste; 0 for NULL, empty or any other id. */
int clip_paste_target_reads_rtfd(const char *bundle_id);

/* Splits a pick of `count` parts into runs of consecutive parts of the same
 * kind (is_image[i] nonzero for an image), keeping pick order: run k ends
 * before index run_ends[k]. Writes at most `cap` ends and returns the number
 * of runs (0 when count is 0 or is_image/run_ends is NULL). */
size_t clip_paste_runs(const int *is_image, size_t count, size_t *run_ends, size_t cap);

#ifdef __cplusplus
}
#endif

#endif
