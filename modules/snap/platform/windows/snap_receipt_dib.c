// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/*
 * The receipt frame drawn on a SnapImage buffer: background, soft shadow, the paper with its
 * torn edges, then the image. Geometry and colours come from snap_receipt.h, so the result
 * matches the macOS drawing. No Win32 types: a test runs on every OS.
 */
#include "snap_dib_windows.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

/* Sub-columns sampled per pixel along a torn edge. */
enum { kSubSamples = 4 };

/* Height of the paper at horizontal position x (canvas pixels): *top and *bottom of the
 * outline, following the zig-zag of snap_receipt_outline (valleys on tooth boundaries). */
static void paper_span(const SnapReceiptLayout *l, double x, double *top, double *bottom)
{
    double t = (x - l->paper_x) / l->tooth_w;
    double frac = t - floor(t);
    double depth = l->tooth_d * fabs(2.0 * frac - 1.0);
    *top = l->paper_y + depth;
    *bottom = l->paper_y + l->paper_h - depth;
}

/* Coverage (0..255) of the paper in every canvas pixel. */
static void paper_mask(const SnapReceiptLayout *l, uint8_t *mask)
{
    uint32_t x0 = (uint32_t)l->paper_x, x1 = (uint32_t)(l->paper_x + l->paper_w);
    uint32_t y0 = (uint32_t)floor(l->paper_y), y1 = (uint32_t)ceil(l->paper_y + l->paper_h);
    /* Rows between the two torn bands are plain paper. */
    uint32_t solid0 = (uint32_t)ceil(l->paper_y + l->tooth_d);
    uint32_t solid1 = (uint32_t)floor(l->paper_y + l->paper_h - l->tooth_d);

    if (x1 > l->canvas_w)
        x1 = l->canvas_w;
    if (y1 > l->canvas_h)
        y1 = l->canvas_h;
    for (uint32_t y = y0; y < y1; y++) {
        uint8_t *row = mask + (size_t)y * l->canvas_w;
        if (y >= solid0 && y < solid1) {
            memset(row + x0, 255, x1 - x0);
            continue;
        }
        for (uint32_t x = x0; x < x1; x++) {
            double sum = 0.0;
            for (int s = 0; s < kSubSamples; s++) {
                double top, bottom, a, b;
                paper_span(l, x + (s + 0.5) / kSubSamples, &top, &bottom);
                a = top > y ? top : y;
                b = bottom < y + 1.0 ? bottom : y + 1.0;
                if (b > a)
                    sum += b - a;
            }
            row[x] = (uint8_t)(sum / kSubSamples * 255.0 + 0.5);
        }
    }
}

/* One box blur of radius r along a line of n values spaced stride apart; edges repeat. */
static void box_line(const uint8_t *src, uint8_t *dst, size_t n, size_t stride, int r)
{
    uint32_t window = (uint32_t)(2 * r + 1), sum = 0;
    for (int i = -r; i <= r; i++) {
        size_t k = i < 0 ? 0 : ((size_t)i >= n ? n - 1 : (size_t)i);
        sum += src[k * stride];
    }
    for (size_t i = 0; i < n; i++) {
        size_t add = i + (size_t)r + 1 >= n ? n - 1 : i + (size_t)r + 1;
        size_t drop = i < (size_t)r ? 0 : i - (size_t)r;
        dst[i * stride] = (uint8_t)((sum + window / 2) / window);
        sum += src[add * stride];
        sum -= src[drop * stride];
    }
}

/* Three box blurs in each direction: close to a Gaussian of the given sigma. a is blurred in
 * place, b is scratch of the same size. */
