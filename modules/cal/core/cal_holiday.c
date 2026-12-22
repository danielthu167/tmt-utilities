// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "cal_holiday.h"

#include "cal_date.h"
#include "cal_lunar.h"

typedef struct Entry {
    int month, day;
    CalHolidayId id;
    int day_off;
} Entry;

static const Entry k_solar[] = {
    {1, 1, CAL_HOL_NEW_YEAR, 1},   {2, 3, CAL_HOL_PARTY, 0},      {3, 8, CAL_HOL_WOMEN, 0},
    {4, 30, CAL_HOL_LIBERATION, 1}, {5, 1, CAL_HOL_LABOUR, 1},    {5, 19, CAL_HOL_HCM_BIRTH, 0},
    {6, 1, CAL_HOL_CHILDREN, 0},   {7, 27, CAL_HOL_MARTYRS, 0},   {9, 2, CAL_HOL_NATIONAL, 1},
    {10, 20, CAL_HOL_VN_WOMEN, 0}, {11, 20, CAL_HOL_TEACHERS, 0}, {12, 22, CAL_HOL_ARMY, 0},
    {12, 25, CAL_HOL_CHRISTMAS, 0},
};

/* Tet eve (last day of month 12) is handled separately: its day depends on the month length. */
static const Entry k_lunar[] = {
    {1, 1, CAL_HOL_TET, 1},        {1, 2, CAL_HOL_TET, 1},        {1, 3, CAL_HOL_TET, 1},
    {1, 15, CAL_HOL_LANTERN, 0},   {3, 3, CAL_HOL_COLD_FOOD, 0},  {3, 10, CAL_HOL_HUNG_KINGS, 1},
    {4, 15, CAL_HOL_BUDDHA, 0},    {5, 5, CAL_HOL_DOAN_NGO, 0},   {7, 15, CAL_HOL_VU_LAN, 0},
    {8, 15, CAL_HOL_MID_AUTUMN, 0}, {12, 23, CAL_HOL_KITCHEN_GODS, 0},
};

static size_t push(CalHoliday *out, size_t n, size_t max, CalHolidayId id, int day_off)
{
    if (n < max) {
        out[n].id = id;
        out[n].day_off = day_off;
    }
    return n + 1;
}

size_t cal_holidays(long jdn, CalHoliday *out, size_t max)
{
    CalLunar l;
    if (!out || max == 0 || cal_solar_to_lunar(jdn, &l) != 0)
        return 0;

    int m, d;
    cal_ymd(jdn, NULL, &m, &d);

    size_t n = 0;
    for (size_t i = 0; i < sizeof(k_solar) / sizeof(k_solar[0]); i++)
        if (k_solar[i].month == m && k_solar[i].day == d)
            n = push(out, n, max, k_solar[i].id, k_solar[i].day_off);

    if (!l.leap) {
        if (l.month == 12 && l.day == cal_month_length(l.year, 12, 0))
            n = push(out, n, max, CAL_HOL_TET_EVE, 1);
        for (size_t i = 0; i < sizeof(k_lunar) / sizeof(k_lunar[0]); i++)
            if (k_lunar[i].month == l.month && k_lunar[i].day == l.day)
                n = push(out, n, max, k_lunar[i].id, k_lunar[i].day_off);
    }
    return n < max ? n : max;
}
