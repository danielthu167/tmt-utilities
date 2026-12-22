// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "CamController.h"
#include "HubLink.h"
#include "Settings.h"
#include "Strings.h"
#include "resource.h"
extern "C" {
#include "cam_platform.h"
}

#include <cwchar>
#include <string>

namespace tmt {
namespace {
constexpr wchar_t kToastClass[] = L"TMTCamToast";
constexpr wchar_t kNotifyValue[] = L"NotifyOnUse";
constexpr UINT_PTR kToastTimer = 1;
constexpr UINT kToastMs = 6000;
constexpr int kToastWidth = 320;   // at 96 DPI
constexpr int kToastPad = 14;
constexpr int kToastMargin = 12;
constexpr COLORREF kInUseDot = RGB(232, 17, 35);
constexpr COLORREF kBlockedDot = RGB(255, 185, 0);

const std::wstring &Subkey()
{
    static const std::wstring key = RegistrySubkey(TMT_PRODUCT_ID_W, TMT_IS_BETA != 0);
    return key;
}

// The toast's fonts (the system message font, the title in bold) for `dpi`; the caller deletes them.
void ToastFonts(UINT dpi, HFONT *title, HFONT *body)
{
    NONCLIENTMETRICSW metrics = {};
    metrics.cbSize = sizeof(metrics);
    if (!SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0, dpi))
        SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0);
    *body = CreateFontIndirectW(&metrics.lfMessageFont);
    metrics.lfMessageFont.lfWeight = FW_BOLD;
    *title = CreateFontIndirectW(&metrics.lfMessageFont);
}

