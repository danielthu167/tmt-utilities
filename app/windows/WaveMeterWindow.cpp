// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "WaveMeterWindow.h"

#include <windowsx.h>

#include <algorithm>
#include <cstring>

// GDI+ headers use the min/max macros that NOMINMAX removes.
namespace Gdiplus {
using std::max;
using std::min;
}
#include <objidl.h>
#include <gdiplus.h>

extern "C" {
#include "wave_hud.h"
#include "wave_meter.h"
}

namespace tmt {
namespace {

const wchar_t kClass[] = L"TMTWaveMeter";

// Same geometry as the macOS meter, in 96-dpi units.
const float kPanelWidth = 60.0f, kPanelHeight = 40.0f, kPanelRadius = 10.0f;
const float kBarWidth = 10.0f, kBarGap = 6.0f, kBarRadius = 2.0f, kBarBottomMargin = 12.0f;
const float kMaxBarHeight = 24.0f;
const float kLabelSize = 9.0f;
const int kScreenMargin = 20;
const float kSilentAlpha = 0.35f;
const size_t kMaxMonitors = 16;

struct WorkAreas {
    WaveHudRect rects[kMaxMonitors];
    size_t count = 0;
};

BOOL CALLBACK CollectWorkArea(HMONITOR monitor, HDC, LPRECT, LPARAM param)
{
    auto *areas = reinterpret_cast<WorkAreas *>(param);
    MONITORINFO info = {};
    info.cbSize = sizeof(info);
    if (areas->count >= kMaxMonitors || !GetMonitorInfoW(monitor, &info))
        return TRUE;
    WaveHudRect rect = { info.rcWork.left, info.rcWork.top, info.rcWork.right - info.rcWork.left,
                         info.rcWork.bottom - info.rcWork.top };
    // The primary monitor first: the default corner is on it.
    if ((info.dwFlags & MONITORINFOF_PRIMARY) && areas->count > 0) {
        areas->rects[areas->count] = areas->rects[0];
        areas->rects[0] = rect;
    } else {
        areas->rects[areas->count] = rect;
    }
    areas->count++;
    return TRUE;
}

BYTE Alpha(float alpha)
{
    return static_cast<BYTE>(std::clamp(alpha, 0.0f, 1.0f) * 255.0f + 0.5f);
}

void AddRoundedRect(Gdiplus::GraphicsPath &path, float x, float y, float w, float h, float radius)
{
    float d = std::min(radius * 2.0f, std::min(w, h));
    if (d <= 0.0f) {
        path.AddRectangle(Gdiplus::RectF(x, y, w, h));
        return;
    }
    path.AddArc(x, y, d, d, 180.0f, 90.0f);
    path.AddArc(x + w - d, y, d, d, 270.0f, 90.0f);
    path.AddArc(x + w - d, y + h - d, d, d, 0.0f, 90.0f);
    path.AddArc(x, y + h - d, d, d, 90.0f, 90.0f);
    path.CloseFigure();
}

} // namespace

bool WaveMeterWindow::Create(HWND notify, const std::wstring labels[3], const std::wstring &title)
{
    notify_ = notify;
    for (int i = 0; i < 3; i++)
        labels_[i] = labels[i];
    Gdiplus::GdiplusStartupInput input;
    if (Gdiplus::GdiplusStartup(&gdiplus_, &input, nullptr) != Gdiplus::Ok) {
        gdiplus_ = 0;
        return false;
    }
    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.style = CS_DBLCLKS;
    wc.lpfnWndProc = WndProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = kClass;
    if (!RegisterClassExW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
        return false;
    hwnd_ = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, kClass,
                            title.c_str(), WS_POPUP, 0, 0, static_cast<int>(kPanelWidth),
                            static_cast<int>(kPanelHeight), nullptr, nullptr, wc.hInstance, this);
    if (!hwnd_)
        return false;
    if (UINT dpi = GetDpiForWindow(hwnd_))
        dpi_ = dpi;
    return true;
}

void WaveMeterWindow::Destroy()
{
    if (hwnd_) {
        HWND hwnd = hwnd_;
        hwnd_ = nullptr;
        DestroyWindow(hwnd);
    }
    visible_ = false;
    dragging_ = false;
    ReleaseSurface();
    if (gdiplus_) {
        Gdiplus::GdiplusShutdown(gdiplus_);
        gdiplus_ = 0;
    }
}

int WaveMeterWindow::Scaled(float value) const
{
    return static_cast<int>(value * static_cast<float>(dpi_) / 96.0f + 0.5f);
}

unsigned WaveMeterWindow::MaxBarHeight() const
{
    return static_cast<unsigned>(std::clamp(Scaled(kMaxBarHeight), 1, 255));
}

POINT WaveMeterWindow::origin() const
{
    RECT rect = {};
    if (hwnd_)
        GetWindowRect(hwnd_, &rect);
    return POINT{rect.left, rect.top};
}

void WaveMeterWindow::Place(bool has_saved, POINT saved)
{
    WorkAreas areas;
    EnumDisplayMonitors(nullptr, nullptr, CollectWorkArea, reinterpret_cast<LPARAM>(&areas));
    // Two passes: the size depends on the scale of the monitor the meter lands on.
    for (int pass = 0; pass < 2; pass++) {
        const UINT before = dpi_;
        int w = Scaled(kPanelWidth), h = Scaled(kPanelHeight), x = 0, y = 0;
        if (!wave_hud_place_meter(has_saved, saved.x, saved.y, w, h, areas.rects, areas.count,
                                  Scaled(static_cast<float>(kScreenMargin)), &x, &y))
            return;
        SetWindowPos(hwnd_, HWND_TOPMOST, x, y, w, h, SWP_NOACTIVATE);
        if (UINT dpi = GetDpiForWindow(hwnd_))
            dpi_ = dpi;   // WM_DPICHANGED may have set it already
        if (dpi_ == before)
            break;
    }
}

void WaveMeterWindow::Show(bool has_saved, POINT saved)
{
    if (!hwnd_)
        return;
    Place(has_saved, saved);
    visible_ = true;
    ApplyClickThrough();
    Render();
    ShowWindow(hwnd_, SW_SHOWNOACTIVATE);
}

void WaveMeterWindow::Hide()
{
    if (!hwnd_ || !visible_)
        return;
    if (dragging_)
        ReleaseCapture();
    visible_ = false;
    ShowWindow(hwnd_, SW_HIDE);
}

void WaveMeterWindow::SetLevels(const unsigned char heights[3], bool silent)
{
    if (silent == silent_ && std::memcmp(heights, heights_, sizeof(heights_)) == 0)
        return;   // nothing changed: no redraw
    std::memcpy(heights_, heights, sizeof(heights_));
    silent_ = silent;
    if (!visible_)
        return;
    ApplyClickThrough();
    Render();
}

// Silent and dim: clicks go to the window underneath. Never switched in the middle of a drag.
void WaveMeterWindow::ApplyClickThrough()
{
    if (!hwnd_ || dragging_ || click_through_ == silent_)
        return;
    click_through_ = silent_;
    LONG_PTR style = GetWindowLongPtrW(hwnd_, GWL_EXSTYLE);
    style = click_through_ ? (style | WS_EX_TRANSPARENT) : (style & ~static_cast<LONG_PTR>(WS_EX_TRANSPARENT));
    SetWindowLongPtrW(hwnd_, GWL_EXSTYLE, style);
}

void WaveMeterWindow::ReleaseSurface()
{
    delete font_;
    font_ = nullptr;
    delete graphics_;
    graphics_ = nullptr;
    delete bitmap_;
    bitmap_ = nullptr;
    if (dc_) {
        if (old_bitmap_)
            SelectObject(dc_, old_bitmap_);
        DeleteDC(dc_);
    }
    if (dib_)
        DeleteObject(dib_);
    dc_ = nullptr;
    dib_ = nullptr;
    old_bitmap_ = nullptr;
    bits_ = nullptr;
    width_ = height_ = 0;
}

bool WaveMeterWindow::EnsureSurface()
{
    int w = Scaled(kPanelWidth), h = Scaled(kPanelHeight);
    if (graphics_ && w == width_ && h == height_)
        return true;
    ReleaseSurface();
    if (!gdiplus_ || w <= 0 || h <= 0)
        return false;
    BITMAPINFO info = {};
    info.bmiHeader.biSize = sizeof(info.bmiHeader);
    info.bmiHeader.biWidth = w;
    info.bmiHeader.biHeight = -h;   // top-down
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    dc_ = CreateCompatibleDC(nullptr);
    dib_ = dc_ ? CreateDIBSection(dc_, &info, DIB_RGB_COLORS, &bits_, nullptr, 0) : nullptr;
    if (!dib_ || !bits_) {
        ReleaseSurface();
        return false;
    }
    old_bitmap_ = SelectObject(dc_, dib_);
    width_ = w;
    height_ = h;
    // GDI+ draws premultiplied ARGB straight into the DIB that UpdateLayeredWindow reads.
    bitmap_ = new Gdiplus::Bitmap(w, h, w * 4, PixelFormat32bppPARGB, static_cast<BYTE *>(bits_));
    graphics_ = new Gdiplus::Graphics(bitmap_);
    if (bitmap_->GetLastStatus() != Gdiplus::Ok || graphics_->GetLastStatus() != Gdiplus::Ok) {
        ReleaseSurface();
        return false;
    }
    graphics_->SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    graphics_->SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
    // Greyscale antialiasing: ClearType has no meaning on a transparent surface.
    graphics_->SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAlias);
    Gdiplus::FontFamily family(L"Segoe UI Semibold");
    Gdiplus::FontFamily fallback(L"Segoe UI");
    font_ = new Gdiplus::Font(family.IsAvailable() ? &family : &fallback,
                              kLabelSize * static_cast<float>(dpi_) / 96.0f, Gdiplus::FontStyleRegular,
                              Gdiplus::UnitPixel);
    return true;
}

