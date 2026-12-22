// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "cal_astro.h"
#include "cal_date.h"
#include "cal_lunar.h"
#include "test_util.h"

#include <limits.h>

static void check_lunar(int y, int m, int d, int ly, int lm, int ld, int leap, int line)
{
    CalLunar l = {0, 0, 0, -1};
    long jdn = cal_jdn(y, m, d);
    int rc = cal_solar_to_lunar(jdn, &l);
    if (rc != 0 || l.year != ly || l.month != lm || l.day != ld || l.leap != leap) {
        fprintf(stderr, "line %d: %04d-%02d-%02d -> rc %d %d/%d/%d leap %d, expected %d/%d/%d leap %d\n",
                line, y, m, d, rc, l.day, l.month, l.year, l.leap, ld, lm, ly, leap);
        g_test_failures++;
    }
    CalLunar back = {ly, lm, ld, leap};
    long j = cal_lunar_to_solar(&back);
    if (j != jdn) {
        fprintf(stderr, "line %d: %d/%d/%d leap %d -> %ld, expected %ld\n", line, ld, lm, ly, leap, j, jdn);
        g_test_failures++;
    }
}
#define LUNAR(y, m, d, ly, lm, ld, leap) check_lunar(y, m, d, ly, lm, ld, leap, __LINE__)

static long to_solar(int y, int m, int d, int leap)
{
    CalLunar l = {y, m, d, leap};
    return cal_lunar_to_solar(&l);
}

static void test_astro(void)
{
    double nm = cal_new_moon_ut(1237);
    CHECK(cal_civil_day(nm) == cal_jdn(2000, 1, 7));
    CHECK_NEAR(nm, 2451550.26, 0.004);
    CHECK_NEAR(cal_new_moon_ut(0), 2415021.0, 0.5); /* k = 0 near 1900-01-01 */

    /* 2000-01-01 12:00: true longitude 280.38, apparent a little less. */
    CHECK_NEAR(cal_sun_longitude(2451545.0, 0), 280.382, 0.01);
    CHECK(cal_sun_longitude(2451545.0, 1) < cal_sun_longitude(2451545.0, 0));
    CHECK_NEAR(cal_sun_longitude(2451545.0, 1), 280.373, 0.01);
    /* December solstice 2024-12-21 09:20 UT. */
    CHECK_NEAR(cal_sun_longitude(2460665.889, 1), 270.0, 0.02);
    /* March equinox 2025-03-20 09:01 UT: wraps to [0, 360). */
    double eq = cal_sun_longitude(2460754.876, 1);
    CHECK(eq < 0.05 || eq > 359.95);
    int bad = 0;
    for (double jd = 2415020.5; jd < 2488434.5; jd += 3.3) {
        double a = cal_sun_longitude(jd, 0), b = cal_sun_longitude(jd, 1);
        if (!(a >= 0.0 && a < 360.0 && b >= 0.0 && b < 360.0))
            bad++;
    }
    CHECK(bad == 0);

    /* Civil day boundaries at UTC+7: 17:00 UT is local midnight. */
    CHECK(cal_civil_day(2451545.0) == 2451545L);            /* 12:00 UT = 19:00 local */
    CHECK(cal_civil_day(2451545.0 + 4.9 / 24.0) == 2451545L); /* 16:54 UT */
    CHECK(cal_civil_day(2451545.0 + 5.1 / 24.0) == 2451546L); /* 17:06 UT */
    CHECK(cal_civil_day(2451544.5 - 7.1 / 24.0) == 2451544L); /* 23:54 local on the 31st */
}

