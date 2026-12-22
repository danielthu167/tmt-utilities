// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#ifndef TMT_VT_SCREEN_H
#define TMT_VT_SCREEN_H

#include <stddef.h>
#include <stdint.h>

/* xterm-256color screen model: grid, SGR, scroll region, scrollback ring and
 * alternate screen. Owns a VtParser. C99, no OS headers. Allocates only in
 * vt_screen_create / vt_screen_resize.
 *
 * NULL contract: every function tolerates s == NULL (and NULL out pointers):
 * it does nothing and returns 0 / NULL (cursor reports 0,0,0). */

enum { VT_SCREEN_MAX_DIM = 4096 }; /* max rows and max cols */

enum {
    VT_ATTR_BOLD = 1,
    VT_ATTR_ITALIC = 2,
    VT_ATTR_UNDERLINE = 4,
    VT_ATTR_INVERSE = 8,
    VT_ATTR_WIDE = 16,
    VT_ATTR_WIDE_TAIL = 32
};

enum {
    VT_MODE_APP_CURSOR = 1,
    VT_MODE_BRACKETED_PASTE = 2,
    VT_MODE_ALT = 3,
    VT_MODE_CURSOR_VISIBLE = 4
};

typedef struct VtCell {
    uint32_t cp;
    uint32_t fg, bg;
    uint8_t attr;
} VtCell;
/* fg/bg: 0x01000000|idx for palette 0-255, 0x02000000|rgb for truecolor, 0 = default. */

typedef struct VtScreen VtScreen;

/* max scrollback rows; the ring is allocated up front (rows * cols cells) */
enum { VT_SCREEN_MAX_SCROLLBACK = 100000 };

/* scrollback_lines above VT_SCREEN_MAX_SCROLLBACK is clamped to it; < 0 returns NULL. */
VtScreen *vt_screen_create(int rows, int cols, int scrollback_lines);
void      vt_screen_destroy(VtScreen *s);
void      vt_screen_feed(VtScreen *s, const unsigned char *buf, size_t n);
/* Returns 0, or -1 when a size is <= 0 or > VT_SCREEN_MAX_DIM or allocation fails;
 * on -1 the screen is unchanged. create returns NULL for the same cases. */
int       vt_screen_resize(VtScreen *s, int rows, int cols);
int  vt_screen_rows(const VtScreen *s);
int  vt_screen_cols(const VtScreen *s);
/* row < 0 addresses scrollback (-1 = newest). NULL if out of range. */
const VtCell *vt_screen_row(const VtScreen *s, int row);
int  vt_screen_scrollback_count(const VtScreen *s);
/* Rows ever scrolled off the top of the primary screen (into scrollback, or dropped when the
 * ring is full or absent). Monotonic: ED 3 does not reset it. A host keeps a scrolled-back
 * view or a selection on the same lines by shifting them by the change of this count. */
uint64_t vt_screen_scrolled_total(const VtScreen *s);
void vt_screen_cursor(const VtScreen *s, int *row, int *col, int *visible);
int  vt_screen_take_dirty(VtScreen *s, uint8_t *rows_out); /* fills 1 per dirty row, clears; returns count */
int  vt_screen_mode(const VtScreen *s, int mode);
/* Writes the answer bytes the host expects (DA, DSR 6n) into out; returns length, 0 if none pending. */
size_t vt_screen_take_reply(VtScreen *s, unsigned char *out, size_t max);

#endif
