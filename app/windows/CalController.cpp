// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "CalController.h"

#include "CalConverter.h"
#include "Settings.h"
#include "Strings.h"
#include "resource.h"

#include <algorithm>
#include <cstdint>
#include <cwchar>

extern "C" {
#include "cal_date.h"
#include "cal_text.h"
}

namespace tmt {
namespace {

const wchar_t kTimerClass[] = L"TmtCalTimerWindow";
const UINT_PTR kTimerId = 1;
const wchar_t kFormatValue[] = L"StatusFormat";
const wchar_t kShowTimeValue[] = L"ShowTime";

// A red calendar page with white digits: readable on a light and on a dark taskbar alike.
constexpr unsigned kPageR = 214, kPageG = 48, kPageB = 49;
constexpr unsigned kDigitR = 255, kDigitG = 255, kDigitB = 255;

// Side of the tray icon in pixels: the host's icon when loaded, else the system's small icon.
int TrayIconSize(HICON base)
{
    ICONINFO info = {};
    if (base && GetIconInfo(base, &info)) {
        BITMAP bm = {};
        GetObjectW(info.hbmColor ? info.hbmColor : info.hbmMask, sizeof(bm), &bm);
        if (info.hbmColor)
            DeleteObject(info.hbmColor);
        if (info.hbmMask)
            DeleteObject(info.hbmMask);
        if (bm.bmWidth > 0)
            return bm.bmWidth;
    }
    int size = GetSystemMetrics(SM_CXSMICON);
    return size > 0 ? size : 16;
}

// A top-down 32-bit DIB selected into its own DC.
struct Canvas {
    HDC dc = nullptr;
    HBITMAP bitmap = nullptr;
    HGDIOBJ old = nullptr;
    uint32_t *px = nullptr;
    int w = 0, h = 0;

