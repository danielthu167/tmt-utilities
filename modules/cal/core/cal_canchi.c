// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "cal_canchi.h"

#include "cal_date.h"

#define YEAR_LIMIT 1000000

/* Base pattern for a Ty / Ngo day: hours Ty, Suu, Mao, Ngo, Than, Dau. */
#define HOANGDAO_BASE 0x34Bu

static long pos_mod(long v, long m)
{
    long r = v % m;
    return r < 0 ? r + m : r;
}

CalCanChi cal_canchi_day(long jdn)
{
    CalCanChi c = {-1, -1};
    if (jdn < 0 || jdn > CAL_JDN_MAX)
        return c;
    c.stem = (int)((jdn + 9) % 10);
    c.branch = (int)((jdn + 1) % 12);
    return c;
}

CalCanChi cal_canchi_month(int year, int month)
{
    CalCanChi c = {-1, -1};
    if (month < 1 || month > 12 || year < -YEAR_LIMIT || year > YEAR_LIMIT)
        return c;
    c.stem = (int)pos_mod(12L * year + month + 3, 10);
    c.branch = (month + 1) % 12;
    return c;
}

CalCanChi cal_canchi_year(int year)
{
    CalCanChi c = {-1, -1};
    if (year < -YEAR_LIMIT || year > YEAR_LIMIT)
        return c;
    c.stem = (int)pos_mod((long)year + 6, 10);
    c.branch = (int)pos_mod((long)year + 8, 12);
    return c;
}

unsigned cal_hoangdao_hours(long jdn)
{
    CalCanChi d = cal_canchi_day(jdn);
    if (d.branch < 0)
        return 0u;
    /* Rotate the pattern two hours per pair of day branches (Ty/Ngo, Suu/Mui, ...). */
    unsigned shift = (unsigned)(d.branch % 6) * 2u;
    return ((HOANGDAO_BASE << shift) | (HOANGDAO_BASE >> (12u - shift))) & 0xFFFu;
}

int cal_hour_branch(int hour)
{
    if (hour < 0 || hour > 23)
        return -1;
    return ((hour + 1) / 2) % 12;
}
