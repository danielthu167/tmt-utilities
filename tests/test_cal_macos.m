// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
// Cal app-layer clock and text helpers (no UI).
#import <Foundation/Foundation.h>

#import "CalClock.h"
#import "CalGrid.h"
#import "CalText.h"

#include "cal_date.h"
#include "test_util.h"

static NSCalendar *CalendarIn(NSString *zone)
{
    NSCalendar *calendar = [NSCalendar calendarWithIdentifier:NSCalendarIdentifierGregorian];
    calendar.timeZone = [NSTimeZone timeZoneWithName:zone];
    return calendar;
}

static NSDate *DateIn(NSCalendar *calendar, NSInteger y, NSInteger m, NSInteger d,
                      NSInteger hour, NSInteger minute, NSInteger second)
{
    NSDateComponents *c = [[NSDateComponents alloc] init];
    c.year = y;
    c.month = m;
    c.day = d;
    c.hour = hour;
    c.minute = minute;
    c.second = second;
    return [calendar dateFromComponents:c];
}

#define CHECK_NS(actual, expected) do { \
    NSString *a_ = (actual); \
    CHECK_STR(a_ ? a_.UTF8String : "(nil)", (expected)); \
} while (0)

static void TestNextRefresh(void)
{
    NSCalendar *vn = CalendarIn(@"Asia/Ho_Chi_Minh");
    NSDate *late = DateIn(vn, 2026, 9, 30, 23, 59, 30);
    NSDate *midnight = DateIn(vn, 2026, 10, 1, 0, 0, 0);
    CHECK([CalNextRefresh(late, vn, NO) isEqualToDate:midnight]);
    CHECK([CalNextRefresh(late, vn, YES) isEqualToDate:midnight]);
    CHECK([CalNextRefresh(DateIn(vn, 2026, 9, 30, 10, 15, 10), vn, YES)
              isEqualToDate:DateIn(vn, 2026, 9, 30, 10, 16, 0)]);
    // Exactly on a boundary: the next one, never now.
    CHECK([CalNextRefresh(midnight, vn, NO) isEqualToDate:DateIn(vn, 2026, 10, 2, 0, 0, 0)]);
    CHECK([CalNextRefresh(midnight, vn, YES) isEqualToDate:DateIn(vn, 2026, 10, 1, 0, 1, 0)]);

    // New York springs forward on 2026-03-08: that day has 23 hours.
    NSCalendar *ny = CalendarIn(@"America/New_York");
    NSDate *noon = DateIn(ny, 2026, 3, 8, 12, 0, 0);
    NSDate *next = CalNextRefresh(noon, ny, NO);
    CHECK([next isEqualToDate:DateIn(ny, 2026, 3, 9, 0, 0, 0)]);
    CHECK([next timeIntervalSinceDate:DateIn(ny, 2026, 3, 8, 0, 0, 0)] == 23 * 3600);
}

static void TestLocalJDN(void)
{
    NSDate *instant = DateIn(CalendarIn(@"UTC"), 2026, 9, 30, 17, 30, 0);
    CHECK(CalLocalJDN(instant, CalendarIn(@"Asia/Ho_Chi_Minh")) == cal_jdn(2026, 10, 1));
    CHECK(CalLocalJDN(instant, CalendarIn(@"America/New_York")) == cal_jdn(2026, 9, 30));
    // A non-Gregorian calendar still gives the Gregorian civil day.
    NSCalendar *buddhist = [NSCalendar calendarWithIdentifier:NSCalendarIdentifierBuddhist];
    buddhist.timeZone = [NSTimeZone timeZoneWithName:@"Asia/Ho_Chi_Minh"];
    CHECK(CalLocalJDN(instant, buddhist) == cal_jdn(2026, 10, 1));
}

static void TestDateOfJDN(void)
{
    NSArray<NSString *> *zones = @[ @"UTC", @"Asia/Ho_Chi_Minh", @"America/New_York", @"Pacific/Kiritimati",
                                    @"Pacific/Pago_Pago" ];
    long days[] = {cal_jdn(1900, 1, 31), cal_jdn(2026, 3, 8), cal_jdn(2026, 11, 1), cal_jdn(2026, 9, 30),
                   cal_jdn(2100, 12, 31)};
    for (NSString *zone in zones) {
        NSCalendar *calendar = CalendarIn(zone);
        for (size_t i = 0; i < sizeof days / sizeof days[0]; i++) {
            NSDate *date = CalDateOfJDN(days[i], calendar);
            CHECK(date != nil);
            CHECK(CalLocalJDN(date, calendar) == days[i]);
            // Noon: a whole-day time zone change around it keeps the day.
            CHECK([calendar component:NSCalendarUnitHour fromDate:date] == 12);
        }
    }
}

static CalCanChi CanChi(int stem, int branch)
{
    CalCanChi c = {stem, branch};
    return c;
}

