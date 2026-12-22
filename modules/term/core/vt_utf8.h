// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#ifndef TMT_VT_UTF8_H
#define TMT_VT_UTF8_H

#include <stdint.h>

/* Streaming UTF-8 decoder state. */
typedef struct VtUtf8 {
    uint32_t cp;   /* codepoint accumulated so far */
    int      need; /* continuation bytes still expected (0 = idle) */
} VtUtf8;

void vt_utf8_reset(VtUtf8 *d);

/* Feed one byte. Writes 0, 1 or 2 codepoints to out[] and returns how many were written.
 * Usually 0 (more bytes needed) or 1 (a codepoint completed). Invalid/overlong/surrogate ->
 * out[0] = 0xFFFD; if the offending byte breaks a pending sequence, it is re-fed as a fresh
 * byte and, if that immediately yields a codepoint of its own, it is written to out[1] (so
 * this call returns 2). */
int vt_utf8_feed(VtUtf8 *d, unsigned char b, uint32_t out[2]);

/* 0 for combining/zero-width, 2 for East Asian Wide/Fullwidth + emoji, 1 otherwise; -1 for C0/C1. */
int vt_wcwidth(uint32_t cp);

#endif
