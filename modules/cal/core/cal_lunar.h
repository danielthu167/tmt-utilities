// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/* Solar <-> Vietnamese lunar date conversion (the Vietnamese method). A lunar month starts on the
 * UTC+7 civil day of its new moon; month 11 holds the December solstice; a year with 13 months
 * repeats (as the leap month) the first month after month 11 that holds no principal term (a
 * multiple of 30 degrees of the sun's true longitude). Dates are JDNs (cal_date.h). Every call
 * works on its own stack data: no global state, safe from any thread. */
#ifndef TMT_CAL_LUNAR_H
#define TMT_CAL_LUNAR_H

#ifdef __cplusplus
extern "C" {
#endif

/* Supported lunar years (inclusive). */
#define CAL_MIN_YEAR 1900
#define CAL_MAX_YEAR 2100

typedef struct CalLunar {
    int year;  /* lunar year, named by the solar year its month 1 falls in */
    int month; /* 1..12 */
    int day;   /* 1..30 */
    int leap;  /* 1 for the leap (repeated) month, else 0 */
} CalLunar;

/* Lunar date of the civil day jdn. 0 on success; -1 when out is NULL or the lunar year is
 * outside CAL_MIN_YEAR..CAL_MAX_YEAR. */
int cal_solar_to_lunar(long jdn, CalLunar *out);

/* JDN of a lunar date; -1 when l is NULL, the year is out of range, the month is not 1..12, the
 * leap month does not exist that year, or the day is past the month's length. */
long cal_lunar_to_solar(const CalLunar *l);

/* Leap month of a lunar year: 1..12, 0 when the year has none, -1 when out of range. */
int cal_leap_month(int year);

/* 29 or 30; 0 when that month (or leap month) does not exist or the year is out of range. */
int cal_month_length(int year, int month, int leap);

#ifdef __cplusplus
}
#endif

#endif
