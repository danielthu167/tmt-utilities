// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/*
 * Packed device-independent bitmaps (a BITMAPINFOHEADER-family header, optional
 * colour masks and palette, then the pixel rows), as image clipboards hand them
 * over. Finds the pixel array and writes the headers that turn a packed DIB
 * into a .bmp stream and 32-bit pixels into a packed DIB. Little-endian byte
 * layouts only, no OS types. Pure C99, no allocation.
 */
#ifndef TMT_CLIP_DIB_H
#define TMT_CLIP_DIB_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define CLIP_DIB_FILE_HEADER_SIZE 14u   /* BITMAPFILEHEADER */
#define CLIP_DIB_INFO_HEADER_SIZE 40u   /* BITMAPINFOHEADER */
#define CLIP_DIB_V5_HEADER_SIZE 124u    /* BITMAPV5HEADER */
#define CLIP_DIB_MAX_SIDE 30000u        /* larger images are refused */
#define CLIP_DIB_MAX_PIXELS 40000000u   /* so are images of more pixels than this (40 megapixels) */
/* ... and blocks longer than a 32-bit image of that many pixels with the largest header and
 * a full palette. A caller holding only a block's size can refuse on this before reading it. */
#define CLIP_DIB_MAX_BYTES (CLIP_DIB_MAX_PIXELS * 4u + 2048u)

typedef struct {
    uint32_t width;          /* pixels */
    uint32_t height;         /* pixels (the sign of a top-down DIB is dropped) */
    uint32_t bit_count;      /* 1, 4, 8, 16, 24 or 32 */
    uint32_t pixel_offset;   /* from the start of the DIB to the first pixel row */
} ClipDibInfo;

/* 1 and *info when `dib` (len bytes) is a packed DIB this module accepts: a
 * 40-byte or larger header, one plane, a known bit depth, BI_RGB, RLE or
 * bit-field compression, both sides within 1..CLIP_DIB_MAX_SIDE, at most
 * CLIP_DIB_MAX_PIXELS pixels in a block of at most CLIP_DIB_MAX_BYTES, and (for
 * uncompressed rows) every pixel row inside the block. 0 otherwise. Only the
 * header (the first 40 bytes) is read, so this is safe to call before the
 * block is copied.
 * A 124-byte header with bit-field compression places the rows right after the
 * header, or 12 bytes later when the block is exactly that much longer (the
 * layout of a clipboard-made CF_DIBV5). */
int clip_dib_inspect(const unsigned char *dib, size_t len, ClipDibInfo *info);

/* Writes the 14-byte file header that goes in front of a packed DIB of
 * dib_len bytes to make a .bmp stream. */
void clip_dib_file_header(const ClipDibInfo *info, size_t dib_len, unsigned char out[CLIP_DIB_FILE_HEADER_SIZE]);

/* Bytes of a packed 32-bit DIB of width x height (header + rows), or 0 when a
 * side is 0 or over CLIP_DIB_MAX_SIDE. */
size_t clip_dib_size32(uint32_t width, uint32_t height);

/* Writes the 40-byte header of a bottom-up, uncompressed 32-bit DIB. */
void clip_dib_header32(uint32_t width, uint32_t height, unsigned char out[CLIP_DIB_INFO_HEADER_SIZE]);

#ifdef __cplusplus
}
#endif

#endif
