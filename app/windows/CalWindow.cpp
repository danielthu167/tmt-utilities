// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "CalWindow.h"

#include <algorithm>
#include <string>

#include "CalConverter.h"
#include "CalDetail.h"
#include "CalGrid.h"
#include "Strings.h"
#include "resource.h"

extern "C" {
#include "cal_date.h"
#include "cal_lunar.h"
}

namespace tmt {
namespace {

const wchar_t kClassName[] = L"TMTCalPopup";
constexpr ULONGLONG kReopenGuardMs = 300;

enum Control {
    ID_PREV_YEAR = 101, ID_PREV_MONTH, ID_NEXT_MONTH, ID_NEXT_YEAR, ID_TODAY,
    ID_TO_LUNAR = 110, ID_TO_SOLAR,
    ID_DAY = 120, ID_MONTH, ID_YEAR, ID_LEAP, ID_SHOW,
};

// 96-dpi layout of the 336 px wide client area.
constexpr int kWidth = 336, kHeight = 570, kPad = 7;
constexpr RECT kTitle = {71, 6, 265, 32};
constexpr RECT kGrid = {kPad, 38, kWidth - kPad, 270};
constexpr RECT kDetail = {kPad, 278, 252, 392};
constexpr RECT kConvTitle = {kPad, 398, kWidth - kPad, 416};
constexpr RECT kResult = {kPad, 496, kWidth - kPad, 532};

} // namespace

struct CalWindow::Impl {
    HWND hwnd = nullptr;
    HWND owner = nullptr;
    HWND ctl[ID_SHOW + 1] = {};
    HFONT big = nullptr, small_font = nullptr, text = nullptr, bold = nullptr;
    int dpi = 96;
    bool closing = false;
    ULONGLONG deactivated_at = 0;
    bool to_lunar = true;   // converter direction: solar -> lunar
    CalGridState grid;
    CalConversion conv;

    int S(int v) const { return MulDiv(v, dpi, 96); }
    RECT Scaled(const RECT &r) const { return RECT{S(r.left), S(r.top), S(r.right), S(r.bottom)}; }

    void Create();
    void Destroy();
    HWND Add(int id, const wchar_t *cls, const std::wstring &caption, DWORD style, int x, int y, int w, int h);
    void Position(HWND owner_window);
    void StepMonth(int delta);
    void Select(long jdn);
    void SyncConverter();
    void Recompute();
    void OnCommand(int id, int code);
    void Paint();
    LRESULT Handle(UINT msg, WPARAM wparam, LPARAM lparam);
    static LRESULT CALLBACK Proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam);
};

namespace {

HFONT MakeFont(int px, int weight, int dpi)
{
    return CreateFontW(-MulDiv(px, dpi, 96), 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                       OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                       DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
}

void SetupToday(CalGridState &g)
{
    g.today = CalLocalJdn();
    g.selected = g.today;
    cal_ymd(g.today, &g.year, &g.month, nullptr);
    g.first_weekday = CalGridLocaleFirstWeekday();
}

} // namespace

HWND CalWindow::Impl::Add(int id, const wchar_t *cls, const std::wstring &caption, DWORD style, int x, int y,
                          int w, int h)
{
    HWND c = CreateWindowExW(0, cls, caption.c_str(), WS_CHILD | WS_VISIBLE | style, S(x), S(y), S(w), S(h),
                             hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), GetModuleHandleW(nullptr),
                             nullptr);
    SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(text), TRUE);
    ctl[id] = c;
    return c;
}

