// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#pragma once
#include <string>

extern "C" {
#include "cal_canchi.h"
#include "cal_holiday.h"
#include "cal_lunar.h"
}

namespace tmt {

// Cal's texts and the solar <-> lunar converter. Labels come from the string table; numbers
// from cal-core; the '|'-separated lists are split by cal_text.c. No window code here.

// Entry `index` of a list string (IDS_CAL_WEEKDAYS, _MONTHS, _STEMS, _BRANCHES, _TERMS,
// _HOLIDAYS); empty when out of range.
std::wstring CalListItem(unsigned list_id, int index);
std::wstring CalWeekdayName(int weekday);   // 0 = Sunday
std::wstring CalCanChiName(CalCanChi c);    // "Giáp Tý"; empty for an invalid value
std::wstring CalTermName(int term);         // 0..23
std::wstring CalHolidayName(CalHolidayId id);
std::wstring CalHoursText(unsigned mask);   // "Tý (23–1), Sửu (1–3), ..."
std::wstring CalMonthTitle(int year, int month);
std::wstring CalLunarLine(const CalLunar &lunar);   // "Lunar: day 20, month 8, year 2026"
std::wstring CalCanChiLine(long jdn, const CalLunar &lunar);
// Compact lunar label of a grid cell: "20/8L" when the day is the 1st (or the leap marker),
// else the day number.
std::wstring CalGridLunarLabel(const CalLunar &lunar);

// Menu bar text of a day (cal.statusFormat 0..3, hhmm may be empty); empty for icon only.
std::wstring CalStatusText(long jdn, int format, const std::wstring &hhmm);
// Tooltip text: the solar and lunar date, then the lunar year's can chi.
std::wstring CalDescription(long jdn);

// The converter. Both directions clamp the year to CAL_MIN_YEAR..CAL_MAX_YEAR.
struct CalConversion {
    bool valid = false;
    long jdn = -1;          // the solar day (both directions)
    std::wstring text;      // result line, or IDS_CAL_CONVERT_NONE when !valid
};
CalConversion CalSolarToLunar(long jdn);
CalConversion CalLunarToSolar(CalLunar lunar);
// The solar date as "Wed, 30/9/2026".
std::wstring CalSolarLine(long jdn);

// Local civil day as a JDN, and the local time as "HH:MM".
long CalLocalJdn();
std::wstring CalLocalHhmm();
// Milliseconds until the next local midnight (the next minute when `with_time`), at least 1 s.
unsigned CalMsUntilRefresh(bool with_time);

} // namespace tmt
