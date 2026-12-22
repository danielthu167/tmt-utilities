// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#pragma once
#include <windows.h>

namespace tmt {

// The popup's 6x7 month grid (GDI): a weekday header row, then 42 day cells showing the solar
// day, the lunar day and holiday marks. Pure drawing and hit-testing; the window owns the state.
struct CalGridState {
    int year = 0;
    int month = 0;          // 1..12
    long today = -1;        // JDN, -1 when unknown
    long selected = -1;     // JDN
    int first_weekday = 0;  // 0 = Sunday
};

// Height of the weekday header inside the grid area, in pixels.
int CalGridHeadHeight(int dpi);
// First weekday of the user's locale as cal_grid_start wants it (0 = Sunday).
int CalGridLocaleFirstWeekday();
// Paints the header and the 42 cells inside `area`. `big` draws the solar day, `small_font` the rest.
void CalGridPaint(HDC dc, const RECT &area, const CalGridState &state, HFONT big, HFONT small_font, int dpi);
// The JDN of the cell under `pt`, or -1 when it is outside the cells.
long CalGridHit(const RECT &area, const CalGridState &state, POINT pt, int dpi);

} // namespace tmt
