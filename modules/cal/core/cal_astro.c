// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "cal_astro.h"

#include <math.h>

#define CAL_PI 3.14159265358979323846
#define CAL_DR (CAL_PI / 180.0)

double cal_new_moon_ut(long k)
{
    double kk = (double)k;
    double t = kk / 1236.85; /* Julian centuries since 1900-01-01 */
    double t2 = t * t, t3 = t2 * t;

    /* Mean new moon plus the secular term. */
    double jd = 2415020.75933 + 29.53058868 * kk + 0.0001178 * t2 - 0.000000155 * t3;
    jd += 0.00033 * sin((166.56 + 132.87 * t - 0.009173 * t2) * CAL_DR);

    double m = 359.2242 + 29.10535608 * kk - 0.0000333 * t2 - 0.00000347 * t3;  /* sun anomaly */
    double mpr = 306.0253 + 385.81691806 * kk + 0.0107306 * t2 + 0.00001236 * t3; /* moon anomaly */
    double f = 21.2964 + 390.67050646 * kk - 0.0016528 * t2 - 0.00000239 * t3;  /* moon latitude */

    double c1 = (0.1734 - 0.000393 * t) * sin(m * CAL_DR) + 0.0021 * sin(2.0 * m * CAL_DR);
    c1 += -0.4068 * sin(mpr * CAL_DR) + 0.0161 * sin(2.0 * mpr * CAL_DR);
    c1 += -0.0004 * sin(3.0 * mpr * CAL_DR);
    c1 += 0.0104 * sin(2.0 * f * CAL_DR) - 0.0051 * sin((m + mpr) * CAL_DR);
    c1 += -0.0074 * sin((m - mpr) * CAL_DR) + 0.0004 * sin((2.0 * f + m) * CAL_DR);
    c1 += -0.0004 * sin((2.0 * f - m) * CAL_DR) - 0.0006 * sin((2.0 * f + mpr) * CAL_DR);
    c1 += 0.0010 * sin((2.0 * f - mpr) * CAL_DR) + 0.0005 * sin((2.0 * mpr + m) * CAL_DR);

    /* Legacy Delta T polynomial (days), converting the dynamical time above to UT. */
    double delta_t;
    if (t < -11.0)
        delta_t = 0.001 + 0.000839 * t + 0.0002261 * t2 - 0.00000845 * t3 - 0.000000081 * t * t3;
    else
        delta_t = -0.000278 + 0.000265 * t + 0.000262 * t2;
    return jd + c1 - delta_t;
}

double cal_sun_longitude(double jd_ut, int apparent)
{
    double t = (jd_ut - 2451545.0) / 36525.0; /* Julian centuries since J2000 */
    double t2 = t * t;
    double m = 357.52910 + 35999.05030 * t - 0.0001559 * t2 - 0.00000048 * t * t2; /* mean anomaly */
    double l0 = 280.46645 + 36000.76983 * t + 0.0003032 * t2; /* mean longitude */
    double dl = (1.914600 - 0.004817 * t - 0.000014 * t2) * sin(m * CAL_DR);
    dl += (0.019993 - 0.000101 * t) * sin(2.0 * m * CAL_DR) + 0.000290 * sin(3.0 * m * CAL_DR);
    double l = l0 + dl;
    if (apparent) {
        double omega = 125.04 - 1934.136 * t;
        l += -0.00569 - 0.00478 * sin(omega * CAL_DR);
    }
    l = fmod(l, 360.0);
    if (l < 0.0)
        l += 360.0;
    if (l >= 360.0) /* -tiny + 360 rounds to 360 */
        l = 0.0;
    return l;
}

long cal_civil_day(double jd_ut)
{
    /* The bound keeps the conversion to long defined (also for a 32-bit long); NaN fails it. */
    if (!(jd_ut > -1.0e9 && jd_ut < 1.0e9))
        return -1;
    return (long)floor(jd_ut + 0.5 + CAL_TZ_HOURS / 24.0);
}
