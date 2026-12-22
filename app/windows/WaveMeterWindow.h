// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#pragma once
#include <windows.h>

#include <string>

namespace Gdiplus {
class Bitmap;
class Font;
class Graphics;
}

namespace tmt {

// Wave's floating mini meter: three bars (bass, mid, treble) with a letter under each, on a
// small dark rounded panel that stays above other windows and never takes the focus. Drawn
// with GDI+ into a per-pixel-alpha layered window, and only when a bar or the state changed.
// While sound plays it can be dragged anywhere and double-clicked; while silent it is dim and
// lets clicks through to whatever is under it.
class WaveMeterWindow {
public:
    // Posted to the notify window: a double-click, and the end of a drag that moved the meter.
    static constexpr UINT kMsgDoubleClick = WM_APP + 31;
    static constexpr UINT kMsgMoved = WM_APP + 32;

    WaveMeterWindow() = default;
    WaveMeterWindow(const WaveMeterWindow &) = delete;
    WaveMeterWindow &operator=(const WaveMeterWindow &) = delete;
    ~WaveMeterWindow() { Destroy(); }

    // `labels` are the three letters under the bars; `title` names the window for assistive tools.
    bool Create(HWND notify, const std::wstring labels[3], const std::wstring &title);
    void Destroy();

    // Shows the meter at the remembered origin (moved back onto a screen when needed), or in
    // the top-right corner of the primary work area when there is none.
    void Show(bool has_saved, POINT saved);
    void Hide();
    bool visible() const { return visible_; }
    POINT origin() const;

    // Tallest bar in pixels at the current scale; SetLevels takes heights 1..MaxBarHeight().
    unsigned MaxBarHeight() const;
    void SetLevels(const unsigned char heights[3], bool silent);

private:
    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
    LRESULT Handle(UINT msg, WPARAM wp, LPARAM lp);
    void Place(bool has_saved, POINT saved);
    bool EnsureSurface();
    void ReleaseSurface();
    void Render();
    void ApplyClickThrough();
    int Scaled(float value) const;

    HWND hwnd_ = nullptr;
    HWND notify_ = nullptr;
    ULONG_PTR gdiplus_ = 0;
    std::wstring labels_[3];
    UINT dpi_ = 96;
    bool visible_ = false;
    bool silent_ = true;
    bool click_through_ = false;
    unsigned char heights_[3] = {1, 1, 1};

    // Drawing surface, rebuilt only when the size changes.
    HDC dc_ = nullptr;
    HBITMAP dib_ = nullptr;
    HGDIOBJ old_bitmap_ = nullptr;
    void *bits_ = nullptr;
    int width_ = 0, height_ = 0;
    Gdiplus::Bitmap *bitmap_ = nullptr;
    Gdiplus::Graphics *graphics_ = nullptr;
    Gdiplus::Font *font_ = nullptr;

    bool dragging_ = false;
    bool moved_ = false;
    POINT drag_cursor_ = {};
    POINT drag_origin_ = {};
};

} // namespace tmt