void CalWindow::Impl::Create()
{
    static bool registered = false;
    if (!registered) {
        WNDCLASSW wc = {};
        wc.lpfnWndProc = &Impl::Proc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hbrBackground = GetSysColorBrush(COLOR_WINDOW);
        wc.lpszClassName = kClassName;
        registered = RegisterClassW(&wc) != 0;
    }
    HDC screen = GetDC(nullptr);
    dpi = GetDeviceCaps(screen, LOGPIXELSX);
    ReleaseDC(nullptr, screen);
    big = MakeFont(15, FW_SEMIBOLD, dpi);
    small_font = MakeFont(10, FW_NORMAL, dpi);
    text = MakeFont(13, FW_NORMAL, dpi);
    bold = MakeFont(14, FW_SEMIBOLD, dpi);
    SetupToday(grid);

    RECT frame = {0, 0, S(kWidth), S(kHeight)};
    AdjustWindowRectEx(&frame, WS_POPUP | WS_BORDER, FALSE, WS_EX_TOPMOST | WS_EX_TOOLWINDOW);
    hwnd = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, kClassName, L"", WS_POPUP | WS_BORDER, 0, 0,
                           frame.right - frame.left, frame.bottom - frame.top, owner, nullptr,
                           GetModuleHandleW(nullptr), this);
    if (!hwnd)
        return;
    const DWORD push = BS_PUSHBUTTON | WS_TABSTOP;
    Add(ID_PREV_YEAR, L"BUTTON", L"«", push, kPad, 6, 30, 26);
    Add(ID_PREV_MONTH, L"BUTTON", L"‹", push, kPad + 32, 6, 30, 26);
    Add(ID_NEXT_MONTH, L"BUTTON", L"›", push, kWidth - kPad - 62, 6, 30, 26);
    Add(ID_NEXT_YEAR, L"BUTTON", L"»", push, kWidth - kPad - 30, 6, 30, 26);
    Add(ID_TODAY, L"BUTTON", LoadStr(IDS_CAL_NAV_TODAY), push, 259, 282, 70, 26);
    const DWORD radio = BS_AUTORADIOBUTTON | BS_PUSHLIKE | WS_TABSTOP;
    Add(ID_TO_LUNAR, L"BUTTON", LoadStr(IDS_CAL_CONVERT_TO_LUNAR), radio, kPad, 420, 158, 26);
    Add(ID_TO_SOLAR, L"BUTTON", LoadStr(IDS_CAL_CONVERT_TO_SOLAR), radio, kPad + 164, 420, 158, 26);
    const DWORD edit = ES_NUMBER | ES_CENTER | WS_BORDER | WS_TABSTOP;
    Add(ID_DAY, L"EDIT", L"", edit, kPad, 468, 60, 24);
    Add(ID_MONTH, L"EDIT", L"", edit, kPad + 68, 468, 60, 24);
    Add(ID_YEAR, L"EDIT", L"", edit, kPad + 136, 468, 70, 24);
    for (int id = ID_DAY; id <= ID_YEAR; id++)
        SendMessageW(ctl[id], EM_LIMITTEXT, id == ID_YEAR ? 4 : 2, 0);
    Add(ID_LEAP, L"BUTTON", LoadStr(IDS_CAL_CONVERT_LEAP), BS_AUTOCHECKBOX | WS_TABSTOP, 222, 468, 107, 24);
    Add(ID_SHOW, L"BUTTON", LoadStr(IDS_CAL_CONVERT_SHOW), push, kPad, 536, 180, 26);
    SendMessageW(ctl[ID_TO_LUNAR], BM_SETCHECK, BST_CHECKED, 0);
    SyncConverter();
}

void CalWindow::Impl::Destroy()
{
    if (hwnd) {
        closing = true;
        DestroyWindow(hwnd);   // WM_NCDESTROY clears hwnd and frees the fonts
    }
}

void CalWindow::Impl::Position(HWND)
{
    POINT cursor;
    GetCursorPos(&cursor);
    MONITORINFO mi = {sizeof(mi)};
    GetMonitorInfoW(MonitorFromPoint(cursor, MONITOR_DEFAULTTONEAREST), &mi);
    RECT wr;
    GetWindowRect(hwnd, &wr);
    const int w = wr.right - wr.left, h = wr.bottom - wr.top, gap = S(8);
    const RECT &work = mi.rcWork;
    int x = cursor.x - w / 2;
    // The tray sits at a screen edge: open away from it.
    int y = cursor.y > (work.top + work.bottom) / 2 ? cursor.y - h - gap : cursor.y + gap;
    x = std::max<int>(work.left, std::min<int>(x, work.right - w));
    y = std::max<int>(work.top, std::min<int>(y, work.bottom - h));
    SetWindowPos(hwnd, HWND_TOPMOST, x, y, w, h, SWP_NOACTIVATE);
}

void CalWindow::Impl::StepMonth(int delta)
{
    long index = static_cast<long>(grid.year) * 12 + (grid.month - 1) + delta;
    long lo = static_cast<long>(CAL_MIN_YEAR) * 12, hi = static_cast<long>(CAL_MAX_YEAR) * 12 + 11;
    index = index < lo ? lo : index > hi ? hi : index;
    grid.year = static_cast<int>(index / 12);
    grid.month = static_cast<int>(index % 12) + 1;
    InvalidateRect(hwnd, nullptr, FALSE);
}

