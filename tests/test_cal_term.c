// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "cal_date.h"
#include "cal_term.h"
#include "test_util.h"

#include <limits.h>

/* Term starts of 2026: month, day, index (0 = March equinox). */
static const int starts[][3] = {
    {1, 5, 19},  {1, 20, 20}, {2, 4, 21},  {2, 18, 22}, {3, 5, 23},  {3, 20, 0},
    {4, 5, 1},   {4, 20, 2},  {5, 5, 3},   {5, 21, 4},  {6, 5, 5},   {6, 21, 6},
    {7, 7, 7},   {7, 23, 8},  {8, 7, 9},   {8, 23, 10}, {9, 7, 11},  {9, 23, 12},
    {10, 8, 13}, {10, 23, 14}, {11, 7, 15}, {11, 22, 16}, {12, 7, 17}, {12, 22, 18},
};

static void test_starts(void)
{
    for (size_t i = 0; i < sizeof(starts) / sizeof(starts[0]); i++) {
        long j = cal_jdn(2026, starts[i][0], starts[i][1]);
        int idx = starts[i][2];
        if (cal_term_start(j) != idx || cal_solar_term(j) != idx
            || cal_term_start(j - 1) != -1 || cal_solar_term(j - 1) != (idx + 23) % 24) {
            fprintf(stderr, "term %d at 2026-%02d-%02d: start %d term %d, day before start %d term %d\n",
                    idx, starts[i][0], starts[i][1], cal_term_start(j), cal_solar_term(j),
                    cal_term_start(j - 1), cal_solar_term(j - 1));
            g_test_failures++;
        }
    }
}

static void test_year_cycle(void)
{
    /* Every year has exactly 24 term starts, and the term index never moves backwards. */
    for (int y = 1950; y <= 2050; y += 25) {
        int n = 0, bad = 0;
        long first = cal_jdn(y, 1, 1), last = cal_jdn(y, 12, 31);
        int prev = cal_solar_term(first - 1);
        for (long j = first; j <= last; j++) {
            int t = cal_solar_term(j);
            if (cal_term_start(j) >= 0)
                n++;
            if (t != prev && t != (prev + 1) % 24)
                bad++;
            prev = t;
        }
        CHECK(n == 24);
        CHECK(bad == 0);
    }
}

static void test_invalid(void)
{
    CHECK(cal_solar_term(-1) == -1);
    CHECK(cal_solar_term(LONG_MAX) == -1);
    CHECK(cal_solar_term(LONG_MIN) == -1);
    CHECK(cal_term_start(-1) == -1);
    CHECK(cal_term_start(LONG_MAX) == -1);
}

int main(void)
{
    test_starts();
    test_year_cycle();
    test_invalid();
    return TEST_RESULT();
}
