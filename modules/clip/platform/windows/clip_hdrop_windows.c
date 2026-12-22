// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "clip_hdrop_windows.h"

#include <string.h>

static void put16(unsigned char *p, uint32_t v)
{
    p[0] = (unsigned char)(v & 0xffu);
    p[1] = (unsigned char)((v >> 8) & 0xffu);
}

static uint32_t get32(const unsigned char *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

/* Decodes one code point; returns the bytes used or 0 for invalid or overlong input. */
static size_t utf8_next(const unsigned char *s, size_t n, uint32_t *cp)
{
    size_t need;
    uint32_t c, min;
    if (n == 0)
        return 0;
    if (s[0] < 0x80u) {
        *cp = s[0];
        return 1;
    }
    if (s[0] >= 0xc2u && s[0] < 0xe0u) {
        need = 2;
        c = s[0] & 0x1fu;
        min = 0x80u;
    } else if (s[0] >= 0xe0u && s[0] < 0xf0u) {
        need = 3;
        c = s[0] & 0x0fu;
        min = 0x800u;
    } else if (s[0] >= 0xf0u && s[0] < 0xf5u) {
        need = 4;
        c = s[0] & 0x07u;
        min = 0x10000u;
    } else {
        return 0;
    }
    if (n < need)
        return 0;
    for (size_t i = 1; i < need; i++) {
        if ((s[i] & 0xc0u) != 0x80u)
            return 0;
        c = (c << 6) | (s[i] & 0x3fu);
    }
    if (c < min || c > 0x10ffffu || (c >= 0xd800u && c < 0xe000u))
        return 0;
    *cp = c;
    return need;
}

size_t clip_hdrop_build(const char *lines, size_t len, unsigned char *out, size_t cap)
{
    size_t pos = CLIP_HDROP_HEADER_SIZE, i = 0;
    int paths = 0;

    if (cap < CLIP_HDROP_HEADER_SIZE + 4u)
        return 0;
    memset(out, 0, CLIP_HDROP_HEADER_SIZE);
    out[0] = CLIP_HDROP_HEADER_SIZE;   /* pFiles */
    out[16] = 1;                       /* fWide */
    while (i < len) {
        size_t start = i, end;
        int any = 0;
        while (i < len && lines[i] != '\n')
            i++;
        end = i;
        if (i < len)
            i++;
        if (end > start && lines[end - 1] == '\r')
            end--;
        for (size_t p = start; p < end;) {
            uint32_t cp = 0;
            size_t used = utf8_next((const unsigned char *)lines + p, end - p, &cp);
            size_t units = cp > 0xffffu ? 2u : 1u;
            if (used == 0)
                return 0;
            if (pos + units * 2 + 4 > cap)
                return 0;
            if (cp > 0xffffu) {
                cp -= 0x10000u;
                put16(out + pos, 0xd800u + (cp >> 10));
                put16(out + pos + 2, 0xdc00u + (cp & 0x3ffu));
            } else {
                put16(out + pos, cp);
            }
            pos += units * 2;
            p += used;
            any = 1;
        }
        if (any) {
            put16(out + pos, 0);
            pos += 2;
            paths++;
        }
    }
    if (!paths)
        return 0;
    put16(out + pos, 0);
    return pos + 2;
}

size_t clip_hdrop_parse(const unsigned char *buf, size_t len, char *out, size_t cap, uint32_t *count)
{
    size_t pos, n = 0;
    uint32_t paths = 0;

    *count = 0;
    if (cap == 0 || len < CLIP_HDROP_HEADER_SIZE || get32(buf + 16) == 0)
        return 0;
    pos = get32(buf);
    if (pos < CLIP_HDROP_HEADER_SIZE || pos > len)
        return 0;
    while (pos + 2 <= len && (buf[pos] | buf[pos + 1]) != 0) {
        if (paths > 0) {
            if (n + 1 >= cap)
                return 0;
            out[n++] = '\n';
        }
        while (pos + 2 <= len) {
            uint32_t u = (uint32_t)buf[pos] | ((uint32_t)buf[pos + 1] << 8);
            pos += 2;
            if (u == 0)
                break;
            if (u >= 0xd800u && u < 0xdc00u) {
                uint32_t lo;
                if (pos + 2 > len)
                    return 0;
                lo = (uint32_t)buf[pos] | ((uint32_t)buf[pos + 1] << 8);
                if (lo < 0xdc00u || lo >= 0xe000u)
                    return 0;
                pos += 2;
                u = 0x10000u + ((u - 0xd800u) << 10) + (lo - 0xdc00u);
            } else if (u >= 0xdc00u && u < 0xe000u) {
                return 0;
            }
            if (n + 4 >= cap)
                return 0;
            if (u < 0x80u) {
                out[n++] = (char)u;
            } else if (u < 0x800u) {
                out[n++] = (char)(0xc0u | (u >> 6));
                out[n++] = (char)(0x80u | (u & 0x3fu));
            } else if (u < 0x10000u) {
                out[n++] = (char)(0xe0u | (u >> 12));
                out[n++] = (char)(0x80u | ((u >> 6) & 0x3fu));
                out[n++] = (char)(0x80u | (u & 0x3fu));
            } else {
                out[n++] = (char)(0xf0u | (u >> 18));
                out[n++] = (char)(0x80u | ((u >> 12) & 0x3fu));
                out[n++] = (char)(0x80u | ((u >> 6) & 0x3fu));
                out[n++] = (char)(0x80u | (u & 0x3fu));
            }
        }
        paths++;
    }
    if (paths == 0)
        return 0;
    out[n] = '\0';
    *count = paths;
    return n;
}
