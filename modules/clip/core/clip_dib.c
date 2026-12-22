// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "clip_dib.h"

#include <string.h>

#define COMPRESSION_RGB 0u
#define COMPRESSION_RLE8 1u
#define COMPRESSION_RLE4 2u
#define COMPRESSION_BITFIELDS 3u
#define COMPRESSION_ALPHABITFIELDS 6u

static uint32_t get_u32(const unsigned char *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static uint32_t get_u16(const unsigned char *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8);
}

static void put_u32(unsigned char *p, uint32_t v)
{
    p[0] = (unsigned char)(v & 0xffu);
    p[1] = (unsigned char)((v >> 8) & 0xffu);
    p[2] = (unsigned char)((v >> 16) & 0xffu);
    p[3] = (unsigned char)((v >> 24) & 0xffu);
}

int clip_dib_inspect(const unsigned char *dib, size_t len, ClipDibInfo *info)
{
    uint32_t header, planes, bits, compression, colors;
    int32_t width, height;
    uint64_t offset, rows, stride;

    if (!dib || !info || len < CLIP_DIB_INFO_HEADER_SIZE || len > CLIP_DIB_MAX_BYTES)
        return 0;
    header = get_u32(dib);
    if (header < CLIP_DIB_INFO_HEADER_SIZE || header > 1024u || header > len)
        return 0;
    width = (int32_t)get_u32(dib + 4);
    height = (int32_t)get_u32(dib + 8);
    planes = get_u16(dib + 12);
    bits = get_u16(dib + 14);
    compression = get_u32(dib + 16);
    colors = get_u32(dib + 32);

    if (width <= 0 || height == 0 || height == INT32_MIN)
        return 0;
    if (height < 0)
        height = -height;
    if ((uint32_t)width > CLIP_DIB_MAX_SIDE || (uint32_t)height > CLIP_DIB_MAX_SIDE || planes != 1)
        return 0;
    if ((uint64_t)(uint32_t)width * (uint32_t)height > CLIP_DIB_MAX_PIXELS)
        return 0;
    if (bits != 1 && bits != 4 && bits != 8 && bits != 16 && bits != 24 && bits != 32)
        return 0;
    if (compression != COMPRESSION_RGB && compression != COMPRESSION_RLE8 && compression != COMPRESSION_RLE4 &&
        compression != COMPRESSION_BITFIELDS && compression != COMPRESSION_ALPHABITFIELDS)
        return 0;
    if ((compression == COMPRESSION_RLE8 && bits != 8) || (compression == COMPRESSION_RLE4 && bits != 4))
        return 0;
    if ((compression == COMPRESSION_BITFIELDS || compression == COMPRESSION_ALPHABITFIELDS) &&
        bits != 16 && bits != 32)
        return 0;

    offset = header;
    /* The plain 40-byte header keeps its colour masks after the header; the larger headers
     * hold them inside (but see the V5 case below). */
    if (header == CLIP_DIB_INFO_HEADER_SIZE && compression == COMPRESSION_BITFIELDS)
        offset += 12;
    else if (header == CLIP_DIB_INFO_HEADER_SIZE && compression == COMPRESSION_ALPHABITFIELDS)
        offset += 16;
    if (bits <= 8) {
        uint32_t full = 1u << bits;
        if (colors == 0 || colors > full)
            colors = full;
    } else if (colors > 256u) {
        return 0;
    }
    offset += (uint64_t)colors * 4u;
    if (offset >= len)
        return 0;
    if (compression != COMPRESSION_RLE8 && compression != COMPRESSION_RLE4) {
        stride = (((uint64_t)(uint32_t)width * bits + 31u) / 32u) * 4u;
        rows = stride * (uint64_t)(uint32_t)height;
        /* A 124-byte (V5) header with bit fields: by the header's definition the rows follow
         * the header, yet the V5 DIB the clipboard makes from another format carries three
         * more mask words in front of them. The block size tells the two apart: the masks
         * are there when, and only when, they account for it to the byte. */
        if (header == CLIP_DIB_V5_HEADER_SIZE && compression == COMPRESSION_BITFIELDS &&
            (uint64_t)len == offset + 12u + rows)
            offset += 12;
        if (offset + rows > len)
            return 0;
    }

    info->width = (uint32_t)width;
    info->height = (uint32_t)height;
    info->bit_count = bits;
    info->pixel_offset = (uint32_t)offset;
    return 1;
}

void clip_dib_file_header(const ClipDibInfo *info, size_t dib_len, unsigned char out[CLIP_DIB_FILE_HEADER_SIZE])
{
    uint64_t total = (uint64_t)dib_len + CLIP_DIB_FILE_HEADER_SIZE;

    memset(out, 0, CLIP_DIB_FILE_HEADER_SIZE);
    out[0] = 'B';
    out[1] = 'M';
    put_u32(out + 2, total > 0xffffffffu ? 0xffffffffu : (uint32_t)total);
    put_u32(out + 10, info->pixel_offset + CLIP_DIB_FILE_HEADER_SIZE);
}

size_t clip_dib_size32(uint32_t width, uint32_t height)
{
    uint64_t total;

    if (width == 0 || height == 0 || width > CLIP_DIB_MAX_SIDE || height > CLIP_DIB_MAX_SIDE)
        return 0;
    total = CLIP_DIB_INFO_HEADER_SIZE + (uint64_t)width * height * 4u;
    return total > (uint64_t)SIZE_MAX ? 0 : (size_t)total;
}

void clip_dib_header32(uint32_t width, uint32_t height, unsigned char out[CLIP_DIB_INFO_HEADER_SIZE])
{
    memset(out, 0, CLIP_DIB_INFO_HEADER_SIZE);
    put_u32(out, CLIP_DIB_INFO_HEADER_SIZE);
    put_u32(out + 4, width);
    put_u32(out + 8, height);    /* positive: bottom-up rows */
    out[12] = 1;                 /* planes */
    out[14] = 32;                /* bits per pixel */
    put_u32(out + 20, width * height * 4u);
}
