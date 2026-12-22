// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import "CalGrid.h"

#include "cal_date.h"

/// Months since January of year 0; the supported range is [kFirstMonth, kLastMonth].
static const long kFirstMonth = (long)CAL_MIN_YEAR * 12;
static const long kLastMonth = (long)CAL_MAX_YEAR * 12 + 11;

int CalGridFirstWeekday(NSInteger foundationFirstWeekday)
{
    return foundationFirstWeekday >= 1 && foundationFirstWeekday <= 7 ? (int)foundationFirstWeekday - 1 : 0;
}

static long MonthIndex(int year, int month)
{
    return (long)year * 12 + (month - 1);
}

void CalGridStep(int *year, int *month, int delta)
{
    long index = MonthIndex(*year, *month) + delta;
    if (index < kFirstMonth)
        index = kFirstMonth;
    if (index > kLastMonth)
        index = kLastMonth;
    *year = (int)(index / 12);
    *month = (int)(index % 12) + 1;
}

BOOL CalGridCanStep(int year, int month, int delta)
{
    long index = MonthIndex(year, month) + delta;
    return index >= kFirstMonth && index <= kLastMonth;
}

void CalGridBuild(int year, int month, int firstWeekday, CalGridCell cells[CAL_GRID_CELLS])
{
    long start = cal_grid_start(year, month, firstWeekday);
    for (int i = 0; i < CAL_GRID_CELLS; i++) {
        CalGridCell *cell = &cells[i];
        memset(cell, 0, sizeof *cell);
        cell->jdn = start + i;
        int y = 0, m = 0, d = 0;
        cal_ymd(cell->jdn, &y, &m, &d);
        cell->day = d;
        cell->inMonth = y == year && m == month;
        cell->lunarValid = cal_solar_to_lunar(cell->jdn, &cell->lunar) == 0;
        if (!cell->lunarValid)
            memset(&cell->lunar, 0, sizeof cell->lunar);

        CalHoliday holidays[CAL_GRID_MAX_HOLIDAYS];
        size_t n = cal_holidays(cell->jdn, holidays, CAL_GRID_MAX_HOLIDAYS);
        cell->holidayCount = (int)n;
        for (size_t h = 0; h < n; h++) {
            cell->holidays[h] = holidays[h].id;
            if (holidays[h].day_off)
                cell->dayOff = 1;
        }
    }
}
