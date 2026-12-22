// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#pragma once
#include <windows.h>

#include <cstddef>

namespace tmt {

// A copy of `base` with a filled state dot (white rim) in its bottom-right corner, so a tray
// icon can show state (muted, recording, in use) the way the macOS status items tint theirs.
// Returns nullptr when `base` is nullptr or drawing fails; the caller destroys the result.
HICON MakeBadgedIcon(HICON base, COLORREF dot);

// Where a state dot sits on a tray icon.
enum class IconCorner { BottomRight, TopRight };
struct IconDot {
    IconCorner corner;
    COLORREF color;
};

// A copy of `base` with one or two state dots, each in its own corner (the Hub shows Mic and Cam
// at once). One dot is drawn exactly as MakeBadgedIcon draws it; two are a little smaller so
// they do not touch. Returns nullptr when `base` is nullptr, `count` is 0 or more than 2, or
// drawing fails; the caller destroys the result.
HICON MakeDottedIcon(HICON base, const IconDot *dots, size_t count);

// Owns one badged icon and rebuilds it only when the colour or base changes, so a controller
// can call Get() from its TrayIcon() on every state change without leaking or redrawing.
class BadgeIcon {
public:
    BadgeIcon() = default;
    BadgeIcon(const BadgeIcon &) = delete;
    BadgeIcon &operator=(const BadgeIcon &) = delete;
    ~BadgeIcon() { Reset(); }

    HICON Get(HICON base, COLORREF dot);
    void Reset();

private:
    HICON icon_ = nullptr;
    HICON base_ = nullptr;
    COLORREF dot_ = 0;
};

} // namespace tmt
