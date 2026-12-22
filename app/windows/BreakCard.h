// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#pragma once
#include <windows.h>

#include <cstdint>
#include <string>

namespace tmt {

constexpr COLORREF kBreakBg = RGB(18, 20, 26);
constexpr COLORREF kBreakCardBg = RGB(34, 38, 48);
constexpr COLORREF kBreakBorder = RGB(62, 68, 82);
constexpr COLORREF kBreakInk = RGB(240, 242, 246);
constexpr COLORREF kBreakInkDim = RGB(160, 166, 180);
constexpr COLORREF kBreakAccent = RGB(76, 160, 255);

enum class BreakCardButton { None, Music, End };

// Break-core values the card shows. The controller refreshes them about once a second; the
// screen advances them with a local clock in between.
struct BreakCardState {
    uint64_t remaining_ms = 0;   // break countdown; 0 = done
    uint64_t elapsed_ms = 0;     // since the break started (eye rest, breathing)
    unsigned tip_index = 0;      // break_tip_index(), mapped onto IDS_BREAK_TIP_1..6
    bool music_enabled = false;  // shows the Play Music button
    int dpi = 96;
};

constexpr unsigned kBreakTipCount = 6;

int BreakScale(int px, int dpi);
// Fully drawn button (rounded, centred text); `primary` uses the accent colour.
void BreakDrawButton(HDC dc, const RECT &rc, const std::wstring &text, bool primary, bool hot, int dpi);
// Card size in device pixels.
SIZE BreakCardSize(int dpi);
// Draws the card inside `card` (device pixels).
void BreakCardPaint(HDC dc, const RECT &card, const BreakCardState &state, BreakCardButton hot);
BreakCardButton BreakCardHitTest(const RECT &card, const BreakCardState &state, POINT pt);

} // namespace tmt
