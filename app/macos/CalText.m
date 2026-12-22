// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import "CalText.h"

#import "CalClock.h"

#include "cal_date.h"
#include "cal_lunar.h"

@implementation CalText {
    NSBundle *_bundle;
    NSDateFormatter *_dateFormatter;   // longSolarDate:, built on first use
}

- (instancetype)initWithBundle:(NSBundle *)bundle
{
    if ((self = [super init]))
        _bundle = bundle;
    return self;
}

- (NSString *)string:(NSString *)key
{
    return [_bundle localizedStringForKey:key value:nil table:nil];
}

- (NSString *)canChi:(CalCanChi)c
{
    if (c.stem < 0 || c.stem > 9 || c.branch < 0 || c.branch > 11)
        return @"";
    return [NSString stringWithFormat:@"%@ %@", [self string:[NSString stringWithFormat:@"cal.stem.%d", c.stem]],
                                                [self string:[NSString stringWithFormat:@"cal.branch.%d", c.branch]]];
}

- (NSString *)termName:(int)i
{
    if (i < 0 || i > 23)
        return @"";
    return [self string:[NSString stringWithFormat:@"cal.term.%d", i]];
}

- (NSString *)holidayName:(CalHolidayId)h
{
    if ((int)h < 0 || h >= CAL_HOL_COUNT)
        return @"";
    return [self string:[NSString stringWithFormat:@"cal.holiday.%d", (int)h]];
}

- (NSString *)statusTextForJDN:(long)jdn format:(NSInteger)format time:(NSString *)hhmm
{
    if (format == CalStatusFormatIcon)
        return nil;
    if (format < CalStatusFormatBoth || format > CalStatusFormatIcon)
        format = CalStatusFormatBoth;

    int y = 0, m = 0, d = 0;
    cal_ymd(jdn, &y, &m, &d);
    NSString *weekday = [self string:[NSString stringWithFormat:@"cal.weekday.%d", cal_weekday(jdn)]];
    NSString *solar = [NSString stringWithFormat:[self string:@"cal.status.solar"], weekday, (long)d, (long)m];

    NSString *lunar = nil;
    CalLunar l;
    if (cal_solar_to_lunar(jdn, &l) == 0)
        lunar = [NSString stringWithFormat:[self string:l.leap ? @"cal.status.leap" : @"cal.status.lunar"],
                                           (long)l.day, (long)l.month];

    NSString *text;
    if (format == CalStatusFormatSolar || !lunar)
        text = solar;
    else if (format == CalStatusFormatLunar)
        text = lunar;
    else
        text = [NSString stringWithFormat:@"%@ · %@", solar, lunar];
    if (hhmm.length)
        text = [NSString stringWithFormat:@"%@ %@", text, hhmm];
    return text;
}

- (NSString *)monthTitleForYear:(NSInteger)year month:(NSInteger)month
{
    if (month < 1 || month > 12)
        return @"";
    NSString *name = [self string:[NSString stringWithFormat:@"cal.month.%ld", (long)month]];
    return [NSString stringWithFormat:[self string:@"cal.month.title"], name, (long)year];
}

- (NSString *)gridLunarLabel:(CalLunar)lunar
{
    if (lunar.day != 1)
        return [NSString stringWithFormat:@"%d", lunar.day];
    if (lunar.leap)
        return [NSString stringWithFormat:[self string:@"cal.grid.leap"], (long)lunar.day, (long)lunar.month];
    return [NSString stringWithFormat:@"%d/%d", lunar.day, lunar.month];
}

- (NSString *)hoursText:(unsigned)mask
{
    NSMutableArray<NSString *> *hours = [NSMutableArray array];
    for (int b = 0; b < 12; b++) {
        if (!(mask & (1u << b)))
            continue;
        // Hour branch b runs from (2b - 1) to (2b + 1) o'clock: Tý is 23-1.
        [hours addObject:[NSString stringWithFormat:@"%@ (%d–%d)",
                                                    [self string:[NSString stringWithFormat:@"cal.branch.%d", b]],
                                                    (2 * b + 23) % 24, (2 * b + 1) % 24]];
    }
    return [hours componentsJoinedByString:@", "];
}

- (NSString *)lunarLine:(CalLunar)lunar
{
    NSString *month = lunar.leap
                          ? [NSString stringWithFormat:[self string:@"cal.detail.leapMonth"], (long)lunar.month]
                          : [NSString stringWithFormat:@"%d", lunar.month];
    return [NSString stringWithFormat:[self string:@"cal.detail.lunar"], (long)lunar.day, month,
                                      [NSString stringWithFormat:@"%d", lunar.year]];
}

- (NSString *)canChiLineForJDN:(long)jdn lunar:(CalLunar)lunar
{
    return [NSString stringWithFormat:[self string:@"cal.detail.canchi"], [self canChi:cal_canchi_day(jdn)],
                                      [self canChi:cal_canchi_month(lunar.year, lunar.month)],
                                      [self canChi:cal_canchi_year(lunar.year)]];
}

- (NSString *)longSolarDate:(long)jdn
{
    if (!_dateFormatter) {
        // One fixed zone for building and formatting: a time zone change cannot shift the day.
        NSCalendar *calendar = [NSCalendar calendarWithIdentifier:NSCalendarIdentifierGregorian];
        calendar.timeZone = [NSTimeZone timeZoneForSecondsFromGMT:0];
        _dateFormatter = [[NSDateFormatter alloc] init];
        _dateFormatter.calendar = calendar;
        _dateFormatter.timeZone = calendar.timeZone;
        // The app's language, not only the system region: the rest of the popover follows it.
        NSString *language = _bundle.preferredLocalizations.firstObject;
        if (language.length)
            _dateFormatter.locale = [NSLocale localeWithLocaleIdentifier:language];
        _dateFormatter.dateStyle = NSDateFormatterFullStyle;
        _dateFormatter.timeStyle = NSDateFormatterNoStyle;
    }
    NSDate *date = CalDateOfJDN(jdn, _dateFormatter.calendar);
    return date ? [_dateFormatter stringFromDate:date] : @"";
}

@end