void CalWindow::Impl::Select(long jdn)
{
    grid.selected = jdn;
    int y = 0, m = 0;
    cal_ymd(jdn, &y, &m, nullptr);
    if (y >= CAL_MIN_YEAR && y <= CAL_MAX_YEAR && (y != grid.year || m != grid.month)) {
        grid.year = y;
        grid.month = m;
    }
    SyncConverter();
    InvalidateRect(hwnd, nullptr, FALSE);
}

// Fills the converter inputs from the selected day (solar or lunar per direction).
void CalWindow::Impl::SyncConverter()
{
    int d = 0, m = 0, y = 0, leap = 0;
    if (to_lunar) {
        cal_ymd(grid.selected, &y, &m, &d);
    } else {
        CalLunar l;
        if (cal_solar_to_lunar(grid.selected, &l) == 0) {
            d = l.day; m = l.month; y = l.year; leap = l.leap;
        }
    }
    SetDlgItemInt(hwnd, ID_DAY, d, FALSE);
    SetDlgItemInt(hwnd, ID_MONTH, m, FALSE);
    SetDlgItemInt(hwnd, ID_YEAR, y, FALSE);
    SendMessageW(ctl[ID_LEAP], BM_SETCHECK, leap ? BST_CHECKED : BST_UNCHECKED, 0);
    EnableWindow(ctl[ID_LEAP], !to_lunar);
    Recompute();
}

void CalWindow::Impl::Recompute()
{
    BOOL ok = FALSE;
    int d = static_cast<int>(GetDlgItemInt(hwnd, ID_DAY, &ok, FALSE));
    int m = static_cast<int>(GetDlgItemInt(hwnd, ID_MONTH, &ok, FALSE));
    int y = static_cast<int>(GetDlgItemInt(hwnd, ID_YEAR, &ok, FALSE));
    conv = CalConversion();
    if (to_lunar) {
        if (y >= 1 && cal_days_in_month(y, m) >= d && d >= 1)
            conv = CalSolarToLunar(cal_jdn(y, m, d));
        else
            conv.text = LoadStr(IDS_CAL_CONVERT_NONE);
    } else {
        CalLunar l = {y, m, d, SendMessageW(ctl[ID_LEAP], BM_GETCHECK, 0, 0) == BST_CHECKED ? 1 : 0};
        conv = CalLunarToSolar(l);
    }
    EnableWindow(ctl[ID_SHOW], conv.valid);
    RECT r = Scaled(kResult);
    InvalidateRect(hwnd, &r, TRUE);
}

void CalWindow::Impl::OnCommand(int id, int code)
{
    switch (id) {
    case ID_PREV_YEAR: StepMonth(-12); break;
    case ID_PREV_MONTH: StepMonth(-1); break;
    case ID_NEXT_MONTH: StepMonth(1); break;
    case ID_NEXT_YEAR: StepMonth(12); break;
    case ID_TODAY:
        grid.today = CalLocalJdn();
        Select(grid.today);
        break;
    case ID_TO_LUNAR:
    case ID_TO_SOLAR:
        if (code == BN_CLICKED) {
            to_lunar = id == ID_TO_LUNAR;
            SyncConverter();
        }
        break;
    case ID_DAY:
    case ID_MONTH:
    case ID_YEAR:
        if (code == EN_CHANGE)
            Recompute();
        break;
    case ID_LEAP:
        Recompute();
        break;
    case ID_SHOW:
        if (conv.valid)
            Select(conv.jdn);
        break;
    default:
        break;
    }
}

