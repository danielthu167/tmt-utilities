// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "CalGrid.h"

#include <string>

#include "CalConverter.h"

extern "C" {
#include "cal_date.h"
}

namespace tmt {
namespace {

constexpr int kCols = 7;
constexpr int kRows = 6;
const COLORREF kRed = RGB(200, 50, 50);

int Scale(int v, int dpi)
{
    return MulDiv(v, dpi, 96);
}

RECT CellRect(const RECT &area, int index, int dpi)
{
    const int head = CalGridHeadHeight(dpi);
    const int w = (area.right - area.left) / kCols;
    const int h = (area.bottom - area.top - head) / kRows;
    const int col = index % kCols, row = index / kCols;
    const int x = area.left + col * w, y = area.top + head + row * h;
    return RECT{x, y, x + w, y + h};
}

void Label(HDC dc, const std::wstring &text, RECT r, UINT flags)
{
    ::DrawTextW(dc, text.c_str(), static_cast<int>(text.size()), &r, flags | DT_SINGLELINE | DT_NOPREFIX);
}

} // namespace

int CalGridHeadHeight(int dpi)
{
    return Scale(18, dpi);
}

int CalGridLocaleFirstWeekday()
{
    wchar_t buf[4] = {};
    // LOCALE_IFIRSTDAYOFWEEK: 0 = Monday .. 6 = Sunday.
    if (GetLocaleInfoEx(LOCALE_NAME_USER_DEFAULT, LOCALE_IFIRSTDAYOFWEEK, buf, 4) <= 0)
        return 0;
    int v = buf[0] - L'0';
    return v < 0 || v > 6 ? 0 : (v + 1) % 7;
}

void CalGridPaint(HDC dc, const RECT &area, const CalGridState &s, HFONT big, HFONT small_font, int dpi)
{
    SetBkMode(dc, TRANSPARENT);
    HGDIOBJ old = SelectObject(dc, small_font);
    const int head = CalGridHeadHeight(dpi);
    for (int c = 0; c < kCols; c++) {
        RECT r = CellRect(area, c, dpi);
        r.top = area.top;
        r.bottom = area.top + head;
        int wd = (s.first_weekday + c) % 7;
        SetTextColor(dc, wd == 0 ? kRed : GetSysColor(COLOR_GRAYTEXT));
        Label(dc, CalWeekdayName(wd), r, DT_CENTER | DT_VCENTER);
    }

    const long start = cal_grid_start(s.year, s.month, s.first_weekday);
    for (int i = 0; start >= 0 && i < kRows * kCols; i++) {
        const long jdn = start + i;
        int y = 0, m = 0, d = 0;
        cal_ymd(jdn, &y, &m, &d);
        const bool in_month = y == s.year && m == s.month;
        RECT r = CellRect(area, i, dpi);
        InflateRect(&r, -Scale(1, dpi), -Scale(1, dpi));

        const bool selected = jdn == s.selected;
        if (selected) {
            HBRUSH fill = GetSysColorBrush(COLOR_HIGHLIGHT);
            FillRect(dc, &r, fill);
        } else if (jdn == s.today) {
            HBRUSH ring = GetSysColorBrush(COLOR_HIGHLIGHT);
            FrameRect(dc, &r, ring);
        }

        CalHoliday hol[4];
        size_t n = cal_holidays(jdn, hol, 4);
        bool day_off = false;
        for (size_t h = 0; h < n; h++)
            day_off = day_off || hol[h].day_off;
        COLORREF color = GetSysColor(COLOR_WINDOWTEXT);
        if (!in_month)
            color = GetSysColor(COLOR_GRAYTEXT);
        else if (day_off || cal_weekday(jdn) == 0)
            color = kRed;
        if (selected)
            color = GetSysColor(COLOR_HIGHLIGHTTEXT);
        SetTextColor(dc, color);

        const int mid = r.top + (r.bottom - r.top) * 55 / 100;
        SelectObject(dc, big);
        Label(dc, std::to_wstring(d), RECT{r.left, r.top, r.right, mid}, DT_CENTER | DT_BOTTOM);
        SelectObject(dc, small_font);
        CalLunar lunar;
        if (cal_solar_to_lunar(jdn, &lunar) == 0)
            Label(dc, CalGridLunarLabel(lunar), RECT{r.left, mid, r.right, r.bottom}, DT_CENTER | DT_TOP);
        if (n > 0 && in_month) {    // a dot for any holiday or observance
            const int sz = Scale(4, dpi);
            const int left = r.right - sz - Scale(3, dpi), top = r.top + Scale(3, dpi);
            RECT dot{left, top, left + sz, top + sz};
            HBRUSH b = CreateSolidBrush(selected ? GetSysColor(COLOR_HIGHLIGHTTEXT) : kRed);
            FillRect(dc, &dot, b);
            DeleteObject(b);
        }
    }
    SelectObject(dc, old);
}

long CalGridHit(const RECT &area, const CalGridState &s, POINT pt, int dpi)
{
    const long start = cal_grid_start(s.year, s.month, s.first_weekday);
    if (start < 0)
        return -1;
    for (int i = 0; i < kRows * kCols; i++) {
        RECT r = CellRect(area, i, dpi);
        if (PtInRect(&r, pt))
            return start + i;
    }
    return -1;
}

} // namespace tmt
