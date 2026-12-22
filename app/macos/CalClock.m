// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import "CalClock.h"

#include "cal_date.h"

NSDate *CalNextRefresh(NSDate *now, NSCalendar *calendar, BOOL minutes)
{
    if (minutes) {
        // Zone offsets are whole minutes, so the next minute is 60 s after this one began.
        NSDate *start = nil;
        if ([calendar rangeOfUnit:NSCalendarUnitMinute startDate:&start interval:NULL forDate:now] && start)
            return [start dateByAddingTimeInterval:60];
        return [now dateByAddingTimeInterval:60];
    }
    // Start of the next civil day: a DST day has 23 or 25 hours, and in a zone where midnight
    // is skipped startOfDayForDate: gives the first moment that exists.
    NSDate *today = [calendar startOfDayForDate:now];
    NSDate *tomorrow = [calendar dateByAddingUnit:NSCalendarUnitDay value:1 toDate:today options:0];
    NSDate *next = tomorrow ? [calendar startOfDayForDate:tomorrow] : nil;
    if (!next || [next compare:now] != NSOrderedDescending)
        next = [now dateByAddingTimeInterval:3600];   // never busy-loop on a calendar error
    return next;
}

static NSCalendar *Gregorian(NSCalendar *calendar)
{
    if ([calendar.calendarIdentifier isEqualToString:NSCalendarIdentifierGregorian])
        return calendar;
    NSCalendar *gregorian = [NSCalendar calendarWithIdentifier:NSCalendarIdentifierGregorian];
    gregorian.timeZone = calendar.timeZone;
    return gregorian;
}

NSDate *CalDateOfJDN(long jdn, NSCalendar *calendar)
{
    int y = 0, m = 0, d = 0;
    cal_ymd(jdn, &y, &m, &d);
    NSDateComponents *c = [[NSDateComponents alloc] init];
    c.year = y;
    c.month = m;
    c.day = d;
    c.hour = 12;   // clear of any DST gap at midnight
    return [Gregorian(calendar) dateFromComponents:c];
}

long CalLocalJDN(NSDate *date, NSCalendar *calendar)
{
    NSCalendar *gregorian = Gregorian(calendar);
    NSDateComponents *c = [gregorian componentsInTimeZone:gregorian.timeZone fromDate:date];
    long year = (long)c.year;
    if (c.era == 0)
        year = 1 - year;   // BC years (astronomical numbering); out of range for Cal anyway
    return cal_jdn((int)year, (int)c.month, (int)c.day);
}
