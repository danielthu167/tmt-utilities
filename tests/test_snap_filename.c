// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "snap_filename.h"
#include "test_util.h"

#include <string.h>

static struct tm make_tm(int y, int mo, int d, int h, int mi, int s)
{
    struct tm t;
    memset(&t, 0, sizeof(t));
    t.tm_year = y - 1900;
    t.tm_mon = mo - 1;
    t.tm_mday = d;
    t.tm_hour = h;
    t.tm_min = mi;
    t.tm_sec = s;
    return t;
}

int main(void)
{
    char buf[256];
    struct tm t = make_tm(2026, 9, 22, 14, 5, 33);

    CHECK(snap_format_filename(&t, "Screenshot", "at", 1, buf, sizeof(buf)) == 0);
    CHECK_STR(buf, "Screenshot 2026-09-22 at 14.05.33.png");

    /* n <= 1 means no suffix. */
    CHECK(snap_format_filename(&t, "Screenshot", "at", 0, buf, sizeof(buf)) == 0);
    CHECK_STR(buf, "Screenshot 2026-09-22 at 14.05.33.png");

    CHECK(snap_format_filename(&t, "Screenshot", "at", 2, buf, sizeof(buf)) == 0);
    CHECK_STR(buf, "Screenshot 2026-09-22 at 14.05.33 (2).png");

    /* Zero padding on every field. */
    struct tm early = make_tm(2026, 1, 2, 3, 4, 5);
    CHECK(snap_format_filename(&early, "Screenshot", "at", 1, buf, sizeof(buf)) == 0);
    CHECK_STR(buf, "Screenshot 2026-01-02 at 03.04.05.png");

    /* UTF-8 prefix/joiner pass through untouched. */
    CHECK(snap_format_filename(&t, "\xe1\xba\xa2nh ch\xe1\xbb\xa5p m\xc3\xa0n h\xc3\xacnh", "l\xc3\xba\x63", 1,
                               buf, sizeof(buf)) == 0);
    CHECK_STR(buf, "\xe1\xba\xa2nh ch\xe1\xbb\xa5p m\xc3\xa0n h\xc3\xacnh 2026-09-22 l\xc3\xba\x63 14.05.33.png");

    /* Too small: -1 and an empty, terminated buffer. */
    char small[10];
    memset(small, 'x', sizeof(small));
    CHECK(snap_format_filename(&t, "Screenshot", "at", 1, small, sizeof(small)) == -1);
    CHECK_STR(small, "");

    /* Exact fit: 37 chars + NUL. */
    char exact[38];
    CHECK(snap_format_filename(&t, "Screenshot", "at", 1, exact, sizeof(exact)) == 0);
    CHECK(snap_format_filename(&t, "Screenshot", "at", 1, exact, sizeof(exact) - 1) == -1);

    CHECK(snap_format_filename(&t, "Screenshot", "at", 1, buf, 0) == -1);

    return TEST_RESULT();
}
