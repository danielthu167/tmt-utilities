// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/*
 * Receipt frame for an image (a bill, a quote): the image on a strip of paper
 * with zig-zag torn top and bottom edges, a soft shadow and a neutral margin.
 * Pure geometry in pixels, origin top-left; the drawing is platform code.
 * Every size follows the image width, so a 1x and a 2x image look the same.
 * No OS headers.
 */
#ifndef TMT_SNAP_RECEIPT_H
#define TMT_SNAP_RECEIPT_H

#include "snap_geometry.h"

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Smallest image side accepted (smaller images have no room for teeth). */
#define SNAP_RECEIPT_MIN_SIDE 16u
/* Largest image area accepted (pixels): bounds the two bitmaps a framing allocates, whatever a
 * small, highly compressed clipboard PNG claims to be. */
#define SNAP_RECEIPT_MAX_PIXELS 100000000.0

typedef struct {
    uint32_t canvas_w, canvas_h;   /* whole output, margin included */
    double paper_x, paper_y;       /* paper bounding box, tooth tips included */
    double paper_w, paper_h;
    double content_x, content_y;   /* where the image's top-left goes */
    uint32_t teeth;                /* teeth on each torn edge */
    double tooth_w, tooth_d;       /* one tooth: width and depth */
    double shadow_blur, shadow_dy; /* soft shadow under the paper */
} SnapReceiptLayout;

/* Layout for a content_w x content_h image. 1 with *out filled; 0 on a NULL
 * out, a side below SNAP_RECEIPT_MIN_SIDE, an area above
 * SNAP_RECEIPT_MAX_PIXELS, or a canvas side above SNAP_OUTPUT_MAX_SIDE.
 * content_x, content_y, paper_h and the canvas are whole pixels. */
int snap_receipt_layout(uint32_t content_w, uint32_t content_h, SnapReceiptLayout *out);

/* Points of the paper outline (closed polygon, clockwise on screen): the top
 * edge left to right, then the bottom edge right to left. */
size_t snap_receipt_outline_count(const SnapReceiptLayout *layout);
/* Writes the outline into pts. Returns the number written, or 0 when layout is
 * NULL or capacity is below snap_receipt_outline_count. */
size_t snap_receipt_outline(const SnapReceiptLayout *layout, SnapPoint *pts, size_t capacity);

/* Colours, sRGB 0..1. */
typedef struct { double r, g, b, a; } SnapReceiptColor;
SnapReceiptColor snap_receipt_background(void);
SnapReceiptColor snap_receipt_paper(void);
SnapReceiptColor snap_receipt_shadow(void);

#ifdef __cplusplus
}
#endif

#endif