static CalText *TextFor(NSString *lang)
{
    NSString *path = [@CAL_TEST_RES stringByAppendingPathComponent:[lang stringByAppendingString:@".lproj"]];
    NSBundle *bundle = [NSBundle bundleWithPath:path];
    CHECK(bundle != nil);
    return [[CalText alloc] initWithBundle:bundle];
}

static void TestText(void)
{
    long day = cal_jdn(2026, 9, 30);
    CalText *en = TextFor(@"en");
    CHECK_NS([en statusTextForJDN:day format:CalStatusFormatBoth time:nil], "Wed 30/9 · 20/8 L");
    CHECK_NS([en statusTextForJDN:day format:CalStatusFormatLunar time:nil], "20/8 L");
    CHECK_NS([en statusTextForJDN:day format:CalStatusFormatSolar time:nil], "Wed 30/9");
    CHECK([en statusTextForJDN:day format:CalStatusFormatIcon time:nil] == nil);
    CHECK([en statusTextForJDN:day format:CalStatusFormatIcon time:@"10:05"] == nil);
    CHECK_NS([en statusTextForJDN:day format:CalStatusFormatBoth time:@"10:05"], "Wed 30/9 · 20/8 L 10:05");
    CHECK_NS([en statusTextForJDN:day format:CalStatusFormatSolar time:@"10:05"], "Wed 30/9 10:05");
    CHECK_NS([en statusTextForJDN:cal_jdn(2023, 3, 22) format:CalStatusFormatLunar time:nil], "1/2 L (leap)");
    CHECK_NS([en canChi:CanChi(4, 6)], "Mậu Ngọ");
    CHECK_NS([en canChi:CanChi(-1, -1)], "");
    CHECK_NS([en termName:-1], "");
    CHECK_NS([en holidayName:CAL_HOL_COUNT], "");

    CalText *vi = TextFor(@"vi");
    CHECK_NS([vi statusTextForJDN:day format:CalStatusFormatBoth time:nil], "T4 30/9 · 20/8 ÂL");
    CHECK_NS([vi statusTextForJDN:cal_jdn(2023, 3, 22) format:CalStatusFormatLunar time:nil],
             "1/2 ÂL nhuận");
    CHECK_NS([vi canChi:CanChi(4, 6)], "Mậu Ngọ");
}

static void TestGridNavigation(void)
{
    // Foundation's firstWeekday (1 = Sunday) to cal_grid_start's (0 = Sunday).
    CHECK(CalGridFirstWeekday(1) == 0);
    CHECK(CalGridFirstWeekday(2) == 1);
    CHECK(CalGridFirstWeekday(7) == 6);
    CHECK(CalGridFirstWeekday(0) == 0);
    CHECK(CalGridFirstWeekday(8) == 0);

    int y = 2026, m = 1;
    CalGridStep(&y, &m, -1);
    CHECK(y == 2025 && m == 12);
    CalGridStep(&y, &m, 1);
    CHECK(y == 2026 && m == 1);
    y = 2026, m = 12;
    CalGridStep(&y, &m, 1);
    CHECK(y == 2027 && m == 1);
    CalGridStep(&y, &m, -12);
    CHECK(y == 2026 && m == 1);
    // Clamped to the supported years.
    y = 1900, m = 5;
    CalGridStep(&y, &m, -12);
    CHECK(y == 1900 && m == 1);
    y = 2100, m = 5;
    CalGridStep(&y, &m, 12);
    CHECK(y == 2100 && m == 12);
    y = 3000, m = 0;
    CalGridStep(&y, &m, 0);
    CHECK(y == 2100 && m == 12);

    CHECK(!CalGridCanStep(1900, 1, -1));
    CHECK(CalGridCanStep(1900, 1, 1));
    CHECK(!CalGridCanStep(1900, 12, -12));
    CHECK(CalGridCanStep(1901, 1, -12));
    CHECK(!CalGridCanStep(2100, 12, 1));
    CHECK(!CalGridCanStep(2100, 1, 12));
    CHECK(CalGridCanStep(2100, 11, 1));
}

static void TestGridBuild(void)
{
    CalGridCell cells[CAL_GRID_CELLS];
    CalGridBuild(2026, 9, 1, cells);   // weeks start on Monday
    CHECK(cells[0].jdn == cal_jdn(2026, 8, 31));
    CHECK(!cells[0].inMonth && cells[0].day == 31);
    CHECK(cells[1].jdn == cal_jdn(2026, 9, 1) && cells[1].inMonth && cells[1].day == 1);
    for (int i = 1; i < CAL_GRID_CELLS; i++)
        CHECK(cells[i].jdn == cells[i - 1].jdn + 1);
    // 2/9: National Day, a day off.
    CHECK(cells[2].holidayCount == 1 && cells[2].holidays[0] == CAL_HOL_NATIONAL && cells[2].dayOff);
    // 25/9 = lunar 15/8: Mid-Autumn, not a day off.
    CHECK(cells[25].lunarValid && cells[25].lunar.day == 15 && cells[25].lunar.month == 8);
    CHECK(cells[25].holidayCount == 1 && cells[25].holidays[0] == CAL_HOL_MID_AUTUMN && !cells[25].dayOff);
    CHECK(cells[30].lunar.day == 20 && cells[30].lunar.month == 8 && cells[30].inMonth);
    CHECK(cells[31].jdn == cal_jdn(2026, 10, 1) && !cells[31].inMonth);
    CHECK(cells[3].holidayCount == 0 && !cells[3].dayOff);

    // Sunday-first grid of the last supported month still has lunar days.
    CalGridBuild(2100, 12, 0, cells);
    CHECK(cells[CAL_GRID_CELLS - 1].lunarValid);
}

