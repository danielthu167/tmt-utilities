// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "CalConverter.h"

#include <windows.h>

#include <cstdio>

#include "Strings.h"
#include "resource.h"

extern "C" {
#include "cal_date.h"
#include "cal_text.h"
}

namespace tmt {
namespace {

// Fills a table string (%N$d / %N$ls) with ints and wide strings.
std::wstring Format(unsigned id, const int *ints, size_t n_ints, const std::wstring *strs, size_t n_strs)
{
    std::string tmpl = WideToUtf8(LoadStr(id));
    std::string utf8[4];
    const char *ptrs[4] = {};
    if (n_strs > 4)
        n_strs = 4;
    for (size_t i = 0; i < n_strs; i++) {
        utf8[i] = WideToUtf8(strs[i]);
        ptrs[i] = utf8[i].c_str();
    }
    char out[CAL_TEXT_MAX * 4];
    cal_text_format(out, sizeof(out), tmpl.c_str(), ints, n_ints, ptrs, n_strs);
    return Utf8ToWide(out);
}

std::wstring Num(int n)
{
    return std::to_wstring(n);
}

} // namespace

std::wstring CalListItem(unsigned list_id, int index)
{
    char item[CAL_TEXT_MAX];
    if (cal_text_list_item(WideToUtf8(LoadStr(list_id)).c_str(), index, item, sizeof(item)) < 0)
        return std::wstring();
    return Utf8ToWide(item);
}

std::wstring CalWeekdayName(int weekday)
{
    return CalListItem(IDS_CAL_WEEKDAYS, weekday);
}

std::wstring CalCanChiName(CalCanChi c)
{
    if (c.stem < 0 || c.stem > 9 || c.branch < 0 || c.branch > 11)
        return std::wstring();
    return CalListItem(IDS_CAL_STEMS, c.stem) + L" " + CalListItem(IDS_CAL_BRANCHES, c.branch);
}

std::wstring CalTermName(int term)
{
    return term < 0 || term > 23 ? std::wstring() : CalListItem(IDS_CAL_TERMS, term);
}

std::wstring CalHolidayName(CalHolidayId id)
{
    return static_cast<int>(id) < 0 || id >= CAL_HOL_COUNT ? std::wstring()
                                                           : CalListItem(IDS_CAL_HOLIDAYS, static_cast<int>(id));
}

std::wstring CalHoursText(unsigned mask)
{
    std::wstring text;
    for (int b = 0; b < 12; b++) {
        if (!(mask & (1u << b)))
            continue;
        // Hour branch b runs from (2b - 1) to (2b + 1) o'clock: Tý is 23-1.
        if (!text.empty())
            text += L", ";
        text += CalListItem(IDS_CAL_BRANCHES, b) + L" (" + Num((2 * b + 23) % 24) + L"–" +
                Num((2 * b + 1) % 24) + L")";
    }
    return text;
}

std::wstring CalMonthTitle(int year, int month)
{
    if (month < 1 || month > 12)
        return std::wstring();
    std::wstring name = CalListItem(IDS_CAL_MONTHS, month - 1);
    int ints[2] = {0, year};
    return Format(IDS_CAL_MONTH_TITLE, ints, 2, &name, 1);
}

std::wstring CalLunarLine(const CalLunar &lunar)
{
    std::wstring month = Num(lunar.month);
    if (lunar.leap) {
        std::wstring tmpl = LoadStr(IDS_CAL_DETAIL_LEAP_MONTH);   // "%d (leap)"
        size_t at = tmpl.find(L"%d");
        if (at != std::wstring::npos)
            tmpl.replace(at, 2, month);
        month = tmpl;
    }
    int ints[3] = {lunar.day, 0, 0};
    std::wstring strs[3] = {std::wstring(), month, Num(lunar.year)};
    return Format(IDS_CAL_DETAIL_LUNAR, ints, 3, strs, 3);
}

std::wstring CalCanChiLine(long jdn, const CalLunar &lunar)
{
    std::wstring strs[3] = {CalCanChiName(cal_canchi_day(jdn)),
                            CalCanChiName(cal_canchi_month(lunar.year, lunar.month)),
                            CalCanChiName(cal_canchi_year(lunar.year))};
    return Format(IDS_CAL_DETAIL_CANCHI, nullptr, 0, strs, 3);
}

std::wstring CalGridLunarLabel(const CalLunar &lunar)
{
    if (lunar.day != 1)
        return Num(lunar.day);
    int ints[2] = {lunar.day, lunar.month};
    return lunar.leap ? Format(IDS_CAL_GRID_LEAP, ints, 2, nullptr, 0) : Num(lunar.day) + L"/" + Num(lunar.month);
}

std::wstring CalStatusText(long jdn, int format, const std::wstring &hhmm)
{
    if (format == CAL_STATUS_ICON)
        return std::wstring();
    int y = 0, m = 0, d = 0;
    cal_ymd(jdn, &y, &m, &d);
    std::string solar_tmpl = WideToUtf8(LoadStr(IDS_CAL_STATUS_SOLAR));
    std::string weekday = WideToUtf8(CalWeekdayName(cal_weekday(jdn)));
    CalLunar lunar;
    bool have_lunar = cal_solar_to_lunar(jdn, &lunar) == 0;
    std::string lunar_tmpl = WideToUtf8(LoadStr(lunar.leap ? IDS_CAL_STATUS_LEAP : IDS_CAL_STATUS_LUNAR));
    std::string time = WideToUtf8(hhmm);
    char out[CAL_TEXT_MAX * 3];
    cal_text_status(out, sizeof(out), format, solar_tmpl.c_str(), weekday.c_str(), d, m,
                    have_lunar ? lunar_tmpl.c_str() : nullptr, have_lunar ? lunar.day : 0,
                    have_lunar ? lunar.month : 0, time.c_str());
    return Utf8ToWide(out);
}

std::wstring CalDescription(long jdn)
{
    std::wstring date = CalStatusText(jdn, CAL_STATUS_BOTH, std::wstring());
    CalLunar lunar;
    if (cal_solar_to_lunar(jdn, &lunar) != 0)
        return date;
    return date + L" · " + CalCanChiName(cal_canchi_year(lunar.year));
}

std::wstring CalSolarLine(long jdn)
{
    int y = 0, m = 0, d = 0;
    cal_ymd(jdn, &y, &m, &d);
    return CalWeekdayName(cal_weekday(jdn)) + L", " + Num(d) + L"/" + Num(m) + L"/" + Num(y);
}

CalConversion CalSolarToLunar(long jdn)
{
    CalConversion r;
    long first = cal_jdn(CAL_MIN_YEAR, 1, 31), last = cal_jdn(CAL_MAX_YEAR, 12, 31);
    r.jdn = jdn < first ? first : jdn > last ? last : jdn;
    CalLunar lunar;
    if (cal_solar_to_lunar(r.jdn, &lunar) != 0) {
        r.text = LoadStr(IDS_CAL_CONVERT_NONE);
        return r;
    }
    r.valid = true;
    r.text = CalLunarLine(lunar);
    return r;
}

CalConversion CalLunarToSolar(CalLunar lunar)
{
    CalConversion r;
    if (lunar.year < CAL_MIN_YEAR)
        lunar.year = CAL_MIN_YEAR;
    if (lunar.year > CAL_MAX_YEAR)
        lunar.year = CAL_MAX_YEAR;
    r.jdn = cal_lunar_to_solar(&lunar);
    if (r.jdn < 0) {
        r.text = LoadStr(IDS_CAL_CONVERT_NONE);
        return r;
    }
    r.valid = true;
    r.text = CalSolarLine(r.jdn);
    return r;
}

long CalLocalJdn()
{
    SYSTEMTIME t;
    GetLocalTime(&t);
    return cal_jdn(t.wYear, t.wMonth, t.wDay);
}

std::wstring CalLocalHhmm()
{
    SYSTEMTIME t;
    GetLocalTime(&t);
    wchar_t buf[8];
    swprintf(buf, sizeof(buf) / sizeof(buf[0]), L"%02d:%02d", t.wHour, t.wMinute);
    return buf;
}

unsigned CalMsUntilRefresh(bool with_time)
{
    SYSTEMTIME t;
    GetLocalTime(&t);
    unsigned ms = with_time ? (60u - t.wSecond) * 1000u - t.wMilliseconds
                            : ((23u - t.wHour) * 3600u + (59u - t.wMinute) * 60u + (60u - t.wSecond)) * 1000u -
                                  t.wMilliseconds;
    return ms + 500u < 1000u ? 1000u : ms + 500u;   // just past the boundary, never a busy loop
}

} // namespace tmt
