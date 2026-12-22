// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "CalDetail.h"

#include "CalConverter.h"
#include "Strings.h"
#include "resource.h"

extern "C" {
#include "cal_canchi.h"
#include "cal_holiday.h"
#include "cal_lunar.h"
#include "cal_term.h"
}

namespace tmt {
namespace {

// Fills the single %ls of a table string.
std::wstring WithText(unsigned id, const std::wstring &text)
{
    std::wstring tmpl = LoadStr(id);
    size_t at = tmpl.find(L"%ls");
    if (at != std::wstring::npos)
        tmpl.replace(at, 3, text);
    return tmpl;
}

} // namespace

std::wstring CalDetailText(long jdn)
{
    if (jdn < 0)
        return std::wstring();
    std::wstring text = CalSolarLine(jdn);
    CalLunar lunar;
    if (cal_solar_to_lunar(jdn, &lunar) == 0) {
        text += L"\n" + CalLunarLine(lunar);
        text += L"\n" + CalCanChiLine(jdn, lunar);
    }
    std::wstring term = CalTermName(cal_solar_term(jdn));
    if (!term.empty())
        text += L"\n" + WithText(IDS_CAL_DETAIL_TERM, term);
    std::wstring hours = CalHoursText(cal_hoangdao_hours(jdn));
    if (!hours.empty())
        text += L"\n" + WithText(IDS_CAL_DETAIL_HOURS, hours);
    CalHoliday hol[6];
    size_t n = cal_holidays(jdn, hol, 6);
    std::wstring names;
    for (size_t i = 0; i < n; i++)
        names += (names.empty() ? L"" : L", ") + CalHolidayName(hol[i].id);
    if (!names.empty())
        text += L"\n" + names;
    return text;
}

void CalDetailPaint(HDC dc, const RECT &area, long jdn)
{
    std::wstring text = CalDetailText(jdn);
    RECT r = area;
    DrawTextW(dc, text.c_str(), static_cast<int>(text.size()), &r, DT_LEFT | DT_TOP | DT_WORDBREAK | DT_NOPREFIX);
}

} // namespace tmt
