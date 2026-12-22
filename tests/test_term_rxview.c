// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "term_rxview.h"

#include <stdio.h>
#include <string.h>

static int failures = 0;
#define CHECK(cond) \
    do { \
        if (!(cond)) { \
            fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
            failures++; \
        } \
    } while (0)

static const char *fmt(TermRxView *v, const char *data, size_t n, const char *stamp)
{
    static char out[4096];
    long k = term_rxview_format(v, (const unsigned char *)data, n, stamp, out, sizeof out - 1);
    if (k < 0)
        return "<error>";
    out[k] = '\0';
    return out;
}

int main(void)
{
    TermRxView v;
    char small[8];
    char long_stamp[TERM_RXVIEW_STAMP_MAX + 2];
    unsigned char all[20];
    size_t i;

    /* Text: bytes pass through unchanged, also escape sequences and UTF-8. */
    term_rxview_init(&v, TERM_RXVIEW_TEXT);
    CHECK(!strcmp(fmt(&v, "ab\r\ncd\x1b[1m\xC3\xA9", 12, NULL), "ab\r\ncd\x1b[1m\xC3\xA9"));

    /* Text with a stamp: once per line, also when a line arrives in pieces. */
    term_rxview_init(&v, TERM_RXVIEW_TEXT);
    CHECK(!strcmp(fmt(&v, "ab", 2, "T "), "T ab"));
    CHECK(!strcmp(fmt(&v, "c\r\n", 3, "T "), "c\r\n"));
    CHECK(!strcmp(fmt(&v, "\r\n", 2, "T "), "\r\n"));
    CHECK(!strcmp(fmt(&v, "x\ny\n", 4, "U "), "U x\nU y\n"));
    CHECK(!strcmp(fmt(&v, "", 0, "T "), ""));

    /* Hex: upper case, one space, a break after 16 bytes, the count kept across calls. */
    term_rxview_init(&v, TERM_RXVIEW_HEX);
    CHECK(!strcmp(fmt(&v, "He\r", 3, NULL), "48 65 0D "));
    for (i = 0; i < sizeof all; i++)
        all[i] = (unsigned char)(0xF0 + i);
    CHECK(!strcmp(fmt(&v, (const char *)all, 14, "T "),
                  "F0 F1 F2 F3 F4 F5 F6 F7 F8 F9 FA FB FC \r\nT FD "));
    CHECK(v.column == 1);

    /* Mixed: printable as it is, the rest in brackets, a break after LF. */
    term_rxview_init(&v, TERM_RXVIEW_MIXED);
    CHECK(!strcmp(fmt(&v, "ok\r\n\x01~\x7f\xff", 8, NULL), "ok<0D><0A>\r\n<01>~<7F><FF>"));
    term_rxview_init(&v, TERM_RXVIEW_MIXED);
    CHECK(!strcmp(fmt(&v, "a\n\nb", 4, "T "), "T a<0A>\r\nT <0A>\r\nT b"));
    /* An escape byte never reaches the terminal as an escape in hex or mixed. */
    CHECK(!strchr(fmt(&v, "\x1b[2J", 4, NULL), 0x1b));

    /* Switching the view: the caller is told to end the open line. */
    term_rxview_init(&v, TERM_RXVIEW_TEXT);
    CHECK(term_rxview_set_mode(&v, TERM_RXVIEW_HEX) == 0);
    fmt(&v, "a", 1, NULL);
    CHECK(term_rxview_set_mode(&v, TERM_RXVIEW_MIXED) == 1 && v.column == 0 && !v.line_open);

    /* Bounds: a buffer below the bound or a stamp that is too long is refused. */
    term_rxview_init(&v, TERM_RXVIEW_MIXED);
    CHECK(term_rxview_format(&v, (const unsigned char *)"\n\n", 2, NULL, small, sizeof small) == -1);
    CHECK(term_rxview_bound(2, 0) == 12 && term_rxview_bound(3, 5) == 33);
    memset(long_stamp, 'x', sizeof long_stamp - 1);
    long_stamp[sizeof long_stamp - 1] = '\0';
    CHECK(strcmp(fmt(&v, "a", 1, long_stamp), "<error>") == 0);
    CHECK(!v.line_open);
    return failures ? 1 : 0;
}
