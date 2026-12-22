// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#ifndef TMT_TERM_LINES_H
#define TMT_TERM_LINES_H

#include <stddef.h>

/* term_lines.h — splits a byte stream into lines; fixed storage, no malloc. */

#define TERM_LINE_MAX 1024

typedef enum { TERM_EOL_LF, TERM_EOL_CR, TERM_EOL_CRLF } TermEol;

typedef struct TermLines {
    unsigned char buf[TERM_LINE_MAX];
    size_t len;
    int last_cr;
} TermLines;

typedef void (*TermLineFn)(void *ctx, const unsigned char *line, size_t len, int truncated);

void term_lines_init(TermLines *t);

/* Emits each finished line without its terminator. CR, LF and CRLF all end a line (CRLF once).
 * A line longer than TERM_LINE_MAX is emitted in TERM_LINE_MAX chunks with truncated=1. */
void term_lines_feed(TermLines *t, const unsigned char *data, size_t n, TermLineFn fn, void *ctx);

/* Emits the pending partial line (if any) with truncated=0 and resets. */
void term_lines_flush(TermLines *t, TermLineFn fn, void *ctx);

/* Bytes to append when sending: "\n", "\r" or "\r\n". */
const char *term_eol_bytes(TermEol eol);

#endif
