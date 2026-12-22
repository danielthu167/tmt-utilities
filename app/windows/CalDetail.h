// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#pragma once
#include <windows.h>

#include <string>

namespace tmt {

// The selected day's detail text: solar line, lunar date, can chi, solar term, auspicious hours
// and holidays. One line per entry, separated by "\n".
std::wstring CalDetailText(long jdn);
// Draws CalDetailText inside `area` with the current font and colours.
void CalDetailPaint(HDC dc, const RECT &area, long jdn);

} // namespace tmt
