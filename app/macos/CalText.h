// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import <Foundation/Foundation.h>

#include "cal_canchi.h"
#include "cal_holiday.h"
#include "cal_lunar.h"

NS_ASSUME_NONNULL_BEGIN

/// Menu bar status formats (the cal.statusFormat setting).
typedef NS_ENUM(NSInteger, CalStatusFormat) {
    CalStatusFormatBoth = 0,    // "Wed 30/9 · 20/8 L"
    CalStatusFormatLunar = 1,   // "20/8 L"
    CalStatusFormatSolar = 2,   // "Wed 30/9"
    CalStatusFormatIcon = 3,    // no text: the icon
};

/// Calendar names and texts built from the Localizable.strings of a given bundle.
@interface CalText : NSObject

- (instancetype)initWithBundle:(NSBundle *)bundle NS_DESIGNATED_INITIALIZER;
- (instancetype)init NS_UNAVAILABLE;

/// "Mậu Ngọ"; empty for an invalid index.
- (NSString *)canChi:(CalCanChi)c;
/// Name of solar term 0..23; empty for an invalid index.
- (NSString *)termName:(int)i;
/// Name of a holiday; empty for an invalid id.
- (NSString *)holidayName:(CalHolidayId)h;

/// Menu bar text of the civil day jdn in a CalStatusFormat, with hhmm (" 10:05") appended when
/// given. nil for CalStatusFormatIcon. A day outside the lunar range shows its solar date.
- (nullable NSString *)statusTextForJDN:(long)jdn format:(NSInteger)format time:(nullable NSString *)hhmm;

/// Popover header: "September 2026"; empty for an invalid month.
- (NSString *)monthTitleForYear:(NSInteger)year month:(NSInteger)month;
/// Lunar text of a grid cell: the day, or "day/month" on the first day of a month (with the
/// leap mark for a leap month).
- (NSString *)gridLunarLabel:(CalLunar)lunar;
/// Hoàng đạo hours of a cal_hoangdao_hours mask: "Tý (23–1), Sửu (1–3), …"; empty for 0.
- (NSString *)hoursText:(unsigned)mask;
/// Day detail: "Lunar: day 20, month 8, year 2026".
- (NSString *)lunarLine:(CalLunar)lunar;
/// Day detail: can chi of the day jdn, its lunar month and lunar year.
- (NSString *)canChiLineForJDN:(long)jdn lunar:(CalLunar)lunar;
/// Full solar date of jdn in the bundle's language ("Wednesday, September 30, 2026").
- (NSString *)longSolarDate:(long)jdn;

@end

NS_ASSUME_NONNULL_END
