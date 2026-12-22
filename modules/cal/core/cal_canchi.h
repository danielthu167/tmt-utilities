// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/* Sexagenary cycle (can chi) of days, months and years, and the auspicious (hoang dao) hours of a
 * day. Indices only: stem 0..9 = Giap, At, Binh, Dinh, Mau, Ky, Canh, Tan, Nham, Quy; branch
 * 0..11 = Ty, Suu, Dan, Mao, Thin, Ti, Ngo, Mui, Than, Dau, Tuat, Hoi. Names belong to the UI. */
#ifndef TMT_CAL_CANCHI_H
#define TMT_CAL_CANCHI_H

#ifdef __cplusplus
extern "C" {
#endif

typedef struct CalCanChi {
    int stem;   /* 0..9, -1 for invalid input */
    int branch; /* 0..11, -1 for invalid input */
} CalCanChi;

/* Can chi of the civil day jdn; {-1, -1} when jdn is outside 0..CAL_JDN_MAX. */
CalCanChi cal_canchi_day(long jdn);

/* Can chi of lunar month `month` (1..12) of lunar year `year`; a leap month shares the name of
 * the month it repeats. {-1, -1} when month is not 1..12 or |year| > 1000000. */
CalCanChi cal_canchi_month(int year, int month);

/* Can chi of a lunar year; {-1, -1} when |year| > 1000000. */
CalCanChi cal_canchi_year(int year);

/* Hoang dao hours of a day as a 12-bit mask: bit b set = the hour of branch b is auspicious
 * (always 6 bits). 0 when jdn is outside 0..CAL_JDN_MAX. */
unsigned cal_hoangdao_hours(long jdn);

/* Hour branch of a clock hour 0..23 (23 and 0 -> 0 = Ty, 1 and 2 -> 1, ..., 21 and 22 -> 11);
 * -1 for any other value. */
int cal_hour_branch(int hour);

#ifdef __cplusplus
}
#endif

#endif
