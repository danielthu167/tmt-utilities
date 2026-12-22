// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "term_lines.h"

void term_lines_init(TermLines *t)
{
    t->len = 0;
    t->last_cr = 0;
}

void term_lines_feed(TermLines *t, const unsigned char *data, size_t n, TermLineFn fn, void *ctx)
{
    size_t i;
    for (i = 0; i < n; i++) {
        unsigned char c = data[i];

        if (t->last_cr) {
            t->last_cr = 0;
            if (c == '\n') {
                /* CRLF: the line was already emitted on the CR. */
                continue;
            }
        }

        if (c == '\r') {
            fn(ctx, t->buf, t->len, 0);
            t->len = 0;
            t->last_cr = 1;
        } else if (c == '\n') {
            fn(ctx, t->buf, t->len, 0);
            t->len = 0;
        } else {
            t->buf[t->len++] = c;
            if (t->len == TERM_LINE_MAX) {
                fn(ctx, t->buf, t->len, 1);
                t->len = 0;
            }
        }
    }
}

void term_lines_flush(TermLines *t, TermLineFn fn, void *ctx)
{
    if (t->len > 0) {
        fn(ctx, t->buf, t->len, 0);
    }
    t->len = 0;
    t->last_cr = 0;
}

const char *term_eol_bytes(TermEol eol)
{
    switch (eol) {
        case TERM_EOL_LF: return "\n";
        case TERM_EOL_CR: return "\r";
        case TERM_EOL_CRLF: return "\r\n";
        default: return "\n";
    }
}
