// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "rec_time.h"
#include "test_util.h"

int main(void)
{
    char buf[16];
    CHECK(rec_format_elapsed(0, buf, sizeof(buf)) == 0);
    CHECK_STR(buf, "00:00");
    CHECK(rec_format_elapsed(999, buf, sizeof(buf)) == 0);
    CHECK_STR(buf, "00:00");
    CHECK(rec_format_elapsed(83000, buf, sizeof(buf)) == 0);
    CHECK_STR(buf, "01:23");
    CHECK(rec_format_elapsed(3599999, buf, sizeof(buf)) == 0);
    CHECK_STR(buf, "59:59");
    CHECK(rec_format_elapsed(3600000, buf, sizeof(buf)) == 0);
    CHECK_STR(buf, "1:00:00");
    CHECK(rec_format_elapsed(36125000ull, buf, sizeof(buf)) == 0);
    CHECK_STR(buf, "10:02:05");
    char tiny[4];
    CHECK(rec_format_elapsed(0, tiny, sizeof(tiny)) == -1);
    CHECK_STR(tiny, "");
    return TEST_RESULT();
}
