// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/*
 * Items that arrive from another device (Universal Clipboard on macOS). An
 * image copied on a phone reaches the clipboard as a file URL only, in a
 * folder other apps cannot read, so apps that paste image data (terminals)
 * get nothing. Pure C99, no allocation.
 */
#ifndef TMT_CLIP_REMOTE_H
#define TMT_CLIP_REMOTE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Largest original image file (bytes) Clip puts back on the clipboard. A phone
 * photo is a few MB; a RAW file can be far larger. */
#define CLIP_REMOTE_MAX_SOURCE_BYTES (64u * 1024u * 1024u)

/* Largest image (pixels) that also gets a TIFF. TIFF is uncompressed (about
 * 48 MB for a 12 MP photo) and only older readers need it. */
#define CLIP_REMOTE_TIFF_MAX_PIXELS (16u * 1024u * 1024u)

/* 1 when Clip should put image data back on the clipboard: the item came from
 * another device, it is an image, and the clipboard carries no image data yet.
 * 0 otherwise. Arguments are booleans (non-zero = true). */
int clip_remote_should_add_image_data(int from_other_device, int is_image, int has_image_data);

/* 1 when an original image file of `bytes` bytes may go back on the clipboard:
 * not empty and within CLIP_REMOTE_MAX_SOURCE_BYTES. */
int clip_remote_source_fits(uint64_t bytes);

/* 1 when a `width` x `height` image also gets a TIFF: both sides non-zero and
 * at most CLIP_REMOTE_TIFF_MAX_PIXELS pixels. */
int clip_remote_tiff_fits(uint32_t width, uint32_t height);

#ifdef __cplusplus
}
#endif

#endif
