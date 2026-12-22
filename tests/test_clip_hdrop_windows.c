// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "clip_hdrop_windows.h"
#include "test_util.h"

int main(void)
{
    unsigned char blk[512];
    char text[512];
    uint32_t count = 0;
    size_t n, t;
    /* Two paths: ASCII and one with U+00E9 and U+1F600 (surrogate pair). */
    const char *lines = "C:\\a\\b.txt\r\nD:\\caf\xc3\xa9 \xf0\x9f\x98\x80.png\n\n";

    n = clip_hdrop_build(lines, strlen(lines), blk, sizeof(blk));
    CHECK(n > CLIP_HDROP_HEADER_SIZE);
    CHECK(blk[0] == CLIP_HDROP_HEADER_SIZE && blk[16] == 1);
    CHECK(blk[n - 1] == 0 && blk[n - 2] == 0);
    /* "C:\\a\\b.txt" = 10 units, "D:\\café 😀.png" = 14 units (the emoji is a pair). */
    CHECK(n == CLIP_HDROP_HEADER_SIZE + (10 + 1) * 2 + (14 + 1) * 2 + 2);

    t = clip_hdrop_parse(blk, n, text, sizeof(text), &count);
    CHECK(count == 2);
    CHECK_STR(text, "C:\\a\\b.txt\nD:\\caf\xc3\xa9 \xf0\x9f\x98\x80.png");
    CHECK(t == strlen(text));

    /* Nothing to build, bad UTF-8, too small. */
    CHECK(clip_hdrop_build("\n\n", 2, blk, sizeof(blk)) == 0);
    CHECK(clip_hdrop_build("a\xff", 2, blk, sizeof(blk)) == 0);
    CHECK(clip_hdrop_build("\xc0\x80", 2, blk, sizeof(blk)) == 0);   /* overlong */
    CHECK(clip_hdrop_build(lines, strlen(lines), blk, 30) == 0);

    /* Parse refuses short, ANSI, out-of-range pFiles and lone surrogates. */
    n = clip_hdrop_build("C:\\x", 4, blk, sizeof(blk));
    CHECK(clip_hdrop_parse(blk, 10, text, sizeof(text), &count) == 0);
    CHECK(clip_hdrop_parse(blk, n, text, 4, &count) == 0);        /* output too small */
    blk[16] = 0;
    CHECK(clip_hdrop_parse(blk, n, text, sizeof(text), &count) == 0);
    blk[16] = 1;
    blk[0] = 0xff;
    CHECK(clip_hdrop_parse(blk, n, text, sizeof(text), &count) == 0);
    blk[0] = CLIP_HDROP_HEADER_SIZE;
    blk[CLIP_HDROP_HEADER_SIZE] = 0x00;                           /* U+DC00 low surrogate alone */
    blk[CLIP_HDROP_HEADER_SIZE + 1] = 0xdc;
    CHECK(clip_hdrop_parse(blk, n, text, sizeof(text), &count) == 0);

    return g_test_failures ? 1 : 0;
}
