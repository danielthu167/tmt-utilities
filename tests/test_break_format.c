// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "break_format.h"
#include "test_util.h"

static void check_clock(uint64_t ms, const char *expected)
{
    char buf[16];
    CHECK(break_format_clock(ms, buf, sizeof(buf)) == 0);
    CHECK_STR(buf, expected);
}

static void check_split(uint64_t ms, int round_up, unsigned h, unsigned m)
{
    unsigned hours = 99, minutes = 99;
    break_split_minutes(ms, round_up, &hours, &minutes);
    CHECK(hours == h);
    CHECK(minutes == m);
}

int main(void)
{
    check_clock(0, "00:00");
    check_clock(1, "00:01");
    check_clock(59000, "00:59");
    check_clock(59001, "01:00");
    check_clock(299000, "04:59");
    check_clock(300000, "05:00");
    check_clock(3599000, "59:59");
    check_clock(3600000, "1:00:00");
    check_clock(3661000, "1:01:01");

    char small[5] = "xxxx";
    CHECK(break_format_clock(0, small, sizeof(small)) == -1);
    CHECK_STR(small, "");
    char none[1] = {'x'};
    CHECK(break_format_clock(0, none, 0) == -1);
    CHECK(none[0] == 'x');

    check_split(0, 0, 0, 0);
    check_split(59999, 0, 0, 0);
    check_split(59999, 1, 0, 1);
    check_split(60000, 1, 0, 1);
    check_split(60001, 1, 0, 2);
    check_split((3u * 60u + 25u) * 60000u, 0, 3, 25);
    check_split(3600000, 1, 1, 0);
    return TEST_RESULT();
}
