// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
// Month grid model of the Cal popover (no UI): 6 weeks x 7 days, clamped to the lunar range.
#import <Foundation/Foundation.h>

#include "cal_holiday.h"
#include "cal_lunar.h"

NS_ASSUME_NONNULL_BEGIN

enum { CAL_GRID_CELLS = 42, CAL_GRID_MAX_HOLIDAYS = 4 };

typedef struct CalGridCell {
    long jdn;
    int day;           // solar day of the month
    int inMonth;       // 1: belongs to the displayed month
    int lunarValid;    // 0: outside the lunar range (lunar is zeroed)
    CalLunar lunar;
    int holidayCount;
    int dayOff;        // 1: one of its holidays is a day off
    CalHolidayId holidays[CAL_GRID_MAX_HOLIDAYS];
} CalGridCell;

/// Foundation's firstWeekday (1 = Sunday ... 7 = Saturday) as cal_grid_start's (0 = Sunday);
/// anything else is Sunday.
int CalGridFirstWeekday(NSInteger foundationFirstWeekday);

/// Moves (year, month) by delta months, normalizing the month and clamping the result to
/// January CAL_MIN_YEAR ... December CAL_MAX_YEAR (also for an out-of-range start).
void CalGridStep(int *year, int *month, int delta);

/// YES when moving (year, month) by delta months stays within the supported range.
BOOL CalGridCanStep(int year, int month, int delta);

/// The 42 cells of (year, month) with weeks starting on firstWeekday (0 = Sunday): one
/// cal_solar_to_lunar and one cal_holidays call per cell. year/month must be valid (CalGridStep).
void CalGridBuild(int year, int month, int firstWeekday, CalGridCell cells[_Nonnull CAL_GRID_CELLS]);

NS_ASSUME_NONNULL_END
