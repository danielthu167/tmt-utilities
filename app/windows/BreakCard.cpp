// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "BreakCard.h"

#include "Strings.h"
#include "resource.h"

extern "C" {
#include "break_content.h"
#include "break_format.h"
}

#include <cstdio>
#include <cwchar>

namespace tmt {
namespace {

constexpr int kCardWidth = 520;
constexpr int kCardHeight = 470;
constexpr int kPad = 24;
constexpr int kButtonWidth = 150;
constexpr int kButtonHeight = 34;
constexpr int kButtonGap = 12;

HFONT MakeFont(int px, int weight, int dpi)
{
    return CreateFontW(-BreakScale(px, dpi), 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                       OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                       DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
}

void Text(HDC dc, const std::wstring &text, RECT rc, HFONT font, COLORREF color, UINT flags)
{
    HGDIOBJ old = SelectObject(dc, font);
    SetTextColor(dc, color);
    DrawTextW(dc, text.c_str(), static_cast<int>(text.size()), &rc, flags | DT_NOPREFIX);
    SelectObject(dc, old);
}

void ButtonRects(const RECT &card, const BreakCardState &s, RECT *music, RECT *end)
{
    const int w = BreakScale(kButtonWidth, s.dpi), h = BreakScale(kButtonHeight, s.dpi);
    const int gap = BreakScale(kButtonGap, s.dpi);
    const int total = s.music_enabled ? 2 * w + gap : w;
    const int x = (card.left + card.right - total) / 2;
    const int y = card.bottom - BreakScale(18, s.dpi) - h;
    *music = RECT{x, y, x + w, y + h};
    const int ex = s.music_enabled ? x + w + gap : x;
    *end = RECT{ex, y, ex + w, y + h};
}

} // namespace

int BreakScale(int px, int dpi)
{
    return MulDiv(px, dpi, 96);
}

SIZE BreakCardSize(int dpi)
{
    return SIZE{BreakScale(kCardWidth, dpi), BreakScale(kCardHeight, dpi)};
}

void BreakDrawButton(HDC dc, const RECT &rc, const std::wstring &text, bool primary, bool hot, int dpi)
{
    COLORREF fill = primary ? (hot ? RGB(110, 180, 255) : kBreakAccent) : (hot ? RGB(62, 68, 82) : kBreakCardBg);
    HBRUSH brush = CreateSolidBrush(fill);
    HPEN pen = CreatePen(PS_SOLID, 1, primary ? fill : kBreakBorder);
    HGDIOBJ oldBrush = SelectObject(dc, brush), oldPen = SelectObject(dc, pen);
    RoundRect(dc, rc.left, rc.top, rc.right, rc.bottom, BreakScale(10, dpi), BreakScale(10, dpi));
    SelectObject(dc, oldPen);
    SelectObject(dc, oldBrush);
    DeleteObject(pen);
    DeleteObject(brush);
    SetBkMode(dc, TRANSPARENT);
    HFONT font = MakeFont(13, FW_SEMIBOLD, dpi);
    Text(dc, text, rc, font, primary ? RGB(8, 16, 28) : kBreakInk, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    DeleteObject(font);
}

void BreakCardPaint(HDC dc, const RECT &card, const BreakCardState &s, BreakCardButton hot)
{
    const int dpi = s.dpi;
    auto S = [dpi](int v) { return BreakScale(v, dpi); };
    auto row = [&](int y, int h) {
        return RECT{card.left + S(kPad), card.top + S(y), card.right - S(kPad), card.top + S(y + h)};
    };

    HBRUSH bg = CreateSolidBrush(kBreakCardBg);
    HPEN border = CreatePen(PS_SOLID, 1, kBreakBorder);
    HGDIOBJ oldBrush = SelectObject(dc, bg), oldPen = SelectObject(dc, border);
    RoundRect(dc, card.left, card.top, card.right, card.bottom, S(20), S(20));
    SelectObject(dc, oldPen);
    SelectObject(dc, oldBrush);
    DeleteObject(border);
    DeleteObject(bg);
    SetBkMode(dc, TRANSPARENT);

    HFONT title = MakeFont(18, FW_SEMIBOLD, dpi), clock = MakeFont(48, FW_LIGHT, dpi);
    HFONT label = MakeFont(14, FW_NORMAL, dpi), head = MakeFont(13, FW_SEMIBOLD, dpi);
    HFONT body = MakeFont(13, FW_NORMAL, dpi);
    const bool done = s.remaining_ms == 0;

    Text(dc, LoadStr(IDS_BREAK_SCREEN_TITLE), row(24, 28), title, kBreakInk, DT_CENTER | DT_SINGLELINE);
    char clock_utf8[16];
    break_format_clock(s.remaining_ms, clock_utf8, sizeof(clock_utf8));
    Text(dc, Utf8ToWide(clock_utf8), row(56, 64), clock, kBreakInk, DT_CENTER | DT_SINGLELINE);

    if (done) {
        Text(dc, LoadStr(IDS_BREAK_SCREEN_DONE), row(150, 100), label, kBreakInk, DT_CENTER | DT_WORDBREAK);
    } else {
        // Breathing guide: the ring grows over the inhale and shrinks over the exhale.
        const uint64_t cycle = BREAK_INHALE_MS + BREAK_EXHALE_MS, p = s.elapsed_ms % cycle;
        const bool inhale = p < BREAK_INHALE_MS;
        const double f = inhale ? static_cast<double>(p) / BREAK_INHALE_MS
                                : 1.0 - static_cast<double>(p - BREAK_INHALE_MS) / BREAK_EXHALE_MS;
        const int r = S(28) + static_cast<int>(f * S(28));
        const int cx = (card.left + card.right) / 2, cy = card.top + S(190);
        HBRUSH ring = CreateSolidBrush(RGB(30, 64, 104));
        HPEN ringPen = CreatePen(PS_SOLID, S(3), kBreakAccent);
        oldBrush = SelectObject(dc, ring);
        oldPen = SelectObject(dc, ringPen);
        Ellipse(dc, cx - r, cy - r, cx + r, cy + r);
        SelectObject(dc, oldPen);
        SelectObject(dc, oldBrush);
        DeleteObject(ringPen);
        DeleteObject(ring);
        Text(dc, LoadStr(inhale ? IDS_BREAK_BREATHE_IN : IDS_BREAK_BREATHE_OUT), row(250, 22), label,
             kBreakInkDim, DT_CENTER | DT_SINGLELINE);
    }

    // 20-20-20 eye rest.
    const uint64_t eye_left = break_eye_rest_left_ms(s.elapsed_ms);
    Text(dc, LoadStr(IDS_BREAK_EYES_TITLE), row(286, 20), head, kBreakInk, DT_LEFT | DT_SINGLELINE);
    if (eye_left > 0) {
        wchar_t secs[24];
        std::swprintf(secs, 24, LoadStr(IDS_BREAK_SECONDS_LEFT).c_str(), static_cast<unsigned long long>((eye_left + 999) / 1000));
        Text(dc, secs, row(286, 20), head, kBreakAccent, DT_RIGHT | DT_SINGLELINE);
    }
    Text(dc, LoadStr(eye_left > 0 ? IDS_BREAK_EYES_BODY : IDS_BREAK_EYES_DONE), row(308, 36), body,
         kBreakInkDim, DT_LEFT | DT_WORDBREAK);

    // Stretch tip.
    Text(dc, LoadStr(IDS_BREAK_MOVE_TITLE), row(350, 20), head, kBreakInk, DT_LEFT | DT_SINGLELINE);
    Text(dc, LoadStr(IDS_BREAK_TIP_1 + s.tip_index % kBreakTipCount), row(372, 36), body, kBreakInkDim,
         DT_LEFT | DT_WORDBREAK);

    RECT music, end;
    ButtonRects(card, s, &music, &end);
    if (s.music_enabled)
        BreakDrawButton(dc, music, LoadStr(IDS_BREAK_SCREEN_MUSIC), false, hot == BreakCardButton::Music, dpi);
    BreakDrawButton(dc, end, LoadStr(IDS_BREAK_SCREEN_END), true, hot == BreakCardButton::End, dpi);

    DeleteObject(title);
    DeleteObject(clock);
    DeleteObject(label);
    DeleteObject(head);
    DeleteObject(body);
}

BreakCardButton BreakCardHitTest(const RECT &card, const BreakCardState &s, POINT pt)
{
    RECT music, end;
    ButtonRects(card, s, &music, &end);
    if (PtInRect(&end, pt))
        return BreakCardButton::End;
    if (s.music_enabled && PtInRect(&music, pt))
        return BreakCardButton::Music;
    return BreakCardButton::None;
}

} // namespace tmt