void WaveMeterWindow::Render()
{
    if (!hwnd_ || !EnsureSurface())
        return;
    const float scale = static_cast<float>(dpi_) / 96.0f;
    const float w = static_cast<float>(width_), h = static_cast<float>(height_);
    const float alpha = silent_ ? kSilentAlpha : 1.0f;
    Gdiplus::Graphics &g = *graphics_;
    g.Clear(Gdiplus::Color(0, 0, 0, 0));

    {
        Gdiplus::GraphicsPath panel;
        AddRoundedRect(panel, 0.0f, 0.0f, w, h, kPanelRadius * scale);
        Gdiplus::SolidBrush fill(Gdiplus::Color(205, 30, 30, 32));
        g.FillPath(&fill, &panel);
        Gdiplus::GraphicsPath edge;
        AddRoundedRect(edge, 0.5f, 0.5f, w - 1.0f, h - 1.0f, kPanelRadius * scale - 0.5f);
        Gdiplus::Pen pen(Gdiplus::Color(40, 255, 255, 255), 1.0f);
        g.DrawPath(&pen, &edge);
    }

    static const BYTE kColors[WAVE_BANDS][3] = { { 255, 59, 127 }, { 124, 77, 255 }, { 0, 229, 255 } };
    const float bar_width = kBarWidth * scale, bar_gap = kBarGap * scale;
    const float group = WAVE_BANDS * bar_width + (WAVE_BANDS - 1) * bar_gap;
    const float x0 = (w - group) / 2.0f;
    const float base = h - kBarBottomMargin * scale;   // bars grow upwards from here
    Gdiplus::StringFormat format(Gdiplus::StringFormat::GenericTypographic());
    format.SetAlignment(Gdiplus::StringAlignmentCenter);
    format.SetLineAlignment(Gdiplus::StringAlignmentCenter);
    Gdiplus::SolidBrush label_brush(Gdiplus::Color(Alpha(0.6f * alpha), 235, 235, 245));

    for (int i = 0; i < WAVE_BANDS; i++) {
        float x = x0 + static_cast<float>(i) * (bar_width + bar_gap);
        float bar = std::min(static_cast<float>(heights_[i]), kMaxBarHeight * scale);
        Gdiplus::GraphicsPath path;
        AddRoundedRect(path, x, base - bar, bar_width, bar, kBarRadius * scale);
        Gdiplus::SolidBrush brush(Gdiplus::Color(Alpha(alpha), kColors[i][0], kColors[i][1], kColors[i][2]));
        g.FillPath(&brush, &path);
        Gdiplus::RectF box(x - bar_gap / 2.0f, base + scale, bar_width + bar_gap, kBarBottomMargin * scale - scale);
        g.DrawString(labels_[i].c_str(), static_cast<INT>(labels_[i].size()), font_, box, &format, &label_brush);
    }
    g.Flush(Gdiplus::FlushIntentionSync);

    POINT source = {0, 0};
    SIZE size = {width_, height_};
    BLENDFUNCTION blend = {AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
    UpdateLayeredWindow(hwnd_, nullptr, nullptr, &size, dc_, &source, 0, &blend, ULW_ALPHA);
}

LRESULT CALLBACK WaveMeterWindow::WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_NCCREATE) {
        auto *cs = reinterpret_cast<CREATESTRUCTW *>(lp);
        auto *created = static_cast<WaveMeterWindow *>(cs->lpCreateParams);
        created->hwnd_ = hwnd;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(created));
    }
    auto *self = reinterpret_cast<WaveMeterWindow *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    return self && self->hwnd_ ? self->Handle(msg, wp, lp) : DefWindowProcW(hwnd, msg, wp, lp);
}

