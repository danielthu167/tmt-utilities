// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "rec_filename.h"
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
    struct tm t = make_tm(2026, 9, 25, 9, 7, 3);

    CHECK(rec_format_filename(&t, "Screen Recording", "at", 1, "mov", buf, sizeof(buf)) == 0);
    CHECK_STR(buf, "Screen Recording 2026-09-25 at 09.07.03.mov");

    CHECK(rec_format_filename(&t, "Screen Recording", "at", 3, "mp4", buf, sizeof(buf)) == 0);
    CHECK_STR(buf, "Screen Recording 2026-09-25 at 09.07.03 (3).mp4");

    /* UTF-8 prefix/joiner pass through. */
    CHECK(rec_format_filename(&t, "Quay m\xc3\xa0n h\xc3\xacnh", "l\xc3\xba\x63", 1, "mov", buf, sizeof(buf)) == 0);
    CHECK_STR(buf, "Quay m\xc3\xa0n h\xc3\xacnh 2026-09-25 l\xc3\xba\x63 09.07.03.mov");

    /* Extension must not contain a path separator or dot tricks. */
    CHECK(rec_format_filename(&t, "Screen Recording", "at", 1, "../x", buf, sizeof(buf)) == -1);
    CHECK_STR(buf, "");
    CHECK(rec_format_filename(&t, "a/b", "at", 1, "mov", buf, sizeof(buf)) == -1);

    char small[8];
    CHECK(rec_format_filename(&t, "Screen Recording", "at", 1, "mov", small, sizeof(small)) == -1);
    CHECK_STR(small, "");
    CHECK(rec_format_filename(&t, "Screen Recording", "at", 1, NULL, buf, sizeof(buf)) == -1);
    CHECK(rec_format_filename(&t, "Screen Recording", "at", 1, "mov", buf, 0) == -1);
    return TEST_RESULT();
}
