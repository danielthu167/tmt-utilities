// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/* Vietnamese public holidays and festivals from a fixed offline table (no per-year decrees, no
 * bridge days). Ids only: names belong to the UI. Lunar entries use the regular (non-leap)
 * months; Tet eve (giao thua) is the last day of lunar month 12. */
#ifndef TMT_CAL_HOLIDAY_H
#define TMT_CAL_HOLIDAY_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum CalHolidayId {
    CAL_HOL_NEW_YEAR,      /* 1/1 */
    CAL_HOL_PARTY,         /* 3/2 */
    CAL_HOL_WOMEN,         /* 8/3 */
    CAL_HOL_LIBERATION,    /* 30/4 */
    CAL_HOL_LABOUR,        /* 1/5 */
    CAL_HOL_HCM_BIRTH,     /* 19/5 */
    CAL_HOL_CHILDREN,      /* 1/6 */
    CAL_HOL_MARTYRS,       /* 27/7 */
    CAL_HOL_NATIONAL,      /* 2/9 */
    CAL_HOL_VN_WOMEN,      /* 20/10 */
    CAL_HOL_TEACHERS,      /* 20/11 */
    CAL_HOL_ARMY,          /* 22/12 */
    CAL_HOL_CHRISTMAS,     /* 25/12 */
    CAL_HOL_TET_EVE,       /* last day of lunar month 12 */
    CAL_HOL_TET,           /* lunar 1-3/1 */
    CAL_HOL_LANTERN,       /* lunar 15/1 */
    CAL_HOL_COLD_FOOD,     /* lunar 3/3 */
    CAL_HOL_HUNG_KINGS,    /* lunar 10/3 */
    CAL_HOL_BUDDHA,        /* lunar 15/4 */
    CAL_HOL_DOAN_NGO,      /* lunar 5/5 */
    CAL_HOL_VU_LAN,        /* lunar 15/7 */
    CAL_HOL_MID_AUTUMN,    /* lunar 15/8 */
    CAL_HOL_KITCHEN_GODS,  /* lunar 23/12 */
    CAL_HOL_COUNT
} CalHolidayId;

typedef struct CalHoliday {
    CalHolidayId id;
    int day_off; /* 1 = public day off (shown red), 0 = observance only */
} CalHoliday;

/* Holidays of the civil day jdn, solar ones first, then lunar ones, each in table order. Writes
 * at most `max` entries to `out` and returns the number written. 0 when out is NULL, max is 0, or
 * jdn is outside the supported lunar years (cal_lunar.h). */
size_t cal_holidays(long jdn, CalHoliday *out, size_t max);

#ifdef __cplusplus
}
#endif

#endif