void CalWindow::Impl::Paint()
{
    PAINTSTRUCT ps;
    HDC dc = BeginPaint(hwnd, &ps);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, GetSysColor(COLOR_WINDOWTEXT));

    SelectObject(dc, bold);
    RECT title = Scaled(kTitle);
    std::wstring head = CalMonthTitle(grid.year, grid.month);
    DrawTextW(dc, head.c_str(), static_cast<int>(head.size()), &title, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

    RECT area = Scaled(kGrid);
    CalGridPaint(dc, area, grid, big, small_font, dpi);

    SelectObject(dc, text);
    RECT detail = Scaled(kDetail);
    CalDetailPaint(dc, detail, grid.selected);

    SelectObject(dc, bold);
    std::wstring conv_title = LoadStr(IDS_CAL_CONVERT_TITLE);
    RECT ct = Scaled(kConvTitle);
    DrawTextW(dc, conv_title.c_str(), static_cast<int>(conv_title.size()), &ct, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    SelectObject(dc, small_font);
    SetTextColor(dc, GetSysColor(COLOR_GRAYTEXT));
    const unsigned labels[3] = {IDS_CAL_CONVERT_DAY, IDS_CAL_CONVERT_MONTH, IDS_CAL_CONVERT_YEAR};
    const int xs[3] = {kPad, kPad + 68, kPad + 136};
    for (int i = 0; i < 3; i++) {
        std::wstring t = LoadStr(labels[i]);
        RECT r = {S(xs[i]), S(450), S(xs[i] + 70), S(466)};
        DrawTextW(dc, t.c_str(), static_cast<int>(t.size()), &r, DT_LEFT | DT_BOTTOM | DT_SINGLELINE);
    }

    SelectObject(dc, text);
    SetTextColor(dc, GetSysColor(conv.valid ? COLOR_WINDOWTEXT : COLOR_GRAYTEXT));
    RECT res = Scaled(kResult);
    DrawTextW(dc, conv.text.c_str(), static_cast<int>(conv.text.size()), &res, DT_LEFT | DT_TOP | DT_WORDBREAK);
    EndPaint(hwnd, &ps);
}

LRESULT CalWindow::Impl::Handle(UINT msg, WPARAM wparam, LPARAM lparam)
{
    switch (msg) {
    case WM_PAINT:
        Paint();
        return 0;
    case WM_COMMAND:
        OnCommand(LOWORD(wparam), HIWORD(wparam));
        return 0;
    case WM_LBUTTONDOWN: {
        RECT area = Scaled(kGrid);
        POINT pt = {static_cast<short>(LOWORD(lparam)), static_cast<short>(HIWORD(lparam))};
        long jdn = CalGridHit(area, grid, pt, dpi);
        if (jdn >= 0)
            Select(jdn);
        return 0;
    }
    case WM_ACTIVATE:
        if (LOWORD(wparam) == WA_INACTIVE && !closing) {
            deactivated_at = GetTickCount64();
            closing = true;
            DestroyWindow(hwnd);
        }
        return 0;
    case WM_NCDESTROY: {
        HWND self_hwnd = hwnd;
        hwnd = nullptr;
        HFONT fonts[] = {big, small_font, text, bold};
        for (HFONT f : fonts)
            if (f)
                DeleteObject(f);
        big = small_font = text = bold = nullptr;
        return DefWindowProcW(self_hwnd, msg, wparam, lparam);
    }
    default:
        break;
    }
    return DefWindowProcW(hwnd, msg, wparam, lparam);
}

LRESULT CALLBACK CalWindow::Impl::Proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam)
{
    Impl *self = reinterpret_cast<Impl *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        self = static_cast<Impl *>(reinterpret_cast<CREATESTRUCTW *>(lparam)->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->hwnd = hwnd;
    }
    if (!self)
        return DefWindowProcW(hwnd, msg, wparam, lparam);
    LRESULT r = self->Handle(msg, wparam, lparam);
    if (msg == WM_NCDESTROY)
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
    return r;
}

CalWindow::CalWindow() : impl_(new Impl) {}

CalWindow::~CalWindow()
{
    Close();
}

bool CalWindow::IsOpen() const
{
    return impl_->hwnd != nullptr;
}

void CalWindow::Open(HWND owner)
{
    if (impl_->hwnd) {
        SetForegroundWindow(impl_->hwnd);
        return;
    }
    impl_->owner = owner;
    impl_->closing = false;
    impl_->Create();
    if (!impl_->hwnd)
        return;
    impl_->Position(owner);
    ShowWindow(impl_->hwnd, SW_SHOW);
    SetForegroundWindow(impl_->hwnd);
}

bool CalWindow::Toggle(HWND owner)
{
    if (impl_->hwnd) {
        Close();
        return false;
    }
    if (impl_->deactivated_at && GetTickCount64() - impl_->deactivated_at < kReopenGuardMs)
        return false;
    Open(owner);
    return impl_->hwnd != nullptr;
}

void CalWindow::Close()
{
    impl_->deactivated_at = 0;
    impl_->Destroy();
}

void CalWindow::Refresh()
{
    if (!impl_->hwnd)
        return;
    impl_->grid.today = CalLocalJdn();
    InvalidateRect(impl_->hwnd, nullptr, FALSE);
}

} // namespace tmt
