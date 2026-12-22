// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "cal_lunar.h"

#include "cal_astro.h"
#include "cal_date.h"

#include <math.h>
#include <stddef.h>

#define CAL_SYNODIC 29.530588853
#define CAL_NM_EPOCH_JDN 2415021L /* civil day of lunation 0 */

/* One "sui": the lunar months from month 11 of the previous lunar year up to (not including)
 * month 11 of this one. Built per call on the stack. */
typedef struct CalSui {
    int year;        /* lunar year whose month 11 closes the sui */
    int count;       /* 12, or 13 when the sui holds a leap month */
    int leap;        /* index (1..12) of the leap month, 0 when none */
    long start[14];  /* month start JDNs; start[count] = next month 11 */
} CalSui;

static long new_moon_day(long k)
{
    return cal_civil_day(cal_new_moon_ut(k));
}

/* 30-degree sector (0..11) of the sun's true longitude at the start (00:00 UTC+7) of day jdn. */
static int sun_sector(long jdn)
{
    double jd = (double)jdn - 0.5 - CAL_TZ_HOURS / 24.0;
    return (int)floor(cal_sun_longitude(jd, 0) / 30.0);
}

/* Lunation index of month 11 of solar year y: the new moon month holding the December solstice. */
static long month11_lunation(int y)
{
    long off = cal_jdn(y, 12, 31) - CAL_NM_EPOCH_JDN;
    long k = (long)floor((double)off / CAL_SYNODIC);
    if (sun_sector(new_moon_day(k)) >= 9) /* solstice already passed when month k began */
        k--;
    return k;
}

/* Builds the sui closed by month 11 of year; -1 if the lunation count is inconsistent. */
static int sui_build(int year, CalSui *s)
{
    long k0 = month11_lunation(year - 1);
    long k1 = month11_lunation(year);
    long n = k1 - k0;
    if (n != 12 && n != 13)
        return -1;
    s->year = year;
    s->count = (int)n;
    s->leap = 0;
    for (int i = 0; i <= s->count; i++)
        s->start[i] = new_moon_day(k0 + i);
    if (s->count == 13) {
        int prev = sun_sector(s->start[1]);
        for (int i = 1; i < 13; i++) {
            int next = sun_sector(s->start[i + 1]);
            if (next == prev) { /* month i holds no principal term */
                s->leap = i;
                break;
            }
            prev = next;
        }
        if (s->leap == 0)
            return -1;
    }
    return 0;
}

/* Lunar label of month index i of a sui. */
static void sui_label(const CalSui *s, int i, CalLunar *out)
{
    int seq = (s->leap && i >= s->leap) ? i - 1 : i; /* 0 = month 11, 1 = month 12, 2 = month 1 */
    out->month = (seq + 10) % 12 + 1;
    out->leap = (s->leap && i == s->leap) ? 1 : 0;
    out->year = seq < 2 ? s->year - 1 : s->year;
    out->day = 1;
}

static int year_in_range(int year)
{
    return year >= CAL_MIN_YEAR && year <= CAL_MAX_YEAR;
}

int cal_solar_to_lunar(long jdn, CalLunar *out)
{
    /* Reject far-away days before any arithmetic on jdn. */
    if (out == NULL || jdn < cal_jdn(CAL_MIN_YEAR - 1, 1, 1) || jdn >= cal_jdn(CAL_MAX_YEAR + 2, 1, 1))
        return -1;
    int y = 0;
    cal_ymd(jdn, &y, NULL, NULL);
    int sui_year = jdn >= new_moon_day(month11_lunation(y)) ? y + 1 : y;
    CalSui s;
    if (sui_build(sui_year, &s) != 0 || jdn < s.start[0] || jdn >= s.start[s.count])
        return -1;
    int i = s.count - 1;
    while (i > 0 && s.start[i] > jdn)
        i--;
    CalLunar l;
    sui_label(&s, i, &l);
    l.day = (int)(jdn - s.start[i]) + 1;
    if (!year_in_range(l.year))
        return -1;
    *out = l;
    return 0;
}

/* Finds the sui and month index of a lunar month; -1 when it does not exist. */
static int find_month(int year, int month, int leap, CalSui *s)
{
    if (!year_in_range(year) || month < 1 || month > 12 || (leap != 0 && leap != 1))
        return -1;
    if (sui_build(month >= 11 ? year + 1 : year, s) != 0)
        return -1;
    for (int i = 0; i < s->count; i++) {
        CalLunar l;
        sui_label(s, i, &l);
        if (l.year == year && l.month == month && l.leap == leap)
            return i;
    }
    return -1;
}

long cal_lunar_to_solar(const CalLunar *l)
{
    if (l == NULL)
        return -1;
    CalSui s;
    int i = find_month(l->year, l->month, l->leap, &s);
    if (i < 0 || l->day < 1 || l->day > (int)(s.start[i + 1] - s.start[i]))
        return -1;
    return s.start[i] + l->day - 1;
}

int cal_month_length(int year, int month, int leap)
{
    CalSui s;
    int i = find_month(year, month, leap, &s);
    return i < 0 ? 0 : (int)(s.start[i + 1] - s.start[i]);
}

int cal_leap_month(int year)
{
    if (!year_in_range(year))
        return -1;
    CalSui s;
    CalLunar l;
    /* Leap months 1..10 sit in the sui closed by this year's month 11 ... */
    if (sui_build(year, &s) == 0 && s.leap) {
        sui_label(&s, s.leap, &l);
        if (l.year == year)
            return l.month;
    }
    /* ... leap 11 or 12 in the next one. */
    if (sui_build(year + 1, &s) == 0 && s.leap) {
        sui_label(&s, s.leap, &l);
        if (l.year == year)
            return l.month;
    }
    return 0;
}