static void blur(uint8_t *a, uint8_t *b, uint32_t w, uint32_t h, double sigma)
{
    int r = (int)((sqrt(4.0 * sigma * sigma + 1.0) - 1.0) / 2.0 + 0.5);
    if (r < 1)
        r = 1;
    for (int pass = 0; pass < 3; pass++) {
        for (uint32_t y = 0; y < h; y++)
            box_line(a + (size_t)y * w, b + (size_t)y * w, w, 1, r);
        for (uint32_t x = 0; x < w; x++)
            box_line(b + x, a + x, h, w, r);
    }
}

static uint8_t to_byte(double v)
{
    return (uint8_t)(v <= 0.0 ? 0 : (v >= 1.0 ? 255 : v * 255.0 + 0.5));
}

static uint8_t mix(uint8_t from, uint8_t to, uint32_t alpha255)
{
    return (uint8_t)((from * (255u - alpha255) + to * alpha255 + 127u) / 255u);
}

SnapImage *snap_image_receipt(const SnapImage *image)
{
    SnapReceiptLayout l;
    SnapImage *out;
    uint8_t *mask, *shade, *scratch;
    size_t count;
    SnapReceiptColor bg = snap_receipt_background(), paper = snap_receipt_paper(), shadow = snap_receipt_shadow();
    uint8_t bg_px[3], paper_px[3], shadow_px[3];
    uint32_t cx, cy, shadow_alpha;
    long dy;

    if (!image || !image->bgra || !snap_receipt_layout(image->width, image->height, &l))
        return NULL;
    count = (size_t)l.canvas_w * l.canvas_h;
    out = snap_dib_image_new(l.canvas_w, l.canvas_h);
    mask = calloc(count, 1);
    shade = calloc(count, 1);
    scratch = malloc(count);
    if (!out || !mask || !shade || !scratch) {
        snap_image_release(out);
        free(mask);
        free(shade);
        free(scratch);
        return NULL;
    }
    paper_mask(&l, mask);

    /* The shadow: the paper's shape moved down, then blurred. */
    dy = lround(l.shadow_dy);
    for (uint32_t y = 0; y < l.canvas_h; y++) {
        long from = (long)y - dy;
        if (from >= 0 && from < (long)l.canvas_h)
            memcpy(shade + (size_t)y * l.canvas_w, mask + (size_t)from * l.canvas_w, l.canvas_w);
    }
    blur(shade, scratch, l.canvas_w, l.canvas_h, l.shadow_blur / 2.0);
    free(scratch);

    bg_px[0] = to_byte(bg.b); bg_px[1] = to_byte(bg.g); bg_px[2] = to_byte(bg.r);
    paper_px[0] = to_byte(paper.b); paper_px[1] = to_byte(paper.g); paper_px[2] = to_byte(paper.r);
    shadow_px[0] = to_byte(shadow.b); shadow_px[1] = to_byte(shadow.g); shadow_px[2] = to_byte(shadow.r);
    shadow_alpha = to_byte(shadow.a);
    cx = (uint32_t)l.content_x;
    cy = (uint32_t)l.content_y;
    for (uint32_t y = 0; y < l.canvas_h; y++) {
        const uint8_t *m = mask + (size_t)y * l.canvas_w, *s = shade + (size_t)y * l.canvas_w;
        uint8_t *dst = out->bgra + (size_t)y * l.canvas_w * 4;
        /* The image never crosses a torn edge: it is drawn through the paper's coverage. */
        const uint8_t *src = y >= cy && y < cy + image->height
            ? image->bgra + (size_t)(y - cy) * image->width * 4 : NULL;
        for (uint32_t x = 0; x < l.canvas_w; x++, dst += 4) {
            uint32_t sa = (s[x] * shadow_alpha + 127u) / 255u;
            const uint8_t *top = src && x >= cx && x < cx + image->width ? src + (size_t)(x - cx) * 4 : paper_px;
            for (int c = 0; c < 3; c++)
                dst[c] = mix(mix(bg_px[c], shadow_px[c], sa), top[c], m[x]);
            dst[3] = 255;
        }
    }
    free(mask);
    free(shade);
    return out;
}