    bool Create(int width, int height)
    {
        BITMAPINFO bi = {};
        bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
        bi.bmiHeader.biWidth = width;
        bi.bmiHeader.biHeight = -height;
        bi.bmiHeader.biPlanes = 1;
        bi.bmiHeader.biBitCount = 32;
        bi.bmiHeader.biCompression = BI_RGB;
        void *bits = nullptr;
        dc = CreateCompatibleDC(nullptr);
        bitmap = dc ? CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0) : nullptr;
        if (!bitmap || !bits)
            return false;
        old = SelectObject(dc, bitmap);
        px = static_cast<uint32_t *>(bits);
        w = width;
        h = height;
        return true;
    }
    // Hands the bitmap to the caller (who deletes it).
    HBITMAP Detach()
    {
        if (dc && old)
            SelectObject(dc, old);
        old = nullptr;
        HBITMAP out = bitmap;
        bitmap = nullptr;
        return out;
    }
    ~Canvas()
    {
        if (dc && old)
            SelectObject(dc, old);
        if (bitmap)
            DeleteObject(bitmap);
        if (dc)
            DeleteDC(dc);
    }
};

// Coverage (0..255) of pixel (x, y) by a rounded square of side `size` and corner radius r.
unsigned PageCoverage(int x, int y, int size, double r)
{
    int hits = 0;
    for (int sy = 0; sy < 4; sy++) {
        for (int sx = 0; sx < 4; sx++) {
            double px = x + (sx + 0.5) / 4.0, py = y + (sy + 0.5) / 4.0;
            double dx = px < r ? r - px : px > size - r ? px - (size - r) : 0.0;
            double dy = py < r ? r - py : py > size - r ? py - (size - r) : 0.0;
            if (dx * dx + dy * dy <= r * r)
                hits++;
        }
    }
    return static_cast<unsigned>(hits * 255 / 16);
}

// Draws `text` in white on the cleared scratch canvas with a bold font of `height` pixels and
// reports where the ink landed. GDI text carries no alpha: the grey level is the coverage.
bool DrawInk(Canvas &scratch, const std::wstring &text, int height, RECT *ink)
{
    HFONT font = CreateFontW(-height, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                             CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
    if (!font)
        return false;
    std::fill(scratch.px, scratch.px + static_cast<size_t>(scratch.w) * scratch.h, 0u);
    HGDIOBJ old = SelectObject(scratch.dc, font);
    SetBkMode(scratch.dc, TRANSPARENT);
    SetTextColor(scratch.dc, RGB(255, 255, 255));
    TextOutW(scratch.dc, scratch.w / 4, scratch.h / 4, text.c_str(), static_cast<int>(text.size()));
    GdiFlush();
    SelectObject(scratch.dc, old);
    DeleteObject(font);

    RECT box = {scratch.w, scratch.h, -1, -1};
    for (int y = 0; y < scratch.h; y++) {
        for (int x = 0; x < scratch.w; x++) {
            if (((scratch.px[static_cast<size_t>(y) * scratch.w + x] >> 8) & 0xFF) < 32)
                continue;
            box.left = x < box.left ? x : box.left;
            box.top = y < box.top ? y : box.top;
            box.right = x > box.right ? x : box.right;
            box.bottom = y > box.bottom ? y : box.bottom;
        }
    }
    if (box.right < box.left)
        return false;
    box.right++;
    box.bottom++;
    *ink = box;
    return true;
}

// Draws `text` as large as fits in `area` of the icon canvas, centred on its ink.
void DrawFitted(Canvas &icon, Canvas &scratch, const std::wstring &text, const RECT &area)
{
    int area_w = area.right - area.left, area_h = area.bottom - area.top;
    if (text.empty() || area_w <= 0 || area_h <= 0)
        return;
    // Digits are about 0.7 of the font height: start above that and shrink until the ink fits.
    RECT ink = {};
    bool fits = false;
    for (int height = area_h * 3 / 2; height >= 5 && !fits; height--)
        fits = DrawInk(scratch, text, height, &ink) && ink.right - ink.left <= area_w && ink.bottom - ink.top <= area_h;
    if (!fits)
        return;
    int dx = area.left + (area_w - (ink.right - ink.left)) / 2 - ink.left;
    int dy = area.top + (area_h - (ink.bottom - ink.top)) / 2 - ink.top;
    for (int y = ink.top; y < ink.bottom; y++) {
        for (int x = ink.left; x < ink.right; x++) {
            int tx = x + dx, ty = y + dy;
            if (tx < 0 || ty < 0 || tx >= icon.w || ty >= icon.h)
                continue;
            unsigned a = (scratch.px[static_cast<size_t>(y) * scratch.w + x] >> 8) & 0xFF;
            if (!a)
                continue;
            // Straight alpha: mix the digit colour into the opaque page, keep the page's alpha.
            uint32_t &p = icon.px[static_cast<size_t>(ty) * icon.w + tx];
            unsigned pa = p >> 24;
            unsigned r = (kDigitR * a + ((p >> 16) & 0xFF) * (255 - a)) / 255;
            unsigned g = (kDigitG * a + ((p >> 8) & 0xFF) * (255 - a)) / 255;
            unsigned b = (kDigitB * a + (p & 0xFF) * (255 - a)) / 255;
            p = ((pa > a ? pa : a) << 24) | (r << 16) | (g << 8) | b;
        }
    }
}

// The tray icon for a day: a calendar page of `size` pixels with the day number, and the month
// in a smaller line under it when given. nullptr when drawing fails; the caller destroys it.
HICON MakeDayIcon(int size, const std::wstring &day, const std::wstring &month)
{
    Canvas icon, scratch;
    if (size <= 0 || !icon.Create(size, size) || !scratch.Create(size * 3, size * 3))
        return nullptr;
    double radius = size * 0.2;
    for (int y = 0; y < size; y++) {
        for (int x = 0; x < size; x++) {
            unsigned a = PageCoverage(x, y, size, radius);
            icon.px[static_cast<size_t>(y) * size + x] = (a << 24) | (kPageR << 16) | (kPageG << 8) | kPageB;
        }
    }
    int pad = size >= 24 ? 2 : 1;
    if (month.empty()) {
        DrawFitted(icon, scratch, day, RECT{pad, pad, size - pad, size - pad});
    } else {
        int split = size * 60 / 100;
        DrawFitted(icon, scratch, day, RECT{pad, pad, size - pad, split});
        DrawFitted(icon, scratch, month, RECT{pad, split + 1, size - pad, size - pad});
    }
    HBITMAP color = icon.Detach();
    HBITMAP mask = CreateBitmap(size, size, 1, 1, nullptr);   // alpha decides; the mask is ignored
    ICONINFO info = {};
    info.fIcon = TRUE;
    info.hbmColor = color;
    info.hbmMask = mask;
    HICON out = mask ? CreateIconIndirect(&info) : nullptr;
    DeleteObject(color);
    if (mask)
        DeleteObject(mask);
    return out;
}

DWORD ReadDword(HKEY key, const wchar_t *name, DWORD fallback)
{
    DWORD value = 0, size = sizeof(value), type = 0;
    if (RegQueryValueExW(key, name, nullptr, &type, reinterpret_cast<BYTE *>(&value), &size) != ERROR_SUCCESS ||
        type != REG_DWORD)
        return fallback;
    return value;
}

void WriteDword(HKEY key, const wchar_t *name, DWORD value)
{
    RegSetValueExW(key, name, 0, REG_DWORD, reinterpret_cast<const BYTE *>(&value), sizeof(value));
}

} // namespace

CalController::CalController(const std::wstring &product_id) : subkey_(RegistrySubkey(product_id, TMT_IS_BETA != 0)) {}

LRESULT CALLBACK CalController::TimerProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam)
{
    if (msg == WM_TIMER && wparam == kTimerId) {
        auto *self = reinterpret_cast<CalController *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (self)
            self->Refresh();
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wparam, lparam);
}

