// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import <Foundation/Foundation.h>

NS_ASSUME_NONNULL_BEGIN

/// When the menu bar text must be computed again: the next local midnight in calendar's time
/// zone, or the start of the next minute when minutes is YES. Always later than now.
NSDate *CalNextRefresh(NSDate *now, NSCalendar *calendar, BOOL minutes);

/// Julian day number of the civil (Gregorian) day holding date in calendar's time zone.
long CalLocalJDN(NSDate *date, NSCalendar *calendar);

/// Noon of the civil (Gregorian) day jdn in calendar's time zone; CalLocalJDN gives jdn back.
/// nil only if the calendar cannot build the date.
NSDate *_Nullable CalDateOfJDN(long jdn, NSCalendar *calendar);

NS_ASSUME_NONNULL_END
