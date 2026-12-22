// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "term_rxview.h"

#include <string.h>

void term_rxview_init(TermRxView *v, TermRxMode mode)
{
    v->mode = mode;
    v->line_open = 0;
    v->column = 0;
}

int term_rxview_set_mode(TermRxView *v, TermRxMode mode)
{
    int open = v->line_open;
    v->mode = mode;
    v->line_open = 0;
    v->column = 0;
    return open;
}

size_t term_rxview_bound(size_t n, size_t stamp_len)
{
    /* Worst case is the mixed view fed only LF: stamp + "<0A>" + "\r\n" per byte. */
    return n * (stamp_len + 6);
}

static size_t put(char *out, size_t pos, const char *s, size_t n)
{
    memcpy(out + pos, s, n);
    return pos + n;
}

long term_rxview_format(TermRxView *v, const unsigned char *data, size_t n, const char *stamp,
                        char *out, size_t out_len)
{
    static const char digits[] = "0123456789ABCDEF";
    size_t stamp_len = stamp ? strlen(stamp) : 0;
    size_t pos = 0, i;
    if (stamp_len > TERM_RXVIEW_STAMP_MAX || out_len < term_rxview_bound(n, stamp_len))
        return -1;
    for (i = 0; i < n; i++) {
        unsigned char c = data[i];
        char hex[4];
        if (v->mode == TERM_RXVIEW_TEXT) {
            /* CR and LF never open a line: a stamp belongs to the text that follows them. */
            if (!v->line_open && c != '\r' && c != '\n') {
                pos = put(out, pos, stamp, stamp_len);
                v->line_open = 1;
            }
            out[pos++] = (char)c;
            if (c == '\n')
                v->line_open = 0;
            continue;
        }
        if (!v->line_open) {
            pos = put(out, pos, stamp, stamp_len);
            v->line_open = 1;
        }
        if (v->mode == TERM_RXVIEW_HEX) {
            hex[0] = digits[c >> 4];
            hex[1] = digits[c & 15];
            hex[2] = ' ';
            pos = put(out, pos, hex, 3);
            if (++v->column >= TERM_RXVIEW_HEX_COLUMNS) {
                pos = put(out, pos, "\r\n", 2);
                v->column = 0;
                v->line_open = 0;
            }
        } else if (c >= 0x20 && c <= 0x7E) {
            out[pos++] = (char)c;
        } else {
            hex[0] = '<';
            hex[1] = digits[c >> 4];
            hex[2] = digits[c & 15];
            hex[3] = '>';
            pos = put(out, pos, hex, 4);
            if (c == '\n') {
                pos = put(out, pos, "\r\n", 2);
                v->line_open = 0;
            }
        }
    }
    return (long)pos;
}
