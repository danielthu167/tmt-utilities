// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "term_lines.h"
#include "test_util.h"
#include <string.h>
static char got[8][64]; static int count, trunc_seen;
static void on_line(void *ctx, const unsigned char *l, size_t n, int truncated)
{ (void)ctx; if (count < 8) { memcpy(got[count], l, n < 63 ? n : 63); got[count][n < 63 ? n : 63] = 0; } count++; trunc_seen |= truncated; }
int main(void)
{
    TermLines t; term_lines_init(&t);
    term_lines_feed(&t, (const unsigned char *)"ab\r\ncd\ref\n", 11, on_line, NULL);
    CHECK(count == 3); CHECK_STR(got[0], "ab"); CHECK_STR(got[1], "cd"); CHECK_STR(got[2], "ef");
    count = 0; term_lines_init(&t);  /* CRLF split across two reads counts once */
    term_lines_feed(&t, (const unsigned char *)"x\r", 2, on_line, NULL);
    term_lines_feed(&t, (const unsigned char *)"\ny\n", 3, on_line, NULL);
    CHECK(count == 2); CHECK_STR(got[1], "y");
    count = 0; term_lines_init(&t);
    term_lines_feed(&t, (const unsigned char *)"tail", 4, on_line, NULL);
    CHECK(count == 0); term_lines_flush(&t, on_line, NULL); CHECK(count == 1); CHECK_STR(got[0], "tail");
    count = 0; trunc_seen = 0; term_lines_init(&t);
    unsigned char big[TERM_LINE_MAX + 10]; memset(big, 'a', sizeof big);
    term_lines_feed(&t, big, sizeof big, on_line, NULL);
    CHECK(count == 1 && trunc_seen);
    CHECK_STR(term_eol_bytes(TERM_EOL_CRLF), "\r\n"); CHECK_STR(term_eol_bytes(TERM_EOL_CR), "\r");
    return TEST_RESULT();
}
