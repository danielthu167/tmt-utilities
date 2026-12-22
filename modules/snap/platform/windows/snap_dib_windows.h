// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/*
 * Portable pixel work for Snap on Windows: the SnapImage buffer (top-down BGRA, 4 bytes per
 * pixel, no padding), crop, scale and the CF_DIB layout. No Win32 types, so a test runs on
 * every OS.
 */
#ifndef TMT_SNAP_DIB_WINDOWS_H
#define TMT_SNAP_DIB_WINDOWS_H

#include "snap_platform.h"

#ifdef __cplusplus
extern "C" {
#endif

struct SnapImage {
    uint32_t width;
    uint32_t height;
    uint8_t *bgra;   /* width * height * 4 bytes, row 0 on top */
};

/* Zero-filled image, or NULL for a size of 0, above SNAP_OUTPUT_MAX_SIDE or out of memory. */
SnapImage *snap_dib_image_new(uint32_t width, uint32_t height);

/* Bytes of a packed DIB (40-byte BITMAPINFOHEADER + 32-bit bottom-up pixels). */
size_t snap_dib_size(const SnapImage *image);

/* Writes the packed DIB; returns its size, or 0 when cap is too small. The alpha byte is
 * forced to 255 because GDI captures leave it 0. */
size_t snap_dib_build(const SnapImage *image, uint8_t *out, size_t cap);

#ifdef __cplusplus
}
#endif

#endif