static void test_tet(void)
{
    static const int tet[][3] = {
        {1985, 1, 21}, {1986, 2, 9},  {1987, 1, 29}, {1988, 2, 17}, {1989, 2, 6},
        {1990, 1, 27}, {1991, 2, 15}, {1992, 2, 4},  {1993, 1, 23}, {1994, 2, 10},
        {1995, 1, 31}, {1996, 2, 19}, {1997, 2, 7},  {1998, 1, 28}, {1999, 2, 16},
        {2000, 2, 5},  {2001, 1, 24}, {2002, 2, 12}, {2003, 2, 1},  {2004, 1, 22},
        {2005, 2, 9},  {2006, 1, 29}, {2007, 2, 17}, {2008, 2, 7},  {2009, 1, 26},
        {2010, 2, 14}, {2011, 2, 3},  {2012, 1, 23}, {2013, 2, 10}, {2014, 1, 31},
        {2015, 2, 19}, {2016, 2, 8},  {2017, 1, 28}, {2018, 2, 16}, {2019, 2, 5},
        {2020, 1, 25}, {2021, 2, 12}, {2022, 2, 1},  {2023, 1, 22}, {2024, 2, 10},
        {2025, 1, 29}, {2026, 2, 17}, {2027, 2, 6},  {2028, 1, 26}, {2029, 2, 13},
        {2030, 2, 2},
    };
    for (size_t i = 0; i < sizeof(tet) / sizeof(tet[0]); i++) {
        int y = tet[i][0];
        LUNAR(y, tet[i][1], tet[i][2], y, 1, 1, 0);
        CalLunar eve = {0, 0, 0, -1};
        long j = cal_jdn(y, tet[i][1], tet[i][2]) - 1;
        CHECK(cal_solar_to_lunar(j, &eve) == 0);
        int last = cal_month_length(y - 1, 12, 0);
        if (eve.year != y - 1 || eve.month != 12 || eve.leap != 0 || eve.day != last || last < 29) {
            fprintf(stderr, "Tet %d: eve is %d/%d/%d leap %d (month 12 has %d days)\n",
                    y, eve.day, eve.month, eve.year, eve.leap, last);
            g_test_failures++;
        }
    }
}

static void test_leap_months(void)
{
    static const int leaps[][2] = {
        {1985, 2}, {1987, 7}, {1990, 5}, {1993, 3}, {1995, 8}, {1998, 5},
        {2001, 4}, {2004, 2}, {2006, 7}, {2009, 5}, {2012, 4}, {2014, 9},
        {2017, 6}, {2020, 4}, {2023, 2}, {2025, 6}, {2028, 5},
    };
    for (int y = 1985; y <= 2030; y++) {
        int expected = 0;
        for (size_t i = 0; i < sizeof(leaps) / sizeof(leaps[0]); i++)
            if (leaps[i][0] == y)
                expected = leaps[i][1];
        int got = cal_leap_month(y);
        if (got != expected) {
            fprintf(stderr, "leap month %d: got %d, expected %d\n", y, got, expected);
            g_test_failures++;
        }
    }
    CHECK(cal_leap_month(2033) == 11);
    CHECK(cal_leap_month(1899) == -1);
    CHECK(cal_leap_month(2101) == -1);
    CHECK(cal_leap_month(1900) == 8);
    CHECK(cal_leap_month(2099) == 2);
    CHECK(cal_leap_month(2100) == 0);
}

static void test_edges(void)
{
    LUNAR(2020, 5, 22, 2020, 4, 30, 0);
    LUNAR(2020, 5, 23, 2020, 4, 1, 1);
    LUNAR(2020, 6, 21, 2020, 5, 1, 0);
    LUNAR(2023, 3, 21, 2023, 2, 30, 0);
    LUNAR(2023, 3, 22, 2023, 2, 1, 1);
    LUNAR(2023, 4, 19, 2023, 2, 29, 1);
    LUNAR(2023, 4, 20, 2023, 3, 1, 0);
    LUNAR(2025, 7, 24, 2025, 6, 30, 0);
    LUNAR(2025, 7, 25, 2025, 6, 1, 1);
    LUNAR(2025, 8, 22, 2025, 6, 29, 1);
    LUNAR(2025, 8, 23, 2025, 7, 1, 0);
    LUNAR(1985, 3, 21, 1985, 2, 1, 1);

    /* New moons a few minutes before midnight UTC+7. */
    LUNAR(1997, 12, 29, 1997, 12, 1, 0);
    LUNAR(1997, 12, 28, 1997, 11, 29, 0);
    LUNAR(1996, 12, 10, 1996, 11, 1, 0);
    LUNAR(2008, 11, 27, 2008, 11, 1, 0);
    LUNAR(1998, 9, 21, 1998, 8, 1, 0);
    LUNAR(1998, 9, 20, 1998, 7, 30, 0);

    LUNAR(2000, 1, 1, 1999, 11, 25, 0);
    LUNAR(2024, 2, 9, 2023, 12, 30, 0);
    LUNAR(2025, 1, 28, 2024, 12, 29, 0);
}

