// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#ifndef TMT_TERM_RXVIEW_H
#define TMT_TERM_RXVIEW_H

/* term_rxview.h — turns received serial bytes into what a terminal shows in the text, hex and
 * mixed views, with an optional stamp at the start of every line. No allocation, no OS headers. */

#include <stddef.h>

typedef enum { TERM_RXVIEW_TEXT, TERM_RXVIEW_HEX, TERM_RXVIEW_MIXED } TermRxMode;
enum {
    TERM_RXVIEW_HEX_COLUMNS = 16,   /* bytes per line in the hex view */
    TERM_RXVIEW_STAMP_MAX = 32      /* longest stamp, in bytes */
};

typedef struct TermRxView {
    TermRxMode mode;
    int line_open;   /* something was written on the current line */
    int column;      /* hex view: bytes on the current line */
} TermRxView;

void term_rxview_init(TermRxView *v, TermRxMode mode);
/* Switches the view. Returns 1 when the caller must start a new line first ("\r\n"), 0 otherwise. */
int term_rxview_set_mode(TermRxView *v, TermRxMode mode);
/* Bytes of out that n input bytes can need at most with a stamp of stamp_len bytes. */
size_t term_rxview_bound(size_t n, size_t stamp_len);
/* Formats n bytes into out. stamp (NULL or "" for none, at most TERM_RXVIEW_STAMP_MAX bytes) is
 * written before the first byte of every line.
 *   text:  bytes unchanged; a line starts at the first byte after LF.
 *   hex:   "48 65 0D " and a line break after TERM_RXVIEW_HEX_COLUMNS bytes.
 *   mixed: printable ASCII unchanged, anything else as "<0D>", a line break after "<0A>".
 * Returns the bytes written, or -1 when out_len is smaller than term_rxview_bound or the stamp
 * is too long (nothing is consumed then). */
long term_rxview_format(TermRxView *v, const unsigned char *data, size_t n, const char *stamp,
                        char *out, size_t out_len);

#endif
