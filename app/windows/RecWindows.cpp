// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "RecWindows.h"

#include <cwchar>

#ifndef WDA_EXCLUDEFROMCAPTURE
#define WDA_EXCLUDEFROMCAPTURE 0x00000011
#endif

namespace tmt {
namespace {

constexpr wchar_t kFrameClass[] = L"TMTRecFrame";
constexpr wchar_t kCountdownClass[] = L"TMTRecCountdown";
constexpr COLORREF kFrameColor = RGB(255, 59, 48);
constexpr COLORREF kCountdownBack = RGB(28, 28, 30);
constexpr int kFrameThickness = 3;     // at 96 dpi
constexpr int kCountdownSide = 180;    // at 96 dpi
constexpr BYTE kCountdownAlpha = 220;

int Scale(int value)
{
    return MulDiv(value, static_cast<int>(GetDpiForSystem()), 96);
}

bool RegisterOnce(const wchar_t *name, WNDPROC proc, COLORREF back, bool *done)
{
    if (*done)
        return true;
    WNDCLASSW wc = {};
    wc.lpfnWndProc = proc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = CreateSolidBrush(back);   // lives as long as the class
    wc.lpszClassName = name;
    *done = RegisterClassW(&wc) != 0 || GetLastError() == ERROR_CLASS_ALREADY_EXISTS;
    return *done;
}

} // namespace

void RecFrame::Show(const RECT &target)
{
    static bool registered = false;
    if (!RegisterOnce(kFrameClass, DefWindowProcW, kFrameColor, &registered))
        return;
    if (!window_) {
        window_ = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE,
                                  kFrameClass, L"", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, GetModuleHandleW(nullptr),
                                  nullptr);
        if (!window_)
            return;
        SetLayeredWindowAttributes(window_, 0, 255, LWA_ALPHA);
        // Windows 10 2004 and later; before that the frame is still outside the recorded rectangle.
        SetWindowDisplayAffinity(window_, WDA_EXCLUDEFROMCAPTURE);
        shown_ = {};
    }
    if (EqualRect(&target, &shown_) && IsWindowVisible(window_))
        return;
    const int t = Scale(kFrameThickness);
    const int width = target.right - target.left + 2 * t, height = target.bottom - target.top + 2 * t;
    HRGN ring = CreateRectRgn(0, 0, width, height);
    HRGN hole = CreateRectRgn(t, t, width - t, height - t);
    CombineRgn(ring, ring, hole, RGN_DIFF);
    DeleteObject(hole);
    SetWindowRgn(window_, ring, FALSE);   // the system owns `ring` from here
    SetWindowPos(window_, HWND_TOPMOST, target.left - t, target.top - t, width, height,
                 SWP_NOACTIVATE | SWP_SHOWWINDOW);
    InvalidateRect(window_, nullptr, TRUE);
    shown_ = target;
}

void RecFrame::Hide()
{
    HWND window = window_;
    window_ = nullptr;
    if (window)
        DestroyWindow(window);
}

bool RecCountdown::Show(const RECT &screen, unsigned number, CancelFn cancel)
{
    Close();
    static bool registered = false;
    if (!RegisterOnce(kCountdownClass, WindowProc, kCountdownBack, &registered))
        return false;
    number_ = number;
    cancel_ = std::move(cancel);
    const int side = Scale(kCountdownSide);
    const int x = screen.left + (screen.right - screen.left - side) / 2;
    const int y = screen.top + (screen.bottom - screen.top - side) / 2;
    window_ = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_LAYERED, kCountdownClass, L"", WS_POPUP, x, y,
                              side, side, nullptr, nullptr, GetModuleHandleW(nullptr), this);
    if (!window_)
        return false;
    SetLayeredWindowAttributes(window_, 0, kCountdownAlpha, LWA_ALPHA);
    const int corner = side / 4;
    SetWindowRgn(window_, CreateRoundRectRgn(0, 0, side + 1, side + 1, corner, corner), FALSE);
    font_ = CreateFontW(-side * 6 / 10, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                        CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
    ShowWindow(window_, SW_SHOW);
    SetForegroundWindow(window_);   // for Esc; the countdown still runs when this is refused
    SetFocus(window_);
    return true;
}

void RecCountdown::SetNumber(unsigned number)
{
    if (!window_ || number == number_)
        return;
    number_ = number;
    InvalidateRect(window_, nullptr, TRUE);
}

void RecCountdown::Close()
{
    HWND window = window_;
    window_ = nullptr;
    cancel_ = nullptr;
    if (window)
        DestroyWindow(window);
    if (font_) {
        DeleteObject(font_);
        font_ = nullptr;
    }
}

void RecCountdown::Paint()
{
    PAINTSTRUCT ps;
    HDC dc = BeginPaint(window_, &ps);
    RECT client;
    GetClientRect(window_, &client);
    wchar_t text[12];
    std::swprintf(text, 12, L"%u", number_);
    HGDIOBJ old = font_ ? SelectObject(dc, font_) : nullptr;
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, RGB(255, 255, 255));
    DrawTextW(dc, text, -1, &client, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    if (old)
        SelectObject(dc, old);
    EndPaint(window_, &ps);
}

LRESULT CALLBACK RecCountdown::WindowProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam)
{
    auto *self = reinterpret_cast<RecCountdown *>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
        self = static_cast<RecCountdown *>(reinterpret_cast<CREATESTRUCTW *>(lparam)->lpCreateParams);
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    } else if (self && self->window_ == window) {
        if (message == WM_PAINT) {
            self->Paint();
            return 0;
        }
        if (message == WM_KEYDOWN && wparam == VK_ESCAPE) {
            if (self->cancel_)
                self->cancel_();
            return 0;
        }
    }
    return DefWindowProcW(window, message, wparam, lparam);
}

} // namespace tmt
