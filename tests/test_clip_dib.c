// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "clip_dib.h"
#include "test_util.h"

static void put32(unsigned char *p, uint32_t v)
{
    p[0] = (unsigned char)v;
    p[1] = (unsigned char)(v >> 8);
    p[2] = (unsigned char)(v >> 16);
    p[3] = (unsigned char)(v >> 24);
}

/* A zeroed DIB header of `header` bytes describing width x height at `bits`. */
static void make(unsigned char *dib, size_t size, uint32_t header, uint32_t width, uint32_t height,
                 unsigned bits, uint32_t compression)
{
    memset(dib, 0, size);
    put32(dib, header);
    put32(dib + 4, width);
    put32(dib + 8, height);
    dib[12] = 1;
    dib[14] = (unsigned char)bits;
    put32(dib + 16, compression);
}

int main(void)
{
    unsigned char dib[4096], head[CLIP_DIB_FILE_HEADER_SIZE], h32[CLIP_DIB_INFO_HEADER_SIZE];
    ClipDibInfo info;

    /* 32-bit, 4 x 3: rows right after the 40-byte header. */
    make(dib, sizeof(dib), 40, 4, 3, 32, 0);
    CHECK(clip_dib_inspect(dib, 40 + 4 * 3 * 4, &info) == 1);
    CHECK(info.width == 4 && info.height == 3 && info.bit_count == 32 && info.pixel_offset == 40);
    CHECK(clip_dib_inspect(dib, 40 + 4 * 3 * 4 - 1, &info) == 0);   /* a row is cut short */

    /* Top-down (negative height) reports the positive height. */
    make(dib, sizeof(dib), 40, 4, (uint32_t)-3, 32, 0);
    CHECK(clip_dib_inspect(dib, 40 + 48, &info) == 1 && info.height == 3);

    /* 24-bit rows are padded to 4 bytes: 3 pixels = 9 bytes -> 12. */
    make(dib, sizeof(dib), 40, 3, 2, 24, 0);
    CHECK(clip_dib_inspect(dib, 40 + 24, &info) == 1 && info.pixel_offset == 40);
    CHECK(clip_dib_inspect(dib, 40 + 23, &info) == 0);

    /* 8-bit: a full 256-colour palette unless the header names fewer. */
    make(dib, sizeof(dib), 40, 8, 2, 8, 0);
    CHECK(clip_dib_inspect(dib, 40 + 1024 + 16, &info) == 1 && info.pixel_offset == 40 + 1024);
    put32(dib + 32, 16);
    CHECK(clip_dib_inspect(dib, 40 + 64 + 16, &info) == 1 && info.pixel_offset == 40 + 64);

    /* 1-bit: two palette entries, one padded row of 4 bytes. */
    make(dib, sizeof(dib), 40, 9, 1, 1, 0);
    CHECK(clip_dib_inspect(dib, 40 + 8 + 4, &info) == 1 && info.pixel_offset == 48);

    /* Bit fields: three masks follow a 40-byte header, none follow a V5 header. */
    make(dib, sizeof(dib), 40, 2, 2, 32, 3);
    CHECK(clip_dib_inspect(dib, 40 + 12 + 16, &info) == 1 && info.pixel_offset == 52);
    make(dib, sizeof(dib), 40, 2, 2, 32, 6);
    CHECK(clip_dib_inspect(dib, 40 + 16 + 16, &info) == 1 && info.pixel_offset == 56);
    make(dib, sizeof(dib), 124, 2, 2, 32, 3);
    CHECK(clip_dib_inspect(dib, 124 + 16, &info) == 1 && info.pixel_offset == 124);
    /* ... unless the block is exactly three mask words longer (a clipboard-made V5 DIB). */
    CHECK(clip_dib_inspect(dib, 124 + 12 + 16, &info) == 1 && info.pixel_offset == 136);
    CHECK(clip_dib_inspect(dib, 124 + 8 + 16, &info) == 1 && info.pixel_offset == 124);
    CHECK(clip_dib_inspect(dib, 124 + 16 + 16, &info) == 1 && info.pixel_offset == 124);
    make(dib, sizeof(dib), 124, 3, 2, 16, 3);   /* 16-bit rows are padded: 6 bytes -> 8 */
    CHECK(clip_dib_inspect(dib, 124 + 12 + 16, &info) == 1 && info.pixel_offset == 136);
    CHECK(clip_dib_inspect(dib, 124 + 16, &info) == 1 && info.pixel_offset == 124);
    /* Only that header and that compression: plain RGB rows and a V4 header stay put. */
    make(dib, sizeof(dib), 124, 2, 2, 32, 0);
    CHECK(clip_dib_inspect(dib, 124 + 12 + 16, &info) == 1 && info.pixel_offset == 124);
    make(dib, sizeof(dib), 108, 2, 2, 32, 3);
    CHECK(clip_dib_inspect(dib, 108 + 12 + 16, &info) == 1 && info.pixel_offset == 108);

    /* RLE has no fixed row size: only the offset must be inside the block. */
    make(dib, sizeof(dib), 40, 100, 100, 8, 1);
    CHECK(clip_dib_inspect(dib, 40 + 1024 + 2, &info) == 1 && info.pixel_offset == 40 + 1024);
    CHECK(clip_dib_inspect(dib, 40 + 1024, &info) == 0);

    /* Refused: short block, old 12-byte header, zero or huge sides, odd depth, planes,
     * JPEG compression, bit fields at 24-bit, a header longer than the block. */
    make(dib, sizeof(dib), 40, 4, 3, 32, 0);
    CHECK(clip_dib_inspect(dib, 39, &info) == 0);
    CHECK(clip_dib_inspect(NULL, 100, &info) == 0);
    make(dib, sizeof(dib), 12, 4, 3, 24, 0);
    CHECK(clip_dib_inspect(dib, sizeof(dib), &info) == 0);
    make(dib, sizeof(dib), 40, 0, 3, 32, 0);
    CHECK(clip_dib_inspect(dib, sizeof(dib), &info) == 0);
    make(dib, sizeof(dib), 40, 4, 0, 32, 0);
    CHECK(clip_dib_inspect(dib, sizeof(dib), &info) == 0);
    make(dib, sizeof(dib), 40, CLIP_DIB_MAX_SIDE + 1, 1, 1, 0);
    CHECK(clip_dib_inspect(dib, sizeof(dib), &info) == 0);
    /* The pixel budget: both sides are allowed, their product is not. RLE has no row check,
     * so only the budget can refuse these; one pixel fewer than the limit still passes. */
    make(dib, sizeof(dib), 40, CLIP_DIB_MAX_SIDE, CLIP_DIB_MAX_SIDE, 8, 1);
    CHECK(clip_dib_inspect(dib, sizeof(dib), &info) == 0);
    make(dib, sizeof(dib), 40, 8000, 5001, 8, 1);
    CHECK(clip_dib_inspect(dib, sizeof(dib), &info) == 0);
    make(dib, sizeof(dib), 40, 8000, 5000, 8, 1);
    CHECK(clip_dib_inspect(dib, sizeof(dib), &info) == 1 && info.width == 8000 && info.height == 5000);
    /* The byte cap is judged from the length alone (only the header is read). */
    make(dib, sizeof(dib), 40, 4, 3, 8, 1);
    CHECK(clip_dib_inspect(dib, (size_t)CLIP_DIB_MAX_BYTES, &info) == 1);
    CHECK(clip_dib_inspect(dib, (size_t)CLIP_DIB_MAX_BYTES + 1u, &info) == 0);
    make(dib, sizeof(dib), 40, 4, 0x80000000u, 32, 0);
    CHECK(clip_dib_inspect(dib, sizeof(dib), &info) == 0);
    make(dib, sizeof(dib), 40, 4, 3, 12, 0);
    CHECK(clip_dib_inspect(dib, sizeof(dib), &info) == 0);
    make(dib, sizeof(dib), 40, 4, 3, 32, 0);
    dib[12] = 2;
    CHECK(clip_dib_inspect(dib, sizeof(dib), &info) == 0);
    make(dib, sizeof(dib), 40, 4, 3, 32, 4);
    CHECK(clip_dib_inspect(dib, sizeof(dib), &info) == 0);
    make(dib, sizeof(dib), 40, 4, 3, 24, 3);
    CHECK(clip_dib_inspect(dib, sizeof(dib), &info) == 0);
    make(dib, sizeof(dib), 124, 4, 3, 32, 0);
    CHECK(clip_dib_inspect(dib, 100, &info) == 0);

    /* File header: "BM", total size, offset to the rows. */
    make(dib, sizeof(dib), 40, 8, 2, 8, 0);
    CHECK(clip_dib_inspect(dib, 40 + 1024 + 16, &info) == 1);
    clip_dib_file_header(&info, 40 + 1024 + 16, head);
    CHECK(head[0] == 'B' && head[1] == 'M');
    CHECK(head[2] == ((14 + 40 + 1024 + 16) & 0xff) && head[3] == ((14 + 40 + 1024 + 16) >> 8));
    CHECK(head[6] == 0 && head[7] == 0 && head[8] == 0 && head[9] == 0);
    CHECK(head[10] == ((14 + 40 + 1024) & 0xff) && head[11] == ((14 + 40 + 1024) >> 8) && head[12] == 0);

    /* A 32-bit header built here is one this module accepts back. */
    CHECK(clip_dib_size32(4, 3) == 40 + 48);
    CHECK(clip_dib_size32(0, 3) == 0);
    CHECK(clip_dib_size32(4, CLIP_DIB_MAX_SIDE + 1) == 0);
    clip_dib_header32(4, 3, h32);
    memset(dib, 0, sizeof(dib));
    memcpy(dib, h32, sizeof(h32));
    CHECK(clip_dib_inspect(dib, clip_dib_size32(4, 3), &info) == 1);
    CHECK(info.width == 4 && info.height == 3 && info.bit_count == 32 && info.pixel_offset == 40);
    CHECK(h32[20] == 48 && h32[16] == 0);
    return TEST_RESULT();
}
