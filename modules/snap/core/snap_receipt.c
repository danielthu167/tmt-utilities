// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "snap_receipt.h"
#include "snap_output.h"

#include <math.h>

/* Teeth per edge on a wide image; narrower images keep teeth at least this wide. */
enum { kTeeth = 32, kMinTeeth = 4 };
static const double kMinToothPx = 8.0;

int snap_receipt_layout(uint32_t content_w, uint32_t content_h, SnapReceiptLayout *out)
{
    if (!out || content_w < SNAP_RECEIPT_MIN_SIDE || content_h < SNAP_RECEIPT_MIN_SIDE)
        return 0;
    double w = (double)content_w;
    double target = fmax(kMinToothPx, w / kTeeth);
    uint32_t teeth = (uint32_t)floor(w / target);
    if (teeth < kMinTeeth)
        teeth = kMinTeeth;
    double tooth_w = w / teeth;
    double tooth_d = tooth_w * 0.5;   /* 45 degree flanks */
    /* Paper from a tooth tip to the image: depth plus about as much plain paper, whole pixels so the
     * image lands on the pixel grid (never resampled, text stays sharp). */
    double band = ceil(tooth_w);
    double blur = fmax(4.0, w * 0.025);
    double dy = fmax(2.0, w * 0.008);
    double margin = fmax(16.0, round(w * 0.07));
    if (margin < ceil(blur + dy) + 2.0)
        margin = ceil(blur + dy) + 2.0;

    if ((double)content_w * (double)content_h > SNAP_RECEIPT_MAX_PIXELS)
        return 0;
    double paper_h = (double)content_h + 2.0 * band;
    double canvas_w = w + 2.0 * margin;
    double canvas_h = paper_h + 2.0 * margin;
    if (canvas_w > SNAP_OUTPUT_MAX_SIDE || canvas_h > SNAP_OUTPUT_MAX_SIDE)
        return 0;

    out->canvas_w = (uint32_t)canvas_w;
    out->canvas_h = (uint32_t)canvas_h;
    out->paper_x = margin;
    out->paper_y = margin;
    out->paper_w = w;
    out->paper_h = paper_h;
    out->content_x = margin;
    out->content_y = margin + band;
    out->teeth = teeth;
    out->tooth_w = tooth_w;
    out->tooth_d = tooth_d;
    out->shadow_blur = blur;
    out->shadow_dy = dy;
    return 1;
}

size_t snap_receipt_outline_count(const SnapReceiptLayout *layout)
{
    /* Each edge: a valley at every tooth boundary and a tip in between. */
    return layout ? 2u * (2u * (size_t)layout->teeth + 1u) : 0u;
}

size_t snap_receipt_outline(const SnapReceiptLayout *layout, SnapPoint *pts, size_t capacity)
{
    size_t count = snap_receipt_outline_count(layout);
    if (!layout || !pts || count == 0 || capacity < count)
        return 0;
    double x0 = layout->paper_x, y0 = layout->paper_y;
    double y1 = y0 + layout->paper_h;
    double tw = layout->tooth_w, d = layout->tooth_d;
    size_t n = 0;
    /* Top edge, left to right: valleys at y0 + d, tips at y0. */
    for (uint32_t i = 0; i <= layout->teeth; i++) {
        pts[n++] = (SnapPoint){ x0 + i * tw, y0 + d };
        if (i < layout->teeth)
            pts[n++] = (SnapPoint){ x0 + (i + 0.5) * tw, y0 };
    }
    /* Bottom edge, right to left: valleys at y1 - d, tips at y1. */
    for (uint32_t i = layout->teeth + 1; i-- > 0;) {
        pts[n++] = (SnapPoint){ x0 + i * tw, y1 - d };
        if (i > 0)
            pts[n++] = (SnapPoint){ x0 + (i - 0.5) * tw, y1 };
    }
    return n;
}

SnapReceiptColor snap_receipt_background(void)
{
    return (SnapReceiptColor){ 0.925, 0.929, 0.945, 1.0 };   /* soft cool grey */
}

SnapReceiptColor snap_receipt_paper(void)
{
    return (SnapReceiptColor){ 1.0, 1.0, 1.0, 1.0 };
}

SnapReceiptColor snap_receipt_shadow(void)
{
    return (SnapReceiptColor){ 0.07, 0.08, 0.17, 0.22 };
}