LRESULT WaveMeterWindow::Handle(UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_MOUSEACTIVATE:
        return MA_NOACTIVATE;   // floats above the app in use without taking its focus
    case WM_LBUTTONDOWN:
        dragging_ = true;
        moved_ = false;
        GetCursorPos(&drag_cursor_);
        drag_origin_ = origin();
        SetCapture(hwnd_);
        return 0;
    case WM_MOUSEMOVE:
        if (dragging_) {
            POINT cursor;
            GetCursorPos(&cursor);
            int x = drag_origin_.x + cursor.x - drag_cursor_.x;
            int y = drag_origin_.y + cursor.y - drag_cursor_.y;
            POINT now = origin();
            if (x != now.x || y != now.y) {
                moved_ = true;
                SetWindowPos(hwnd_, nullptr, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
            }
        }
        return 0;
    case WM_LBUTTONUP:
        if (dragging_)
            ReleaseCapture();   // ends the drag in WM_CAPTURECHANGED
        return 0;
    case WM_CAPTURECHANGED:
        if (dragging_) {
            dragging_ = false;
            if (moved_ && notify_)
                PostMessageW(notify_, kMsgMoved, 0, 0);
            ApplyClickThrough();   // the sound may have stopped during the drag
        }
        return 0;
    case WM_LBUTTONDBLCLK:
        if (notify_)
            PostMessageW(notify_, kMsgDoubleClick, 0, 0);
        return 0;
    case WM_DPICHANGED: {
        // Moved to a monitor with another scale: resize around the suggested origin.
        dpi_ = HIWORD(wp);
        const RECT *suggested = reinterpret_cast<const RECT *>(lp);
        SetWindowPos(hwnd_, nullptr, suggested->left, suggested->top, Scaled(kPanelWidth), Scaled(kPanelHeight),
                     SWP_NOZORDER | SWP_NOACTIVATE);
        if (visible_)
            Render();
        return 0;
    }
    case WM_DISPLAYCHANGE:
        // A display was added, removed or resized: keep the meter on a screen.
        if (visible_ && !dragging_) {
            Place(true, origin());
            Render();
        }
        return 0;
    default:
        break;
    }
    return DefWindowProcW(hwnd_, msg, wp, lp);
}

} // namespace tmt
