// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "BreakBanner.h"

#include "BreakCard.h"
#include "Strings.h"
#include "resource.h"

#include <cstdio>
#include <cwchar>

namespace tmt {
namespace {

const wchar_t kClassName[] = L"TMTBreakNudge";
constexpr BYTE kOverlayAlpha = 226;

// Sizes in 96-dpi pixels; the banner and the overlay share one layout routine.
struct Spec {
    int width, title_y, title_h, title_px, msg_y, msg_h, msg_px, btn_y, btn_h, btn_w, gap, pad;
    UINT align;
};
constexpr Spec kBanner = {360, 14, 22, 15, 40, 52, 13, 102, 30, 104, 8, 16, DT_LEFT};
constexpr Spec kOverlay = {560, 0, 44, 28, 60, 80, 16, 170, 40, 160, 16, 0, DT_CENTER};

const Spec &SpecFor(BreakNudge::Kind kind)
{
    return kind == BreakNudge::Kind::Banner ? kBanner : kOverlay;
}

struct Layout {
    RECT title, message, button[3];
};

Layout MakeLayout(const Spec &s, POINT origin, int dpi)
{
    auto S = [dpi](int v) { return BreakScale(v, dpi); };
    Layout l;
    const int left = origin.x + S(s.pad), right = origin.x + S(s.width - s.pad);
    l.title = RECT{left, origin.y + S(s.title_y), right, origin.y + S(s.title_y + s.title_h)};
    l.message = RECT{left, origin.y + S(s.msg_y), right, origin.y + S(s.msg_y + s.msg_h)};
    const int total = 3 * S(s.btn_w) + 2 * S(s.gap);
    int x = origin.x + (S(s.width) - total) / 2;
    for (int i = 0; i < 3; ++i) {
        l.button[i] = RECT{x, origin.y + S(s.btn_y), x + S(s.btn_w), origin.y + S(s.btn_y + s.btn_h)};
        x += S(s.btn_w + s.gap);
    }
    return l;
}

int SpecHeight(const Spec &s, int dpi)
{
    return BreakScale(s.btn_y + s.btn_h + (s.pad ? 14 : 0), dpi);
}

HFONT MakeFont(int px, int weight, int dpi)
{
    return CreateFontW(-BreakScale(px, dpi), 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                       OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                       DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
}

void RegisterClassOnce()
{
    static bool done = false;
    if (done)
        return;
    done = true;
    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = &BreakNudge::WndProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = kClassName;
    RegisterClassExW(&wc);
}

} // namespace

bool BreakNudge::Show(Kind kind, const std::wstring &worked)
{
    Close();
    RegisterClassOnce();
    kind_ = kind;
    hot_ = -1;
    tracking_ = false;
    wchar_t text[512];
    const std::wstring format = LoadStr(kind == Kind::Banner ? IDS_BREAK_BANNER_MESSAGE : IDS_BREAK_OVERLAY_MESSAGE);
    if (std::swprintf(text, 512, format.c_str(), worked.c_str()) < 0)
        text[0] = L'\0';
    message_ = text;

    const DWORD ex = WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | (kind == Kind::Overlay ? WS_EX_LAYERED : 0);
    hwnd_ = CreateWindowExW(ex, kClassName, L"", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr,
                            GetModuleHandleW(nullptr), this);
    if (!hwnd_)
        return false;
    dpi_ = static_cast<int>(GetDpiForWindow(hwnd_));
    if (dpi_ <= 0)
        dpi_ = 96;

    const Spec &spec = SpecFor(kind);
    if (kind == Kind::Banner) {
        MONITORINFO mi = {sizeof(mi)};
        GetMonitorInfoW(MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY), &mi);
        const int w = BreakScale(spec.width, dpi_), h = SpecHeight(spec, dpi_), inset = BreakScale(12, dpi_);
        origin_ = POINT{0, 0};
        SetWindowPos(hwnd_, HWND_TOPMOST, mi.rcWork.right - w - inset, mi.rcWork.top + inset, w, h,
                     SWP_NOACTIVATE | SWP_SHOWWINDOW);
    } else {
        // Dim the whole desktop; the content sits on the monitor under the cursor.
        const int vx = GetSystemMetrics(SM_XVIRTUALSCREEN), vy = GetSystemMetrics(SM_YVIRTUALSCREEN);
        POINT cursor = {0, 0};
        GetCursorPos(&cursor);
        MONITORINFO mi = {sizeof(mi)};
        GetMonitorInfoW(MonitorFromPoint(cursor, MONITOR_DEFAULTTOPRIMARY), &mi);
        const int w = BreakScale(spec.width, dpi_), h = SpecHeight(spec, dpi_);
        origin_ = POINT{(mi.rcMonitor.left + mi.rcMonitor.right - w) / 2 - vx,
                        (mi.rcMonitor.top + mi.rcMonitor.bottom - h) / 2 - vy};
        SetLayeredWindowAttributes(hwnd_, 0, kOverlayAlpha, LWA_ALPHA);
        SetWindowPos(hwnd_, HWND_TOPMOST, vx, vy, GetSystemMetrics(SM_CXVIRTUALSCREEN),
                     GetSystemMetrics(SM_CYVIRTUALSCREEN), SWP_NOACTIVATE | SWP_SHOWWINDOW);
    }
    return true;
}

void BreakNudge::Close()
{
    HWND h = hwnd_;
    hwnd_ = nullptr;
    if (h)
        DestroyWindow(h);
}

int BreakNudge::HitTest(POINT pt) const
{
    const Layout l = MakeLayout(SpecFor(kind_), origin_, dpi_);
    for (int i = 0; i < 3; ++i)
        if (PtInRect(&l.button[i], pt))
            return i;
    return -1;
}

void BreakNudge::Paint(HWND hwnd)
{
    PAINTSTRUCT ps;
    HDC dc = BeginPaint(hwnd, &ps);
    RECT client;
    GetClientRect(hwnd, &client);
    HDC mem = CreateCompatibleDC(dc);
    HBITMAP bmp = CreateCompatibleBitmap(dc, client.right, client.bottom);
    HGDIOBJ oldBmp = SelectObject(mem, bmp);

    HBRUSH bg = CreateSolidBrush(kind_ == Kind::Banner ? kBreakCardBg : kBreakBg);
    FillRect(mem, &client, bg);
    DeleteObject(bg);
    if (kind_ == Kind::Banner) {
        HBRUSH frame = CreateSolidBrush(kBreakBorder);
        FrameRect(mem, &client, frame);
        DeleteObject(frame);
    }
    SetBkMode(mem, TRANSPARENT);

    const Spec &spec = SpecFor(kind_);
    const Layout l = MakeLayout(spec, origin_, dpi_);
    HFONT title = MakeFont(spec.title_px, FW_SEMIBOLD, dpi_), msg = MakeFont(spec.msg_px, FW_NORMAL, dpi_);
    const bool banner = kind_ == Kind::Banner;
    const std::wstring heading = LoadStr(banner ? IDS_BREAK_BANNER_TITLE : IDS_BREAK_OVERLAY_TITLE);
    RECT r = l.title;
    HGDIOBJ old = SelectObject(mem, title);
    SetTextColor(mem, kBreakInk);
    DrawTextW(mem, heading.c_str(), -1, &r, spec.align | DT_SINGLELINE | DT_NOPREFIX);
    SelectObject(mem, msg);
    SetTextColor(mem, kBreakInkDim);
    r = l.message;
    DrawTextW(mem, message_.c_str(), -1, &r, spec.align | DT_WORDBREAK | DT_NOPREFIX);
    SelectObject(mem, old);
    DeleteObject(title);
    DeleteObject(msg);

    const unsigned ids[3] = {IDS_BREAK_ACTION_NOW, IDS_BREAK_ACTION_SNOOZE, IDS_BREAK_ACTION_SKIP};
    for (int i = 0; i < 3; ++i)
        BreakDrawButton(mem, l.button[i], LoadStr(ids[i]), i == 0, hot_ == i, dpi_);

    BitBlt(dc, 0, 0, client.right, client.bottom, mem, 0, 0, SRCCOPY);
    SelectObject(mem, oldBmp);
    DeleteObject(bmp);
    DeleteDC(mem);
    EndPaint(hwnd, &ps);
}

LRESULT BreakNudge::Handle(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam)
{
    switch (msg) {
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT:
        Paint(hwnd);
        return 0;
    case WM_MOUSEACTIVATE:
        return MA_NOACTIVATE;
    case WM_MOUSEMOVE: {
        const int hit = HitTest(POINT{static_cast<short>(LOWORD(lparam)), static_cast<short>(HIWORD(lparam))});
        if (!tracking_) {
            TRACKMOUSEEVENT tme = {sizeof(tme), TME_LEAVE, hwnd, 0};
            tracking_ = TrackMouseEvent(&tme) != FALSE;
        }
        if (hit != hot_) {
            hot_ = hit;
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
    }
    case WM_MOUSELEAVE:
        tracking_ = false;
        if (hot_ != -1) {
            hot_ = -1;
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
    case WM_LBUTTONUP: {
        const int hit = HitTest(POINT{static_cast<short>(LOWORD(lparam)), static_cast<short>(HIWORD(lparam))});
        if (hit >= 0 && on_action_) {
            const BreakAction actions[3] = {BreakAction::Now, BreakAction::Snooze, BreakAction::Skip};
            auto cb = on_action_;   // the callback may close this nudge
            cb(actions[hit]);
        }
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

LRESULT CALLBACK BreakNudge::WndProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam)
{
    if (msg == WM_NCCREATE)
        SetWindowLongPtrW(hwnd, GWLP_USERDATA,
                          reinterpret_cast<LONG_PTR>(reinterpret_cast<CREATESTRUCTW *>(lparam)->lpCreateParams));
    auto *self = reinterpret_cast<BreakNudge *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    return self ? self->Handle(hwnd, msg, wparam, lparam) : DefWindowProcW(hwnd, msg, wparam, lparam);
}

} // namespace tmt
