// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "BreakScreen.h"

#include <algorithm>

namespace tmt {
namespace {

const wchar_t kClassName[] = L"TMTBreakScreen";
constexpr UINT_PTR kTimerId = 1;
constexpr UINT kTimerMs = 100;
constexpr unsigned kReassertEvery = 5;   // 500 ms
constexpr UINT WM_BREAK_REBUILD = WM_APP + 1;

BOOL CALLBACK CollectMonitor(HMONITOR monitor, HDC, LPRECT, LPARAM param)
{
    reinterpret_cast<std::vector<HMONITOR> *>(param)->push_back(monitor);
    return TRUE;
}

void RegisterClassOnce()
{
    static bool done = false;
    if (done)
        return;
    done = true;
    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = &BreakScreen::WndProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = kClassName;
    RegisterClassExW(&wc);
}

} // namespace

bool BreakScreen::Show(const BreakScreenState &state)
{
    if (open_)
        return true;
    RegisterClassOnce();
    state_ = state;
    stamp_ = GetTickCount64();
    hot_ = BreakCardButton::None;
    open_ = true;
    kiosk_.Install();   // best effort: the windows still cover the desktop without it
    Build();
    if (windows_.empty()) {
        Close();
        return false;
    }
    return true;
}

void BreakScreen::Update(const BreakScreenState &state)
{
    if (!open_)
        return;
    const bool music_changed = state.music_enabled != state_.music_enabled;
    state_ = state;
    stamp_ = GetTickCount64();
    if (music_changed)
        for (const Window &w : windows_)
            InvalidateRect(w.hwnd, nullptr, FALSE);
}

void BreakScreen::Rebuild()
{
    if (!open_)
        return;
    DestroyWindows();   // the kiosk hook stays: a rebuild never installs a second one
    Build();
}

void BreakScreen::Close()
{
    open_ = false;
    DestroyWindows();
    kiosk_.Remove();
}

void BreakScreen::DestroyWindows()
{
    std::vector<Window> old;
    old.swap(windows_);
    for (const Window &w : old)
        DestroyWindow(w.hwnd);
}

void BreakScreen::Build()
{
    std::vector<HMONITOR> monitors;
    EnumDisplayMonitors(nullptr, nullptr, CollectMonitor, reinterpret_cast<LPARAM>(&monitors));
    card_monitor_ = CursorMonitor();
    for (HMONITOR monitor : monitors) {
        MONITORINFO mi = {sizeof(mi)};
        if (!GetMonitorInfoW(monitor, &mi))
            continue;
        HWND hwnd = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, kClassName, L"", WS_POPUP,
                                    mi.rcMonitor.left, mi.rcMonitor.top, mi.rcMonitor.right - mi.rcMonitor.left,
                                    mi.rcMonitor.bottom - mi.rcMonitor.top, nullptr, nullptr,
                                    GetModuleHandleW(nullptr), this);
        if (!hwnd)
            continue;
        windows_.push_back({hwnd, monitor});
        SetWindowPos(hwnd, HWND_TOPMOST, mi.rcMonitor.left, mi.rcMonitor.top,
                     mi.rcMonitor.right - mi.rcMonitor.left, mi.rcMonitor.bottom - mi.rcMonitor.top,
                     SWP_SHOWWINDOW);
    }
    if (windows_.empty())
        return;
    // One timer, on the first window: repaint, follow the cursor, stay above the taskbar.
    SetTimer(windows_.front().hwnd, kTimerId, kTimerMs, nullptr);
    HWND card = windows_.front().hwnd;
    for (const Window &w : windows_)
        if (w.monitor == card_monitor_)
            card = w.hwnd;
    SetForegroundWindow(card);
}

HMONITOR BreakScreen::CursorMonitor() const
{
    POINT cursor = {0, 0};
    GetCursorPos(&cursor);
    return MonitorFromPoint(cursor, MONITOR_DEFAULTTOPRIMARY);   // primary as the fallback
}

HMONITOR BreakScreen::MonitorOf(HWND hwnd) const
{
    for (const Window &w : windows_)
        if (w.hwnd == hwnd)
            return w.monitor;
    return nullptr;
}

