// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "cal_date.h"

/* Domain limits keep every intermediate below 2^31, so the math is defined with a 32-bit long. */
#define CAL_YEAR_LO (-4700)
#define CAL_YEAR_HI 1000000
#define CAL_DAY_SPAN 100000000

long cal_jdn(int y, int m, int d)
{
    if (y < CAL_YEAR_LO || y > CAL_YEAR_HI || m < 1 || m > 12 || d < -CAL_DAY_SPAN
        || d > CAL_DAY_SPAN)
        return -1;
    long a = (14 - m) / 12;
    long yy = (long)y + 4800 - a;
    long mm = (long)m + 12 * a - 3;
    return (long)d + (153 * mm + 2) / 5 + 365 * yy + yy / 4 - yy / 100 + yy / 400 - 32045;
}

void cal_ymd(long jdn, int *y, int *m, int *d)
{
    int oy = 0, om = 0, od = 0;
    if (jdn >= 0 && jdn <= CAL_JDN_MAX) {
        long a = jdn + 32044;
        long b = (4 * a + 3) / 146097;
        long c = a - 146097 * b / 4;
        long dd = (4 * c + 3) / 1461;
        long e = c - 1461 * dd / 4;
        long mm = (5 * e + 2) / 153;
        od = (int)(e - (153 * mm + 2) / 5 + 1);
        om = (int)(mm + 3 - 12 * (mm / 10));
        oy = (int)(100 * b + dd - 4800 + mm / 10);
    }
    if (d)
        *d = od;
    if (m)
        *m = om;
    if (y)
        *y = oy;
}

int cal_weekday(long jdn)
{
    /* jdn % 7 is in -6..6, so adding 8 cannot overflow; JDN 0 is a Monday. */
    return (int)((jdn % 7 + 8) % 7);
}

int cal_days_in_month(int y, int m)
{
    static const int days[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (m < 1 || m > 12)
        return 0;
    if (m == 2 && ((y % 4 == 0 && y % 100 != 0) || y % 400 == 0))
        return 29;
    return days[m - 1];
}

long cal_grid_start(int y, int m, int first_weekday)
{
    long first = cal_jdn(y, m, 1);
    if (first < 0)
        return -1;
    int fw = first_weekday % 7;
    if (fw < 0)
        fw += 7;
    int back = (cal_weekday(first) - fw + 7) % 7;
    return first - back;
}
