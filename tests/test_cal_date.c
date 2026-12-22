// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "cal_date.h"
#include "test_util.h"

#include <limits.h>

static int is_leap(int y)
{
    return (y % 4 == 0 && y % 100 != 0) || y % 400 == 0;
}

int main(void)
{
    CHECK(cal_jdn(2000, 1, 1) == 2451545L);
    CHECK(cal_jdn(1900, 1, 1) == 2415021L);
    CHECK(cal_jdn(1970, 1, 1) == 2440588L);

    /* Round trip, consecutive days, 1900-01-01 .. 2100-12-31. */
    long expected = cal_jdn(1900, 1, 1);
    int bad = 0;
    for (int y = 1900; y <= 2100; y++) {
        for (int m = 1; m <= 12; m++) {
            int dim = cal_days_in_month(y, m);
            for (int d = 1; d <= dim; d++) {
                long j = cal_jdn(y, m, d);
                int yy = 0, mm = 0, dd = 0;
                cal_ymd(j, &yy, &mm, &dd);
                if (j != expected || yy != y || mm != m || dd != d)
                    bad++;
                expected++;
            }
        }
    }
    CHECK(bad == 0);
    CHECK(expected == cal_jdn(2101, 1, 1));

    CHECK(cal_weekday(2451545L) == 6);            /* 2000-01-01 Saturday */
    CHECK(cal_weekday(cal_jdn(2026, 9, 30)) == 3); /* Wednesday */

    CHECK(cal_days_in_month(2024, 2) == 29);
    CHECK(cal_days_in_month(2100, 2) == 28);
    CHECK(cal_days_in_month(2000, 2) == 29);
    CHECK(cal_days_in_month(2023, 2) == 28);
    CHECK(cal_days_in_month(2026, 4) == 30);
    CHECK(cal_days_in_month(2026, 12) == 31);
    CHECK(cal_days_in_month(2026, 13) == 0);
    CHECK(cal_days_in_month(2026, 0) == 0);
    for (int y = 1900; y <= 2100; y++)
        CHECK(cal_days_in_month(y, 2) == (is_leap(y) ? 29 : 28));

    CHECK(cal_grid_start(2026, 9, 1) == cal_jdn(2026, 8, 31));
    CHECK(cal_grid_start(2026, 9, 0) == cal_jdn(2026, 8, 30));
    /* A month starting on the first weekday starts the grid on day 1. */
    CHECK(cal_grid_start(2026, 6, 1) == cal_jdn(2026, 6, 1)); /* Monday */
    CHECK(cal_grid_start(2026, 2, 0) == cal_jdn(2026, 2, 1)); /* Sunday */

    /* Out-of-domain input is defined, never overflows. */
    int w1 = cal_weekday(LONG_MAX), w2 = cal_weekday(LONG_MIN);
    CHECK(w1 >= 0 && w1 <= 6);
    CHECK(w2 >= 0 && w2 <= 6);
    CHECK(cal_weekday(-1) == 0); /* JDN 0 is a Monday */
    int yy = 1, mm = 1, dd = 1;
    cal_ymd(LONG_MAX, &yy, &mm, &dd);
    CHECK(yy == 0 && mm == 0 && dd == 0);
    yy = mm = dd = 1;
    cal_ymd(LONG_MIN, &yy, &mm, &dd);
    CHECK(yy == 0 && mm == 0 && dd == 0);
    CHECK(cal_jdn(INT_MAX, 1, 1) == -1);
    CHECK(cal_jdn(INT_MIN, 1, 1) == -1);
    CHECK(cal_jdn(2000, INT_MAX, 1) == -1);
    CHECK(cal_jdn(2000, 13, 1) == -1);
    CHECK(cal_jdn(2000, 1, INT_MAX) == -1);
    CHECK(cal_jdn(2000, 1, 0) == cal_jdn(1999, 12, 31)); /* day arithmetic still works */
    CHECK(cal_jdn(2000, 3, -28) == cal_jdn(2000, 2, 1));
    CHECK(cal_grid_start(2000, 13, 0) == -1);
    return TEST_RESULT();
}
