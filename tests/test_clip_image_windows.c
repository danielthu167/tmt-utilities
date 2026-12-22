// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/* Packed DIB -> PNG -> pixels through the system codecs. Windows only. */
#include "clip_dib.h"
#include "clip_image_windows.h"
#include "test_util.h"

#include <windows.h>
#include <objbase.h>

#define W 4u
#define H 3u

/* Blue, green, red of the pixel at column x of image row y (row 0 = top). */
static unsigned char channel(unsigned x, unsigned y, unsigned c)
{
    return (unsigned char)(10u + x * 40u + y * 60u + c * 7u);
}

int main(void)
{
    unsigned char dib[CLIP_DIB_INFO_HEADER_SIZE + W * H * 4u];
    unsigned char dib24[CLIP_DIB_INFO_HEADER_SIZE + W * H * 3u];
    static unsigned char png[65536];
    unsigned char *pixels = NULL;
    size_t png_len = 0, small_len = 0;
    uint32_t w = 0, h = 0;
    unsigned x, y, c, wrong = 0;

    CHECK(SUCCEEDED(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED)));

    /* 32-bit, bottom-up: file row 0 is the image's last row. */
    CHECK(clip_dib_size32(W, H) == sizeof(dib));
    clip_dib_header32(W, H, dib);
    for (y = 0; y < H; y++)
        for (x = 0; x < W; x++)
            for (c = 0; c < 4; c++)
                dib[CLIP_DIB_INFO_HEADER_SIZE + ((H - 1 - y) * W + x) * 4u + c] = c < 3 ? channel(x, y, c) : 0;

    CHECK(clip_image_dib_to_png(dib, sizeof(dib), png, sizeof(png), &png_len, &w, &h) == 0);
    CHECK(png_len > 8 && png[1] == 'P' && png[2] == 'N' && png[3] == 'G');
    CHECK(w == W && h == H);
    w = h = 0;
    CHECK(clip_image_png_size(png, png_len, &w, &h) == 0 && w == W && h == H);

    /* Decoded rows come top first, opaque, with the colours that went in. */
    CHECK(clip_image_png_to_bgra(png, png_len, 0, 0, 0, &pixels, &w, &h) == 0);
    CHECK(pixels != NULL && w == W && h == H);
    if (pixels) {
        for (y = 0; y < H; y++)
            for (x = 0; x < W; x++) {
                for (c = 0; c < 3; c++)
                    wrong += pixels[(y * W + x) * 4u + c] != channel(x, y, c);
                wrong += pixels[(y * W + x) * 4u + 3] != 255;
            }
    }
    CHECK(wrong == 0);
    clip_image_free(pixels);

    /* Scaled to fit a 2 x 2 box: 4:3 becomes 2 x 1; a larger box never scales up. */
    CHECK(clip_image_png_to_bgra(png, png_len, 2, 2, 1, &pixels, &w, &h) == 0 && w == 2 && h == 1);
    clip_image_free(pixels);
    CHECK(clip_image_png_to_bgra(png, png_len, 100, 100, 1, &pixels, &w, &h) == 0 && w == W && h == H);
    clip_image_free(pixels);

    /* 24-bit rows (4 pixels = 12 bytes, no padding needed) give the same picture. */
    memset(dib24, 0, sizeof(dib24));
    memcpy(dib24, dib, CLIP_DIB_INFO_HEADER_SIZE);
    dib24[14] = 24;
    dib24[20] = (unsigned char)(W * H * 3u);
    for (y = 0; y < H; y++)
        for (x = 0; x < W; x++)
            for (c = 0; c < 3; c++)
                dib24[CLIP_DIB_INFO_HEADER_SIZE + ((H - 1 - y) * W + x) * 3u + c] = channel(x, y, c);
    CHECK(clip_image_dib_to_png(dib24, sizeof(dib24), png, sizeof(png), &png_len, &w, &h) == 0);
    CHECK(clip_image_png_to_bgra(png, png_len, 0, 0, 0, &pixels, &w, &h) == 0);
    CHECK(pixels != NULL && pixels[0] == channel(0, 0, 0) && pixels[1] == channel(0, 0, 1) &&
          pixels[2] == channel(0, 0, 2));
    clip_image_free(pixels);

    /* Refused: no room for the PNG, a block that is no DIB, bytes that are no PNG. */
    CHECK(clip_image_dib_to_png(dib, sizeof(dib), png, 16, &small_len, &w, &h) == -1);
    CHECK(clip_image_dib_to_png(dib, 20, png, sizeof(png), &small_len, &w, &h) == -1);

    /* A block with room in front of the DIB encodes in place and gives the same PNG. */
    {
        static unsigned char block[CLIP_IMAGE_DIB_ROOM + sizeof(dib)], png2[65536];
        size_t len2 = 0;
        memcpy(block + CLIP_IMAGE_DIB_ROOM, dib, sizeof(dib));
        CHECK(clip_image_dib_to_png(dib, sizeof(dib), png, sizeof(png), &png_len, &w, &h) == 0);
        w = h = 0;
        CHECK(clip_image_dib_block_to_png(block, sizeof(dib), png2, sizeof(png2), &len2, &w, &h) == 0);
        CHECK(w == W && h == H && len2 == png_len && memcmp(png, png2, png_len) == 0);
        CHECK(block[0] == 'B' && block[1] == 'M');
        CHECK(clip_image_dib_block_to_png(NULL, sizeof(dib), png2, sizeof(png2), &len2, &w, &h) == -1);
    }

    /* Over the pixel budget: refused from the header alone (the block holds no such rows). */
    {
        unsigned char huge[CLIP_DIB_INFO_HEADER_SIZE + 1024 + 16];
        memset(huge, 0, sizeof(huge));
        memcpy(huge, dib, CLIP_DIB_INFO_HEADER_SIZE);
        huge[4] = 0x30; huge[5] = 0x75; huge[6] = 0; huge[7] = 0;     /* width 30000 */
        huge[8] = 0x30; huge[9] = 0x75; huge[10] = 0; huge[11] = 0;   /* height 30000 */
        huge[14] = 8;
        huge[16] = 1;                                                 /* RLE8: no row-size check */
        CHECK(clip_image_dib_to_png(huge, sizeof(huge), png, sizeof(png), &small_len, &w, &h) == -1);
    }
    CHECK(clip_image_png_size("not a png at all", 16, &w, &h) == -1);
    CHECK(clip_image_png_to_bgra("not a png at all", 16, 0, 0, 0, &pixels, &w, &h) == -1 && pixels == NULL);

    CoUninitialize();
    return TEST_RESULT();
}