bool CalController::Create(ModuleHost *host, HWND window)
{
    host_ = host;
    window_ = window;
    HINSTANCE instance = GetModuleHandleW(nullptr);
    WNDCLASSW wc = {};
    wc.lpfnWndProc = TimerProc;
    wc.hInstance = instance;
    wc.lpszClassName = kTimerClass;
    if (!RegisterClassW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
        return false;
    timer_window_ = CreateWindowExW(0, kTimerClass, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, instance, nullptr);
    if (!timer_window_)
        return false;
    SetWindowLongPtrW(timer_window_, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
    LoadSettings();
    started_ = true;
    Refresh();
    return true;
}

void CalController::Shutdown()
{
    started_ = false;
    popup_.Close();
    if (timer_window_) {
        KillTimer(timer_window_, kTimerId);
        DestroyWindow(timer_window_);
        timer_window_ = nullptr;
    }
    host_ = nullptr;
    if (icon_) {
        DestroyIcon(icon_);
        icon_ = nullptr;
    }
}

void CalController::LoadSettings()
{
    format_ = CAL_STATUS_BOTH;
    show_time_ = false;
    HKEY key;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, subkey_.c_str(), 0, KEY_READ, &key) != ERROR_SUCCESS)
        return;
    DWORD format = ReadDword(key, kFormatValue, CAL_STATUS_BOTH);
    format_ = format > CAL_STATUS_ICON ? CAL_STATUS_BOTH : static_cast<int>(format);
    show_time_ = ReadDword(key, kShowTimeValue, 0) != 0;
    RegCloseKey(key);
}

void CalController::SaveSettings() const
{
    HKEY key;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, subkey_.c_str(), 0, nullptr, 0, KEY_WRITE, nullptr, &key, nullptr) !=
        ERROR_SUCCESS)
        return;
    WriteDword(key, kFormatValue, static_cast<DWORD>(format_));
    WriteDword(key, kShowTimeValue, show_time_ ? 1 : 0);
    RegCloseKey(key);
}

bool CalController::ShowsTime() const
{
    return format_ != CAL_STATUS_ICON && show_time_;
}

void CalController::ScheduleTimer()
{
    if (timer_window_)
        SetTimer(timer_window_, kTimerId, CalMsUntilRefresh(ShowsTime()), nullptr);   // replaces the pending one
}

