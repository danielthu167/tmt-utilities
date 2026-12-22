// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "cal_term.h"

#include "cal_astro.h"
#include "cal_date.h"

#include <math.h>

/* Term index in effect at an instant (the sun longitude is in [0, 360)). */
static int term_at(double jd_ut)
{
    return (int)floor(cal_sun_longitude(jd_ut, 1) / 15.0);
}

/* JD (UT) at which the UTC+7 civil day jdn ends: civil day jdn starts at local midnight, which
 * is jdn - 0.5 in local time, so the next local midnight is jdn + 0.5 - 7/24 in UT. */
static double day_end_ut(long jdn)
{
    return (double)jdn + 0.5 - CAL_TZ_HOURS / 24.0;
}

int cal_solar_term(long jdn)
{
    if (jdn < 0 || jdn > CAL_JDN_MAX)
        return -1;
    return term_at(day_end_ut(jdn));
}

int cal_term_start(long jdn)
{
    if (jdn < 0 || jdn > CAL_JDN_MAX)
        return -1;
    int end = term_at(day_end_ut(jdn));
    int before = term_at(day_end_ut(jdn - 1));
    return end != before ? end : -1;
}
