// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "TermPlotWindow.h"

#include <cmath>
#include <cwchar>
#include <vector>

#include "Strings.h"
#include "resource.h"

namespace tmt {
namespace {

const wchar_t kClass[] = L"TmtTermPlotWindow";
const COLORREF kColors[TERM_PLOT_SERIES] = {RGB(0x4F, 0xC3, 0xF7), RGB(0xFF, 0xB7, 0x4D), RGB(0x81, 0xC7, 0x84),
                                            RGB(0xE5, 0x73, 0x73), RGB(0xBA, 0x68, 0xC8), RGB(0xFF, 0xF1, 0x76),
                                            RGB(0x4D, 0xB6, 0xAC), RGB(0xF0, 0x62, 0x92)};

} // namespace

bool TermPlotWindow::Open(HWND owner, const std::wstring &title)
{
    if (hwnd_)
        return true;
    static bool registered = false;
    if (!registered) {
        WNDCLASSW wc = {};
        wc.lpfnWndProc = Proc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hIcon = LoadIconW(wc.hInstance, MAKEINTRESOURCEW(IDI_TMT_APP));
        wc.style = CS_HREDRAW | CS_VREDRAW;
        wc.lpszClassName = kClass;
        if (!RegisterClassW(&wc))
            return false;
        registered = true;
    }
    term_lines_init(&lines_);
    term_plot_ring_init(&ring_);
    int dpi = static_cast<int>(GetDpiForWindow(owner));
    hwnd_ = CreateWindowExW(0, kClass, title.c_str(), WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT,
                            MulDiv(640, dpi, 96), MulDiv(320, dpi, 96), owner, nullptr, GetModuleHandleW(nullptr),
                            this);
    if (!hwnd_)
        return false;
    ShowWindow(hwnd_, SW_SHOWNOACTIVATE);
    return true;
}

void TermPlotWindow::Close()
{
    if (hwnd_)
        DestroyWindow(hwnd_);
    hwnd_ = nullptr;
}

void TermPlotWindow::OnLine(void *ctx, const unsigned char *line, size_t len, int truncated)
{
    TermPlotWindow *self = static_cast<TermPlotWindow *>(ctx);
    double values[TERM_PLOT_SERIES];
    if (truncated)
        return;
    int n = term_plot_parse(reinterpret_cast<const char *>(line), len, values);
    if (n > 0) {
        term_plot_ring_push(&self->ring_, values, n);
        self->dirty_ = true;
    }
}

void TermPlotWindow::Feed(const unsigned char *data, size_t n)
{
    if (hwnd_)
        term_lines_feed(&lines_, data, n, OnLine, this);
}

void TermPlotWindow::Refresh()
{
    if (hwnd_ && dirty_) {
        dirty_ = false;
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

void TermPlotWindow::Paint(HDC dc, const RECT &rc)
{
    HBRUSH back = CreateSolidBrush(RGB(0x1E, 0x1E, 0x1E));
    FillRect(dc, &rc, back);
    DeleteObject(back);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, RGB(0xC8, 0xC8, 0xC8));
    HGDIOBJ old_font = SelectObject(dc, GetStockObject(DEFAULT_GUI_FONT));
    size_t count = term_plot_ring_count(&ring_);
    double lo = 0, hi = 0;
    if (count == 0 || !term_plot_ring_range(&ring_, &lo, &hi)) {
        std::wstring text = LoadStr(IDS_SERIAL_PLOT_EMPTY);
        RECT r = rc;
        DrawTextW(dc, text.c_str(), -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        SelectObject(dc, old_font);
        return;
    }
    if (hi - lo < 1e-12) {   // a flat line still gets a visible band
        hi += 1.0;
        lo -= 1.0;
    }
    int pad = 6, label = 16;
    int left = rc.left + pad, right = rc.right - pad, top = rc.top + label + pad, bottom = rc.bottom - label - pad;
    if (right - left < 8 || bottom - top < 8) {
        SelectObject(dc, old_font);
        return;
    }
    HPEN grid = CreatePen(PS_SOLID, 1, RGB(0x50, 0x50, 0x50));
    HGDIOBJ old_pen = SelectObject(dc, grid);
    MoveToEx(dc, left, top, nullptr);
    LineTo(dc, right, top);
    MoveToEx(dc, left, bottom, nullptr);
    LineTo(dc, right, bottom);
    wchar_t text[64];
    swprintf(text, 64, L"%g", hi);
    TextOutW(dc, left, rc.top + 2, text, static_cast<int>(wcslen(text)));
    swprintf(text, 64, L"%g", lo);
    TextOutW(dc, left, bottom + 2, text, static_cast<int>(wcslen(text)));
    std::vector<POINT> points;
    points.reserve(count);
    for (int series = 0; series < TERM_PLOT_SERIES; series++) {
        HPEN pen = CreatePen(PS_SOLID, 2, kColors[series]);
        SelectObject(dc, pen);
        points.clear();
        // A sample without this series breaks the line there.
        for (size_t i = 0; i <= count; i++) {
            double v = i < count ? term_plot_ring_at(&ring_, i, series) : NAN;
            if (std::isfinite(v)) {
                double x = count > 1 ? static_cast<double>(i) / static_cast<double>(TERM_PLOT_POINTS - 1) : 0.0;
                double y = (v - lo) / (hi - lo);
                points.push_back({left + static_cast<LONG>(x * (right - left)),
                                  bottom - static_cast<LONG>(y * (bottom - top))});
            } else if (!points.empty()) {
                if (points.size() == 1)
                    points.push_back({points[0].x + 1, points[0].y});
                Polyline(dc, points.data(), static_cast<int>(points.size()));
                points.clear();
            }
        }
        SelectObject(dc, grid);
        DeleteObject(pen);
    }
    SelectObject(dc, old_pen);
    DeleteObject(grid);
    SelectObject(dc, old_font);
}

LRESULT CALLBACK TermPlotWindow::Proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    TermPlotWindow *self;
    if (msg == WM_NCCREATE) {
        self = static_cast<TermPlotWindow *>(reinterpret_cast<CREATESTRUCTW *>(lp)->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    } else {
        self = reinterpret_cast<TermPlotWindow *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (!self)
        return DefWindowProcW(hwnd, msg, wp, lp);
    switch (msg) {
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(hwnd, &ps);
        RECT rc;
        GetClientRect(hwnd, &rc);
        // Drawn off screen first, so a fast stream does not flicker.
        HDC mem = CreateCompatibleDC(dc);
        HBITMAP bitmap = CreateCompatibleBitmap(dc, rc.right > 0 ? rc.right : 1, rc.bottom > 0 ? rc.bottom : 1);
        if (mem && bitmap) {
            HGDIOBJ old = SelectObject(mem, bitmap);
            self->Paint(mem, rc);
            BitBlt(dc, 0, 0, rc.right, rc.bottom, mem, 0, 0, SRCCOPY);
            SelectObject(mem, old);
        }
        if (bitmap)
            DeleteObject(bitmap);
        if (mem)
            DeleteDC(mem);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_NCDESTROY:
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
        self->hwnd_ = nullptr;   // closed by the user or with its owner
        break;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

} // namespace tmt