void BreakScreen::Tick()
{
    const HMONITOR now = CursorMonitor();
    const bool moved = now != card_monitor_;
    card_monitor_ = now;
    const bool reassert = ++ticks_ % kReassertEvery == 0;
    for (const Window &w : windows_) {
        if (reassert)
            SetWindowPos(w.hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        if (moved) {
            InvalidateRect(w.hwnd, nullptr, FALSE);
        } else if (w.monitor == card_monitor_) {
            const RECT card = CardRect(w.hwnd, std::max(96, static_cast<int>(GetDpiForWindow(w.hwnd))));
            InvalidateRect(w.hwnd, &card, FALSE);   // only the card changes
        }
    }
}

BreakCardState BreakScreen::Current(int dpi) const
{
    const uint64_t passed = GetTickCount64() - stamp_;
    BreakCardState s;
    s.remaining_ms = state_.remaining_ms > passed ? state_.remaining_ms - passed : 0;
    s.elapsed_ms = state_.elapsed_ms + passed;
    s.tip_index = state_.tip_index;
    s.music_enabled = state_.music_enabled;
    s.dpi = dpi;
    return s;
}

RECT BreakScreen::CardRect(HWND hwnd, int dpi) const
{
    RECT client;
    GetClientRect(hwnd, &client);
    const SIZE size = BreakCardSize(dpi);
    const int x = (client.right - size.cx) / 2, y = (client.bottom - size.cy) / 2;
    return RECT{x, y, x + size.cx, y + size.cy};
}

void BreakScreen::Paint(HWND hwnd)
{
    PAINTSTRUCT ps;
    HDC dc = BeginPaint(hwnd, &ps);
    RECT client;
    GetClientRect(hwnd, &client);
    HDC mem = CreateCompatibleDC(dc);
    const RECT &dirty = ps.rcPaint;
    const int width = dirty.right - dirty.left, height = dirty.bottom - dirty.top;
    HBITMAP bmp = CreateCompatibleBitmap(dc, std::max(1, width), std::max(1, height));
    HGDIOBJ oldBmp = SelectObject(mem, bmp);
    SetViewportOrgEx(mem, -dirty.left, -dirty.top, nullptr);   // draw in window coordinates
    HBRUSH bg = CreateSolidBrush(kBreakBg);
    FillRect(mem, &client, bg);
    DeleteObject(bg);
    if (MonitorOf(hwnd) == card_monitor_) {
        const int dpi = std::max(96, static_cast<int>(GetDpiForWindow(hwnd)));
        BreakCardPaint(mem, CardRect(hwnd, dpi), Current(dpi), hot_);
    }
    BitBlt(dc, dirty.left, dirty.top, width, height, mem, dirty.left, dirty.top, SRCCOPY);
    SelectObject(mem, oldBmp);
    DeleteObject(bmp);
    DeleteDC(mem);
    EndPaint(hwnd, &ps);
}

LRESULT BreakScreen::Handle(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam)
{
    switch (msg) {
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT:
        Paint(hwnd);
        return 0;
    case WM_CLOSE:
        if (open_)
            return 0;   // Alt+F4 is ignored while the break runs; Close() uses DestroyWindow
        break;
    case WM_TIMER:
        if (wparam == kTimerId)
            Tick();
        return 0;
    case WM_DISPLAYCHANGE:
        PostMessageW(hwnd, WM_BREAK_REBUILD, 0, 0);
        return 0;
    case WM_BREAK_REBUILD:
        Rebuild();   // destroys this window; nothing touches it afterwards
        return 0;
    case WM_MOUSEMOVE:
    case WM_LBUTTONUP: {
        if (MonitorOf(hwnd) != card_monitor_)
            return 0;
        const int dpi = std::max(96, static_cast<int>(GetDpiForWindow(hwnd)));
        const POINT pt = {static_cast<short>(LOWORD(lparam)), static_cast<short>(HIWORD(lparam))};
        const BreakCardButton hit = BreakCardHitTest(CardRect(hwnd, dpi), Current(dpi), pt);
        if (msg == WM_MOUSEMOVE) {
            if (hit != hot_) {
                hot_ = hit;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }
        auto cb = hit == BreakCardButton::End ? on_end_ : hit == BreakCardButton::Music ? on_music_
                                                                                          : std::function<void()>();
        if (cb)
            cb();   // may close this screen
        return 0;
    }
    case WM_NCDESTROY:
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
        break;
    default:
        break;
    }
    return DefWindowProcW(hwnd, msg, wparam, lparam);
}

LRESULT CALLBACK BreakScreen::WndProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam)
{
    if (msg == WM_NCCREATE)
        SetWindowLongPtrW(hwnd, GWLP_USERDATA,
                          reinterpret_cast<LONG_PTR>(reinterpret_cast<CREATESTRUCTW *>(lparam)->lpCreateParams));
    auto *self = reinterpret_cast<BreakScreen *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    return self ? self->Handle(hwnd, msg, wparam, lparam) : DefWindowProcW(hwnd, msg, wparam, lparam);
}

} // namespace tmt
