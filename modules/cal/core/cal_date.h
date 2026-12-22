// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/* Gregorian civil dates as Julian Day Numbers (JDN): a JDN names a whole civil day, so day
 * arithmetic is plain integer arithmetic. Proleptic Gregorian; valid for every year >= 1. */
#ifndef TMT_CAL_DATE_H
#define TMT_CAL_DATE_H

#ifdef __cplusplus
extern "C" {
#endif

/* Largest JDN the cal modules accept (about year 1000000); larger or negative values are invalid. */
#define CAL_JDN_MAX 367000000L

/* JDN of the Gregorian date y-m-d (2000-01-01 = 2451545). d may fall outside the month (day 0 =
 * the last day of the previous month). -1 unless y is -4700..1000000, m is 1..12 and
 * |d| <= 100000000; this keeps the math overflow-free even where long is 32 bits. */
long cal_jdn(int y, int m, int d);

/* Gregorian date of a JDN; any output pointer may be NULL. A jdn outside 0..CAL_JDN_MAX writes
 * 0/0/0. */
void cal_ymd(long jdn, int *y, int *m, int *d);

/* Day of the week of a JDN: 0 = Sunday .. 6 = Saturday. */
int cal_weekday(long jdn);

/* 28..31, or 0 when m is not 1..12. */
int cal_days_in_month(int y, int m);

/* JDN of the first cell of a 6x7 month grid for y-m: the last day on or before the 1st whose
 * weekday is first_weekday (0 = Sunday .. 6 = Saturday; other values are taken modulo 7);
 * -1 when cal_jdn(y, m, 1) is. */
long cal_grid_start(int y, int m, int first_weekday);

#ifdef __cplusplus
}
#endif

#endif
