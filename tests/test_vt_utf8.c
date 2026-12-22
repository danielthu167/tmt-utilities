// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "vt_utf8.h"
#include "test_util.h"

static int feed_all(const char *s, uint32_t *out, int max)
{
    VtUtf8 d;
    int n = 0;
    uint32_t cp[2];

    vt_utf8_reset(&d);
    for (const unsigned char *p = (const unsigned char *)s; *p; p++) {
        int got = vt_utf8_feed(&d, *p, cp);
        for (int i = 0; i < got && n < max; i++) {
            out[n++] = cp[i];
        }
    }
    return n;
}

int main(void)
{
    uint32_t o[8];
    VtUtf8 d;
    uint32_t cp[2];

    CHECK(feed_all("A\xC3\xA9", o, 8) == 2);
    CHECK(o[0] == 'A');
    CHECK(o[1] == 0xE9);

    CHECK(feed_all("\xE1\xBA\xA1", o, 8) == 1); /* ạ */
    CHECK(o[0] == 0x1EA1);

    CHECK(feed_all("\xF0\x9F\x98\x80", o, 8) == 1);
    CHECK(o[0] == 0x1F600);

    /* truncated: lead byte with no valid continuation, the offending byte re-fed */
    CHECK(feed_all("\xC3" "A", o, 8) == 2);
    CHECK(o[0] == 0xFFFD);
    CHECK(o[1] == 'A');

    /* overlong */
    CHECK(feed_all("\xC0\xAF", o, 8) >= 1);
    CHECK(o[0] == 0xFFFD);

    /* split feed */
    vt_utf8_reset(&d);
    CHECK(vt_utf8_feed(&d, 0xE4, cp) == 0);
    CHECK(vt_utf8_feed(&d, 0xB8, cp) == 0);
    CHECK(vt_utf8_feed(&d, 0xAD, cp) == 1);
    CHECK(cp[0] == 0x4E2D);

    CHECK(vt_wcwidth('a') == 1);
    CHECK(vt_wcwidth(0x4E2D) == 2);
    CHECK(vt_wcwidth(0x0301) == 0);
    CHECK(vt_wcwidth(0x1F600) == 2);
    CHECK(vt_wcwidth(0x07) == -1);

    return TEST_RESULT();
}