static CalLunar Lunar(int year, int month, int day, int leap)
{
    CalLunar l = {year, month, day, leap};
    return l;
}

static void TestPopoverText(void)
{
    CalText *en = TextFor(@"en");
    CalText *vi = TextFor(@"vi");
    CHECK_NS([en monthTitleForYear:2026 month:9], "September 2026");
    CHECK_NS([vi monthTitleForYear:2026 month:9], "Tháng 9, 2026");
    CHECK_NS([en monthTitleForYear:2026 month:13], "");
    // Same civil day whatever the system time zone (built and formatted in one fixed zone).
    NSString *longDate = [en longSolarDate:cal_jdn(2026, 9, 30)];
    CHECK([longDate containsString:@"30"] && [longDate containsString:@"2026"]);
    CHECK([[en longSolarDate:cal_jdn(1900, 1, 1)] containsString:@"1900"]);

    CHECK_NS([en gridLunarLabel:Lunar(2026, 8, 20, 0)], "20");
    CHECK_NS([en gridLunarLabel:Lunar(2026, 8, 1, 0)], "1/8");
    CHECK_NS([en gridLunarLabel:Lunar(2023, 2, 1, 1)], "1/2L");
    CHECK_NS([vi gridLunarLabel:Lunar(2023, 2, 1, 1)], "1/2N");
    CHECK_NS([vi gridLunarLabel:Lunar(2023, 2, 2, 1)], "2");

    // A Tý day: Tý, Sửu, Mão, Ngọ, Thân, Dậu.
    CHECK_NS([en hoursText:0x34B], "Tý (23–1), Sửu (1–3), Mão (5–7), Ngọ (11–13), Thân (15–17), Dậu (17–19)");
    CHECK_NS([en hoursText:1u << 11], "Hợi (21–23)");
    CHECK_NS([en hoursText:0], "");

    CHECK_NS([en lunarLine:Lunar(2026, 8, 20, 0)], "Lunar: day 20, month 8, year 2026");
    CHECK_NS([en lunarLine:Lunar(2023, 2, 1, 1)], "Lunar: day 1, month 2 (leap), year 2023");
    CHECK_NS([vi lunarLine:Lunar(2023, 2, 1, 1)], "Âm lịch: ngày 1 tháng 2 nhuận năm 2023");

    long day = cal_jdn(2026, 9, 30);
    CalLunar l = Lunar(2026, 8, 20, 0);
    NSString *expected = [NSString stringWithFormat:@"Day %@ · Month %@ · Year %@",
                                                    [en canChi:cal_canchi_day(day)],
                                                    [en canChi:cal_canchi_month(2026, 8)],
                                                    [en canChi:cal_canchi_year(2026)]];
    CHECK_NS([en canChiLineForJDN:day lunar:l], expected.UTF8String);
    CHECK([[en canChiLineForJDN:day lunar:l] hasSuffix:@"Year Bính Ngọ"]);
    CHECK([[vi canChiLineForJDN:day lunar:l] hasPrefix:@"Ngày "]);

    // Every holiday and term has a name in both languages.
    for (int i = 0; i < CAL_HOL_COUNT; i++) {
        CHECK(![[en holidayName:(CalHolidayId)i] hasPrefix:@"cal."]);
        CHECK(![[vi holidayName:(CalHolidayId)i] hasPrefix:@"cal."]);
    }
    for (int i = 0; i < 24; i++) {
        CHECK(![[en termName:i] hasPrefix:@"cal."]);
        CHECK(![[vi termName:i] hasPrefix:@"cal."]);
    }
    CHECK_NS([en termName:0], "Spring Equinox");
    CHECK_NS([vi termName:23], "Kinh trập");
    CHECK_NS([vi holidayName:CAL_HOL_TET], "Tết Nguyên đán");
    CHECK_NS([vi holidayName:CAL_HOL_KITCHEN_GODS], "Ông Công Ông Táo");
}

int main(void)
{
    @autoreleasepool {
        TestNextRefresh();
        TestLocalJDN();
        TestDateOfJDN();
        TestText();
        TestGridNavigation();
        TestGridBuild();
        TestPopoverText();
    }
    return TEST_RESULT();
}
