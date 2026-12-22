// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "cal_date.h"
#include "cal_holiday.h"
#include "test_util.h"

#include <limits.h>

/* Checks that the holidays of a day are exactly the expected ids (in order) with day-off flags. */
static void check_day(int y, int m, int d, const CalHoliday *want, size_t n, int line)
{
    CalHoliday got[8];
    size_t c = cal_holidays(cal_jdn(y, m, d), got, 8);
    int ok = c == n;
    for (size_t i = 0; ok && i < n; i++)
        ok = got[i].id == want[i].id && got[i].day_off == want[i].day_off;
    if (!ok) {
        fprintf(stderr, "line %d: %04d-%02d-%02d: got %zu holidays, expected %zu\n", line, y, m, d, c, n);
        for (size_t i = 0; i < c && i < 8; i++)
            fprintf(stderr, "  got id %d off %d\n", (int)got[i].id, got[i].day_off);
        g_test_failures++;
    }
}
#define DAY(y, m, d, ...) do { \
    static const CalHoliday w_[] = {__VA_ARGS__}; \
    check_day(y, m, d, w_, sizeof(w_) / sizeof(w_[0]), __LINE__); \
} while (0)
#define NONE(y, m, d) check_day(y, m, d, NULL, 0, __LINE__)

static void test_table(void)
{
    DAY(2026, 1, 1, {CAL_HOL_NEW_YEAR, 1});
    DAY(2026, 2, 16, {CAL_HOL_TET_EVE, 1}); /* 29/12 */
    DAY(2024, 2, 9, {CAL_HOL_TET_EVE, 1});  /* 30/12 */
    DAY(2026, 2, 17, {CAL_HOL_TET, 1});
    DAY(2026, 2, 18, {CAL_HOL_TET, 1});
    DAY(2026, 2, 19, {CAL_HOL_TET, 1});
    DAY(2026, 4, 26, {CAL_HOL_HUNG_KINGS, 1}); /* 10/3 */
    DAY(2026, 9, 25, {CAL_HOL_MID_AUTUMN, 0}); /* 15/8 */
    DAY(2025, 10, 6, {CAL_HOL_MID_AUTUMN, 0});
    DAY(2026, 9, 2, {CAL_HOL_NATIONAL, 1});
    DAY(2011, 2, 3, {CAL_HOL_PARTY, 0}, {CAL_HOL_TET, 1}); /* solar first, then lunar */
    DAY(2020, 9, 2, {CAL_HOL_NATIONAL, 1}, {CAL_HOL_VU_LAN, 0}); /* 15/7 */
    DAY(2026, 3, 8, {CAL_HOL_WOMEN, 0});
    DAY(2026, 4, 30, {CAL_HOL_LIBERATION, 1});
    DAY(2026, 12, 25, {CAL_HOL_CHRISTMAS, 0});
    DAY(2026, 2, 3, {CAL_HOL_PARTY, 0});
}

static void test_leap_and_plain(void)
{
    /* 3/2 leap (2023-03-24): the lunar table applies to regular months only. */
    NONE(2023, 3, 24);
    NONE(2023, 4, 24); /* 5/3 */
    /* 15/4 leap (2020-06-06) is not Buddha's birthday; the regular 15/4 is. */
    NONE(2020, 6, 6);
    DAY(2020, 5, 7, {CAL_HOL_BUDDHA, 0});
    NONE(2026, 5, 12);
}

static void test_api_edges(void)
{
    CalHoliday one[1];
    CalHoliday two[2];
    long j = cal_jdn(2011, 2, 3);
    CHECK(cal_holidays(j, one, 1) == 1);
    CHECK(one[0].id == CAL_HOL_PARTY);
    CHECK(cal_holidays(j, two, 2) == 2);
    CHECK(cal_holidays(j, NULL, 2) == 0);
    CHECK(cal_holidays(j, two, 0) == 0);

    CHECK(cal_holidays(cal_jdn(1850, 1, 1), two, 2) == 0);
    CHECK(cal_holidays(cal_jdn(2150, 1, 1), two, 2) == 0);
    CHECK(cal_holidays(-1, two, 2) == 0);
    CHECK(cal_holidays(LONG_MAX, two, 2) == 0);
    CHECK(cal_holidays(LONG_MIN, two, 2) == 0);
}

static void test_year_totals(void)
{
    /* Every year in range has exactly one Tet eve and three Tet days. */
    int bad = 0;
    for (int y = 1950; y <= 2050; y++) {
        int eve = 0, tet = 0;
        for (long j = cal_jdn(y, 1, 1); j <= cal_jdn(y, 12, 31); j++) {
            CalHoliday h[8];
            size_t c = cal_holidays(j, h, 8);
            for (size_t i = 0; i < c; i++) {
                if (h[i].id == CAL_HOL_TET_EVE)
                    eve++;
                if (h[i].id == CAL_HOL_TET)
                    tet++;
            }
        }
        if (eve != 1 || tet != 3)
            bad++;
    }
    CHECK(bad == 0);
}

int main(void)
{
    test_table();
    test_leap_and_plain();
    test_api_edges();
    test_year_totals();
    return TEST_RESULT();
}