// The tray has no text area: the status title (the macOS menu bar text) goes on the first
// tooltip line, then the solar and lunar date with the can chi of the year.
void CalController::Refresh()
{
    if (!started_)
        return;
    long jdn = CalLocalJdn();
    std::wstring title = CalStatusText(jdn, format_, ShowsTime() ? CalLocalHhmm() : std::wstring());
    std::wstring text = CalDescription(jdn);
    if (!title.empty() && title != text)
        text = title + L"\n" + text;
    ScheduleTimer();
    popup_.Refresh();

    // The number in the icon: only redrawn when it changes (a new day, format or icon size).
    int y = 0, m = 0, d = 0;
    cal_ymd(jdn, &y, &m, &d);
    CalLunar lunar = {};
    bool have_lunar = cal_solar_to_lunar(jdn, &lunar) == 0;
    int px = TrayIconSize(host_ ? host_->BaseIcon() : nullptr);
    char day[CAL_ICON_TEXT_MAX], month[CAL_ICON_TEXT_MAX];
    cal_text_icon(format_, d, have_lunar ? 1 : 0, lunar.day, lunar.month, px, day, month);
    if (icon_day_ != day || icon_month_ != month || icon_px_ != px) {
        icon_day_ = day;
        icon_month_ = month;
        icon_px_ = px;
        if (icon_) {
            DestroyIcon(icon_);
            icon_ = nullptr;
        }
        if (host_)
            host_->IconChanged();
    }

    if (text == tooltip_)
        return;
    tooltip_ = text;
    if (host_)
        host_->TooltipChanged();
}

HICON CalController::TrayIcon()
{
    if (!started_ || icon_day_.empty())
        return nullptr;   // "Icon only": the app icon
    if (!icon_)
        icon_ = MakeDayIcon(icon_px_, Utf8ToWide(icon_day_.c_str()), Utf8ToWide(icon_month_.c_str()));
    return icon_;
}

// The host loaded its icon again (Explorer restarted, maybe at another DPI): choose the texts
// for the new size on the next refresh and redraw.
void CalController::OnIconReset()
{
    if (icon_) {
        DestroyIcon(icon_);
        icon_ = nullptr;
    }
    icon_px_ = 0;
    if (timer_window_)
        SetTimer(timer_window_, kTimerId, 1, nullptr);   // after the host swapped its icon
}

bool CalController::Tooltip(wchar_t *out, size_t capacity)
{
    if (!started_ || tooltip_.empty() || capacity == 0)
        return false;
    // szTip is short: cut on a word or line boundary, never inside a surrogate pair.
    static_assert(sizeof(wchar_t) == sizeof(uint16_t), "UTF-16 wchar_t");
    size_t n = cal_text_fit_utf16(reinterpret_cast<const uint16_t *>(tooltip_.c_str()), tooltip_.size(), capacity);
    wmemcpy(out, tooltip_.c_str(), n);
    out[n] = L'\0';
    return true;
}

std::vector<MenuEntry> CalController::MenuEntries()
{
    std::vector<MenuEntry> rows;
    rows.push_back(MenuEntry::MakeItem(IDM_CAL_TODAY, LoadStr(IDS_CAL_OPEN)));
    std::vector<MenuEntry> formats;
    for (int i = 0; i <= CAL_STATUS_ICON; i++)
        formats.push_back(MenuEntry::MakeItem(IDM_CAL_FORMAT_BASE + i, LoadStr(IDS_CAL_FORMAT_0 + i), format_ == i));
    rows.push_back(MenuEntry::MakeSubmenu(LoadStr(IDS_CAL_SETTINGS_FORMAT), std::move(formats)));
    rows.push_back(MenuEntry::MakeItem(IDM_CAL_SHOW_TIME, LoadStr(IDS_CAL_SETTINGS_SHOW_TIME), show_time_,
                                       format_ == CAL_STATUS_ICON));
    rows.push_back(MenuEntry::MakeSeparator());
    return rows;
}

void CalController::OnCommand(UINT id)
{
    if (id == IDM_CAL_TODAY) {
        popup_.Open(window_);
    } else if (id >= IDM_CAL_FORMAT_BASE && id <= IDM_CAL_FORMAT_BASE + CAL_STATUS_ICON) {
        format_ = static_cast<int>(id - IDM_CAL_FORMAT_BASE);
        SaveSettings();
        Refresh();
    } else if (id == IDM_CAL_SHOW_TIME) {
        show_time_ = !show_time_;
        SaveSettings();
        Refresh();
    }
}

bool CalController::OnTrayClick()
{
    if (!started_)
        return false;
    popup_.Toggle(window_);
    return true;
}

// Timers do not run during sleep: the day may have changed meanwhile.
void CalController::OnResume()
{
    Refresh();
}

// A new clock or time zone moves the local day and the next midnight: refresh and reschedule.
void CalController::OnTimeChange()
{
    Refresh();
}

} // namespace tmt
