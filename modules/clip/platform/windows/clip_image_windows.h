// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/*
 * Image payloads of Clip on Windows: PNG <-> packed DIB / raw pixels through the
 * Windows Imaging Component. No Win32 types in the interface. COM must be
 * initialised on the calling thread.
 */
#ifndef TMT_CLIP_IMAGE_WINDOWS_H
#define TMT_CLIP_IMAGE_WINDOWS_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Pixel size of a PNG. 0 on success, -1 when it cannot be decoded. */
int clip_image_png_size(const void *png, size_t len, uint32_t *width, uint32_t *height);

/* Encodes a packed DIB (CF_DIB / CF_DIBV5 contents) as PNG into out (cap bytes).
 * 0 on success with *out_len and the pixel size; -1 for a DIB that cannot be read
 * (clip_dib_inspect refuses it: malformed, or over its pixel and byte limits; nothing
 * is allocated for such a block) or a PNG larger than cap. */
int clip_image_dib_to_png(const void *dib, size_t len, unsigned char *out, size_t cap, size_t *out_len,
                          uint32_t *width, uint32_t *height);

/* Free bytes a block passed to clip_image_dib_block_to_png holds in front of its DIB. */
#define CLIP_IMAGE_DIB_ROOM 14u

/* The same for a private copy of the DIB: `block` is CLIP_IMAGE_DIB_ROOM free bytes followed
 * by the DIB (len bytes). The room is written to, so the DIB is not copied again. This is
 * what a clipboard reader uses: copy the DIB, close the clipboard, then encode. */
int clip_image_dib_block_to_png(unsigned char *block, size_t len, unsigned char *out, size_t cap, size_t *out_len,
                                uint32_t *width, uint32_t *height);

/* Decodes a PNG into 32-bit BGRA rows, top row first, scaled down (never up, aspect kept) to
 * fit max_width x max_height; 0 for either means "no scaling". premultiplied selects
 * alpha-premultiplied colour. *pixels is allocated here: release it with clip_image_free.
 * 0 on success with the pixel size of the result; -1 otherwise. */
int clip_image_png_to_bgra(const void *png, size_t len, uint32_t max_width, uint32_t max_height,
                           int premultiplied, unsigned char **pixels, uint32_t *width, uint32_t *height);
void clip_image_free(unsigned char *pixels);

#ifdef __cplusplus
}
#endif

#endif
