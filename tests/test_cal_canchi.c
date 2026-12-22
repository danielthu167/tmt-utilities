// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "cal_canchi.h"
#include "cal_date.h"
#include "test_util.h"

#include <limits.h>

static int same(CalCanChi c, int stem, int branch)
{
    return c.stem == stem && c.branch == branch;
}

static int bits(unsigned v)
{
    int n = 0;
    for (; v; v >>= 1)
        n += (int)(v & 1u);
    return n;
}

static void test_day_year_month(void)
{
    CHECK(same(cal_canchi_day(cal_jdn(2000, 1, 1)), 4, 6));  /* Mau Ngo */
    CHECK(same(cal_canchi_day(cal_jdn(2024, 2, 10)), 0, 4)); /* Giap Thin */

    CHECK(same(cal_canchi_year(1985), 1, 1)); /* At Suu */
    CHECK(same(cal_canchi_year(2024), 0, 4));
    CHECK(same(cal_canchi_year(2026), 2, 6)); /* Binh Ngo */

    CHECK(same(cal_canchi_month(2024, 1), 2, 2)); /* Binh Dan */
    CHECK(same(cal_canchi_month(2026, 8), 3, 9)); /* Dinh Dau */
    CHECK(same(cal_canchi_month(2023, 2), 1, 3)); /* At Mao, also its leap month */

    /* Consecutive days advance stem and branch by one. */
    CalCanChi a = cal_canchi_day(cal_jdn(2026, 12, 31));
    CalCanChi b = cal_canchi_day(cal_jdn(2027, 1, 1));
    CHECK(b.stem == (a.stem + 1) % 10 && b.branch == (a.branch + 1) % 12);
}

static void test_hoangdao(void)
{
    CHECK(cal_hoangdao_hours(cal_jdn(2000, 1, 1)) == 0x34Bu); /* Ngo day */
    CHECK(cal_hoangdao_hours(cal_jdn(2000, 1, 2)) == 0xD2Cu); /* Mui day */

    int bad = 0;
    for (long j = cal_jdn(2026, 1, 1); j <= cal_jdn(2026, 12, 31); j++) {
        unsigned p = cal_hoangdao_hours(j);
        if (bits(p) != 6 || (p & ~0xFFFu) != 0)
            bad++;
        /* The pattern repeats every 6 day branches. */
        if (p != cal_hoangdao_hours(j + 6))
            bad++;
    }
    CHECK(bad == 0);
}

static void test_hour_branch(void)
{
    CHECK(cal_hour_branch(23) == 0);
    CHECK(cal_hour_branch(0) == 0);
    CHECK(cal_hour_branch(1) == 1);
    CHECK(cal_hour_branch(2) == 1);
    CHECK(cal_hour_branch(12) == 6);
    CHECK(cal_hour_branch(22) == 11);
    CHECK(cal_hour_branch(24) == -1);
    CHECK(cal_hour_branch(-1) == -1);
}

static void test_invalid(void)
{
    CHECK(same(cal_canchi_day(-1), -1, -1));
    CHECK(same(cal_canchi_month(2024, 0), -1, -1));
    CHECK(same(cal_canchi_month(2024, 13), -1, -1));
    CHECK(same(cal_canchi_month(INT_MAX, 5), -1, -1));
    CHECK(same(cal_canchi_year(INT_MIN), -1, -1));
    CHECK(cal_hoangdao_hours(-1) == 0u);
    CHECK(cal_hoangdao_hours(LONG_MAX) == 0u);
    CHECK(same(cal_canchi_day(LONG_MAX), -1, -1));
}

int main(void)
{
    test_day_year_month();
    test_hoangdao();
    test_hour_branch();
    test_invalid();
    return TEST_RESULT();
}
