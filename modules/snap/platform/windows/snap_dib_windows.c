// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "snap_dib_windows.h"

#include <stdlib.h>
#include <string.h>

#define DIB_HEADER_SIZE 40u

static void put32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v & 0xffu);
    p[1] = (uint8_t)((v >> 8) & 0xffu);
    p[2] = (uint8_t)((v >> 16) & 0xffu);
    p[3] = (uint8_t)((v >> 24) & 0xffu);
}

SnapImage *snap_dib_image_new(uint32_t width, uint32_t height)
{
    SnapImage *image;
    if (width == 0 || height == 0 || width > SNAP_OUTPUT_MAX_SIDE || height > SNAP_OUTPUT_MAX_SIDE)
        return NULL;
    image = malloc(sizeof(*image));
    if (!image)
        return NULL;
    image->width = width;
    image->height = height;
    image->bgra = calloc((size_t)width * height, 4);
    if (!image->bgra) {
        free(image);
        return NULL;
    }
    return image;
}

SnapImage *snap_image_crop(const SnapImage *image, SnapPixelRect rect)
{
    int64_t x0, y0, x1, y1;
    SnapImage *out;

    if (!image || rect.w <= 0 || rect.h <= 0)
        return NULL;
    x0 = rect.x < 0 ? 0 : rect.x;
    y0 = rect.y < 0 ? 0 : rect.y;
    x1 = (int64_t)rect.x + rect.w;
    y1 = (int64_t)rect.y + rect.h;
    if (x1 > (int64_t)image->width)
        x1 = image->width;
    if (y1 > (int64_t)image->height)
        y1 = image->height;
    if (x1 <= x0 || y1 <= y0)
        return NULL;
    out = snap_dib_image_new((uint32_t)(x1 - x0), (uint32_t)(y1 - y0));
    if (!out)
        return NULL;
    for (int64_t y = y0; y < y1; y++)
        memcpy(out->bgra + (size_t)(y - y0) * out->width * 4,
               image->bgra + ((size_t)y * image->width + (size_t)x0) * 4, (size_t)out->width * 4);
    return out;
}

/* Bilinear resample with pixel-centre mapping. */
SnapImage *snap_image_scale(const SnapImage *image, uint32_t width, uint32_t height)
{
    SnapImage *out;
    if (!image || !(out = snap_dib_image_new(width, height)))
        return NULL;
    for (uint32_t y = 0; y < height; y++) {
        double sy = ((double)y + 0.5) * image->height / height - 0.5;
        int y0 = (int)(sy < 0 ? 0 : sy);
        int y1 = y0 + 1 < (int)image->height ? y0 + 1 : y0;
        double fy = sy < 0 ? 0 : sy - y0;
        for (uint32_t x = 0; x < width; x++) {
            double sx = ((double)x + 0.5) * image->width / width - 0.5;
            int x0 = (int)(sx < 0 ? 0 : sx);
            int x1 = x0 + 1 < (int)image->width ? x0 + 1 : x0;
            double fx = sx < 0 ? 0 : sx - x0;
            for (int c = 0; c < 4; c++) {
                const uint8_t *row0 = image->bgra + (size_t)y0 * image->width * 4;
                const uint8_t *row1 = image->bgra + (size_t)y1 * image->width * 4;
                double top = row0[x0 * 4 + c] * (1 - fx) + row0[x1 * 4 + c] * fx;
                double bottom = row1[x0 * 4 + c] * (1 - fx) + row1[x1 * 4 + c] * fx;
                out->bgra[((size_t)y * width + x) * 4 + c] = (uint8_t)(top * (1 - fy) + bottom * fy + 0.5);
            }
        }
    }
    return out;
}

uint32_t snap_image_width(const SnapImage *image)
{
    return image ? image->width : 0;
}

uint32_t snap_image_height(const SnapImage *image)
{
    return image ? image->height : 0;
}

void snap_image_release(SnapImage *image)
{
    if (!image)
        return;
    free(image->bgra);
    free(image);
}

size_t snap_dib_size(const SnapImage *image)
{
    return image ? DIB_HEADER_SIZE + (size_t)image->width * image->height * 4 : 0;
}

size_t snap_dib_build(const SnapImage *image, uint8_t *out, size_t cap)
{
    size_t need = snap_dib_size(image), stride;
    if (need == 0 || cap < need)
        return 0;
    stride = (size_t)image->width * 4;
    memset(out, 0, DIB_HEADER_SIZE);
    put32(out, DIB_HEADER_SIZE);
    put32(out + 4, image->width);
    put32(out + 8, image->height);        /* positive: bottom-up */
    out[12] = 1;                          /* planes */
    out[14] = 32;                         /* bit count, BI_RGB */
    put32(out + 20, (uint32_t)(stride * image->height));
    for (uint32_t y = 0; y < image->height; y++) {
        uint8_t *dst = out + DIB_HEADER_SIZE + (size_t)(image->height - 1 - y) * stride;
        memcpy(dst, image->bgra + (size_t)y * stride, stride);
        for (size_t x = 3; x < stride; x += 4)
            dst[x] = 255;
    }
    return need;
}