static void test_reverse_errors(void)
{
    CHECK(to_solar(2024, 2, 1, 1) == -1);
    CHECK(to_solar(2023, 3, 1, 1) == -1);
    CHECK(to_solar(2025, 6, 30, 1) == -1);
    CHECK(to_solar(2025, 6, 29, 1) == cal_jdn(2025, 8, 22));
    CHECK(to_solar(2025, 6, 30, 0) == cal_jdn(2025, 7, 24));
    CHECK(to_solar(2025, 0, 1, 0) == -1);
    CHECK(to_solar(2025, 13, 1, 0) == -1);
    CHECK(to_solar(2025, 1, 0, 0) == -1);
    CHECK(to_solar(2025, 1, 31, 0) == -1);
    CHECK(to_solar(1899, 1, 1, 0) == -1);
    CHECK(to_solar(2101, 1, 1, 0) == -1);
    CHECK(cal_lunar_to_solar(NULL) == -1);

    CHECK(cal_month_length(2025, 6, 1) == 29);
    CHECK(cal_month_length(2025, 6, 0) == 30);
    CHECK(cal_month_length(2024, 2, 1) == 0);
    CHECK(cal_month_length(2024, 13, 0) == 0);
    CHECK(cal_month_length(1899, 1, 0) == 0);

    CalLunar l;
    CHECK(cal_solar_to_lunar(cal_jdn(1899, 6, 1), &l) == -1);
    CHECK(cal_solar_to_lunar(cal_jdn(2102, 6, 1), &l) == -1);
    CHECK(cal_solar_to_lunar(cal_jdn(1900, 1, 1), &l) == -1); /* still lunar 1899 */
    CHECK(cal_solar_to_lunar(cal_jdn(2020, 1, 1), NULL) == -1);
    /* Extreme JDNs are rejected before any arithmetic. */
    CHECK(cal_solar_to_lunar(LONG_MAX, &l) == -1);
    CHECK(cal_solar_to_lunar(LONG_MIN, &l) == -1);
    CHECK(cal_solar_to_lunar(0, &l) == -1);
    CHECK(cal_solar_to_lunar(-1, &l) == -1);
    CHECK(cal_solar_to_lunar(LONG_MAX - 40000, &l) == -1);
    CHECK(cal_civil_day(1e300) == -1);
    CHECK(cal_civil_day(-1e300) == -1);
    CHECK(cal_civil_day(NAN) == -1);
}

static void test_round_trips(void)
{
    int bad = 0;
    CalLunar prev = {0, 0, 0, 0};
    for (long j = cal_jdn(2020, 1, 1); j <= cal_jdn(2030, 12, 31); j++) {
        CalLunar l;
        if (cal_solar_to_lunar(j, &l) != 0 || cal_lunar_to_solar(&l) != j) {
            bad++;
            continue;
        }
        /* Consecutive days: day + 1 in the same month, or day 1 of the next month after a
         * 29/30-day month (the leap copy of the same month, else the following month). */
        if (prev.year != 0) {
            int ok;
            if (l.day != 1) {
                ok = l.day == prev.day + 1 && l.month == prev.month && l.leap == prev.leap
                  && l.year == prev.year;
            } else if (!prev.leap && cal_leap_month(prev.year) == prev.month) {
                ok = (prev.day == 29 || prev.day == 30) && l.month == prev.month && l.leap == 1
                  && l.year == prev.year;
            } else {
                ok = (prev.day == 29 || prev.day == 30) && l.leap == 0
                  && l.month == prev.month % 12 + 1
                  && l.year == prev.year + (prev.month == 12 ? 1 : 0);
            }
            if (!ok)
                bad++;
        }
        prev = l;
    }
    CHECK(bad == 0);

    bad = 0;
    for (int y = 1900; y <= 2100; y++) {
        int leap = cal_leap_month(y);
        if (leap < 0 || leap > 12) {
            bad++;
            continue;
        }
        for (int m = 1; m <= 12; m++) {
            for (int lp = 0; lp <= 1; lp++) {
                if (lp && m != leap)
                    continue;
                int len = cal_month_length(y, m, lp);
                if (len != 29 && len != 30) {
                    bad++;
                    continue;
                }
                const int days[2] = {1, len};
                for (int i = 0; i < 2; i++) {
                    CalLunar in = {y, m, days[i], lp}, out;
                    long j = cal_lunar_to_solar(&in);
                    if (j < 0 || cal_solar_to_lunar(j, &out) != 0 || out.year != y
                        || out.month != m || out.day != days[i] || out.leap != lp)
                        bad++;
                }
                CalLunar over = {y, m, len + 1, lp};
                if (cal_lunar_to_solar(&over) != -1)
                    bad++;
            }
        }
    }
    CHECK(bad == 0);
}

int main(void)
{
    test_astro();
    test_tet();
    test_leap_months();
    test_edges();
    test_reverse_errors();
    test_round_trips();
    return TEST_RESULT();
}