// Lays out the title and body inside a toast `width` wide; returns the toast's height.
int ToastLayout(HDC dc, UINT dpi, int width, HFONT title_font, HFONT body_font, RECT *title, RECT *body)
{
    int pad = MulDiv(kToastPad, static_cast<int>(dpi), 96);
    std::wstring title_text = LoadStr(IDS_CAM_NOTIFY_TITLE);
    std::wstring body_text = LoadStr(IDS_CAM_NOTIFY_BODY);
    *title = { pad, pad, width - pad, pad };
    HGDIOBJ old = SelectObject(dc, title_font);
    DrawTextW(dc, title_text.c_str(), -1, title, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
    title->right = width - pad;
    *body = { pad, title->bottom + pad / 3, width - pad, title->bottom + pad / 3 };
    SelectObject(dc, body_font);
    DrawTextW(dc, body_text.c_str(), -1, body, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
    body->right = width - pad;
    SelectObject(dc, old);
    return body->bottom + pad;
}
}

bool CamController::Create(ModuleHost *host, HWND)
{
    host_ = host;
    LoadSettings();
    if (cam_platform_start(Changed, this) != 0)
        return false;
    started_ = true;
    WNDCLASSW wc = {};
    wc.lpfnWndProc = ToastProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = kToastClass;
    RegisterClassW(&wc);
    // A camera already on at launch is not news.
    Refresh(false);
    HubLink::SetModuleState(in_use_ ? HUB_STATE_CAM_IN_USE : HUB_STATE_CAM_IDLE);
    return true;
}
void CamController::Shutdown()
{
    HideToast();
    if (started_) {
        cam_platform_stop();
        started_ = false;
    }
    host_ = nullptr;
}
void CamController::Changed(void *ctx)
{
    static_cast<CamController *>(ctx)->Refresh(true);
}
// Re-reads the state; the tooltip and the icon change only when it did.
void CamController::Refresh(bool notify)
{
    bool in_use = cam_platform_in_use() != 0;
    bool blocked = cam_platform_is_blocked() != 0;
    bool has_camera = cam_platform_has_camera() != 0;
    if (in_use == in_use_ && blocked == blocked_ && has_camera == has_camera_)
        return;
    bool turned_on = in_use && !in_use_;
    in_use_ = in_use;
    blocked_ = blocked;
    has_camera_ = has_camera;
    // What the Hub shows on its own icon, as on macOS.
    HubLink::SetModuleState(in_use ? HUB_STATE_CAM_IN_USE : HUB_STATE_CAM_IDLE);
    if (turned_on && notify && notify_)
        ShowToast();
    else if (!in_use)
        HideToast();
    if (host_) {
        host_->TooltipChanged();
        host_->IconChanged();
    }
}
HICON CamController::TrayIcon()
{
    if (!host_ || (!in_use_ && !blocked_))
        return nullptr;
    return badge_.Get(host_->BaseIcon(), in_use_ ? kInUseDot : kBlockedDot);
}
bool CamController::Tooltip(wchar_t *out, size_t capacity)
{
    if (!out || capacity == 0)
        return false;
    unsigned id = !cam_platform_has_camera() ? IDS_CAM_TOOLTIP_NONE
        : cam_platform_is_blocked() ? IDS_CAM_TOOLTIP_BLOCKED
        : cam_platform_in_use() ? IDS_CAM_TOOLTIP_IN_USE : IDS_CAM_TOOLTIP_IDLE;
    std::wcsncpy(out, LoadStr(id).c_str(), capacity - 1);
    out[capacity - 1] = L'\0';
    return true;
}
std::vector<MenuEntry> CamController::MenuEntries()
{
    return { MenuEntry::MakeItem(IDM_CAM_TOGGLE_BLOCK, LoadStr(IDS_CAM_MENU_BLOCK),
                                 cam_platform_is_blocked() != 0, cam_platform_can_block() == 0),
             MenuEntry::MakeItem(IDM_CAM_NOTIFY, LoadStr(IDS_CAM_MENU_NOTIFY), notify_) };
}
void CamController::OnCommand(UINT id)
{
    if (id == IDM_CAM_TOGGLE_BLOCK) {
        cam_platform_set_blocked(!cam_platform_is_blocked());
        Refresh(false);
    } else if (id == IDM_CAM_NOTIFY) {
        notify_ = !notify_;
        SaveSettings();
        if (!notify_)
            HideToast();
    }
}

// A small no-activate popup above the tray: the tray icon is the host's, so its balloon is not
// ours to use. It closes on click or after a few seconds.
void CamController::ShowToast()
{
    HideToast();
    POINT origin = {};
    HMONITOR monitor = MonitorFromPoint(origin, MONITOR_DEFAULTTOPRIMARY);
    MONITORINFO info = {};
    info.cbSize = sizeof(info);
    if (!GetMonitorInfoW(monitor, &info))
        return;
    toast_ = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, kToastClass, L"",
                             WS_POPUP | WS_BORDER, 0, 0, 0, 0, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (!toast_)
        return;
    UINT dpi = GetDpiForWindow(toast_);
    if (dpi == 0)
        dpi = 96;
    int width = MulDiv(kToastWidth, static_cast<int>(dpi), 96);
    int margin = MulDiv(kToastMargin, static_cast<int>(dpi), 96);
    HFONT title_font = nullptr, body_font = nullptr;
    ToastFonts(dpi, &title_font, &body_font);
    RECT title = {}, body = {};
    HDC dc = GetDC(toast_);
    int height = ToastLayout(dc, dpi, width, title_font, body_font, &title, &body);
    ReleaseDC(toast_, dc);
    DeleteObject(title_font);
    DeleteObject(body_font);
    RECT frame = { 0, 0, width, height };
    AdjustWindowRectExForDpi(&frame, WS_POPUP | WS_BORDER, FALSE, WS_EX_TOPMOST | WS_EX_TOOLWINDOW, dpi);
    int w = frame.right - frame.left, h = frame.bottom - frame.top;
    SetWindowPos(toast_, HWND_TOPMOST, info.rcWork.right - w - margin, info.rcWork.bottom - h - margin, w, h,
                 SWP_NOACTIVATE);
    ShowWindow(toast_, SW_SHOWNOACTIVATE);
    SetTimer(toast_, kToastTimer, kToastMs, nullptr);
}
void CamController::HideToast()
{
    if (toast_) {
        KillTimer(toast_, kToastTimer);
        DestroyWindow(toast_);
        toast_ = nullptr;
    }
}
LRESULT CALLBACK CamController::ToastProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam)
{
    switch (message) {
    case WM_MOUSEACTIVATE:
        return MA_NOACTIVATE;
    case WM_LBUTTONUP:
    case WM_TIMER:
        // Hidden, not destroyed: the controller owns the handle and destroys it on the next
        // show or on shutdown.
        KillTimer(window, kToastTimer);
        ShowWindow(window, SW_HIDE);
        return 0;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(window, &ps);
        RECT client;
        GetClientRect(window, &client);
        FillRect(dc, &client, GetSysColorBrush(COLOR_WINDOW));
        UINT dpi = GetDpiForWindow(window);
        if (dpi == 0)
            dpi = 96;
        HFONT title_font = nullptr, body_font = nullptr;
        ToastFonts(dpi, &title_font, &body_font);
        RECT title = {}, body = {};
        ToastLayout(dc, dpi, client.right, title_font, body_font, &title, &body);
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, GetSysColor(COLOR_WINDOWTEXT));
        HGDIOBJ old = SelectObject(dc, title_font);
        DrawTextW(dc, LoadStr(IDS_CAM_NOTIFY_TITLE).c_str(), -1, &title, DT_WORDBREAK | DT_NOPREFIX);
        SelectObject(dc, body_font);
        DrawTextW(dc, LoadStr(IDS_CAM_NOTIFY_BODY).c_str(), -1, &body, DT_WORDBREAK | DT_NOPREFIX);
        SelectObject(dc, old);
        DeleteObject(title_font);
        DeleteObject(body_font);
        EndPaint(window, &ps);
        return 0;
    }
    }
    return DefWindowProcW(window, message, wparam, lparam);
}

void CamController::LoadSettings()
{
    notify_ = false;   // off by default, as on macOS
    HKEY key;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, Subkey().c_str(), 0, KEY_READ, &key) != ERROR_SUCCESS)
        return;
    DWORD value = 0, size = sizeof(value), type = 0;
    if (RegQueryValueExW(key, kNotifyValue, nullptr, &type, reinterpret_cast<BYTE *>(&value), &size) ==
            ERROR_SUCCESS && type == REG_DWORD)
        notify_ = value != 0;
    RegCloseKey(key);
}
void CamController::SaveSettings() const
{
    HKEY key;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, Subkey().c_str(), 0, nullptr, 0, KEY_WRITE, nullptr, &key, nullptr) !=
        ERROR_SUCCESS)
        return;
    DWORD value = notify_ ? 1 : 0;
    RegSetValueExW(key, kNotifyValue, 0, REG_DWORD, reinterpret_cast<const BYTE *>(&value), sizeof(value));
    RegCloseKey(key);
}
}
