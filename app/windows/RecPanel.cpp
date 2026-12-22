// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "RecPanel.h"

#include "Strings.h"
#include "resource.h"

namespace tmt {
namespace {

constexpr wchar_t kClass[] = L"TMTRecPanel";
enum { kIdScreen = 100, kIdWindow, kIdArea, kIdSystemAudio, kIdMicrophone, kIdRecord, kIdClose };

// Layout at 96 dpi.
constexpr int kMargin = 12, kGap = 6;
constexpr int kModeWidth = 104, kRowHeight = 30, kTextHeight = 22;
constexpr int kClientWidth = 2 * kMargin + 3 * kModeWidth + 2 * kGap;
constexpr int kClientHeight = kMargin + kRowHeight + kGap + kTextHeight + kGap + kTextHeight + 2 * kGap + kRowHeight + kMargin;
constexpr int kBottomOffset = 120;   // above the bottom of the work area

WNDPROC g_button_proc = nullptr;   // the system BUTTON procedure the children forward to

int Scale(int value, UINT dpi)
{
    return MulDiv(value, static_cast<int>(dpi), 96);
}

} // namespace

HWND RecPanel::AddButton(int id, const std::wstring &text, DWORD style, int x, int y, int width, int height)
{
    UINT dpi = GetDpiForWindow(window_);
    HWND child = CreateWindowExW(0, L"BUTTON", text.c_str(), WS_CHILD | WS_VISIBLE | WS_TABSTOP | style,
                                 Scale(x, dpi), Scale(y, dpi), Scale(width, dpi), Scale(height, dpi), window_,
                                 reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), GetModuleHandleW(nullptr), nullptr);
    if (!child)
        return nullptr;
    SendMessageW(child, WM_SETFONT, reinterpret_cast<WPARAM>(font_), FALSE);
    // Keys reach the focused child, not the panel: route Esc / Enter / Tab from there.
    WNDPROC old = reinterpret_cast<WNDPROC>(SetWindowLongPtrW(child, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(ChildProc)));
    if (!g_button_proc)
        g_button_proc = old;
    return child;
}

bool RecPanel::Create(Mode mode, bool system_audio, bool microphone, Events events)
{
    Destroy();
    mode_ = mode;
    system_audio_ = system_audio;
    microphone_ = microphone;
    events_ = std::move(events);

    static bool registered = false;
    HINSTANCE instance = GetModuleHandleW(nullptr);
    if (!registered) {
        WNDCLASSW wc = {};
        wc.lpfnWndProc = WindowProc;
        wc.hInstance = instance;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hbrBackground = reinterpret_cast<HBRUSH>(static_cast<INT_PTR>(COLOR_BTNFACE + 1));
        wc.lpszClassName = kClass;
        registered = RegisterClassW(&wc) != 0 || GetLastError() == ERROR_CLASS_ALREADY_EXISTS;
    }
    if (!registered)
        return false;

    // Bottom centre of the monitor under the pointer, like the macOS panel.
    POINT pointer = {};
    GetCursorPos(&pointer);
    MONITORINFO monitor = {};
    monitor.cbSize = sizeof(monitor);
    HMONITOR handle = MonitorFromPoint(pointer, MONITOR_DEFAULTTONEAREST);
    GetMonitorInfoW(handle, &monitor);
    UINT dpi = GetDpiForSystem();
    const DWORD style = WS_POPUP | WS_CAPTION | WS_SYSMENU, ex_style = WS_EX_TOPMOST | WS_EX_TOOLWINDOW;
    window_ = CreateWindowExW(ex_style, kClass, TMT_APP_NAME_W, style, monitor.rcWork.left, monitor.rcWork.top, 100,
                              100, nullptr, nullptr, instance, this);
    if (!window_)
        return false;
    dpi = GetDpiForWindow(window_);
    RECT frame = { 0, 0, Scale(kClientWidth, dpi), Scale(kClientHeight, dpi) };
    AdjustWindowRectExForDpi(&frame, style, FALSE, ex_style, dpi);
    const int width = frame.right - frame.left, height = frame.bottom - frame.top;
    int x = monitor.rcWork.left + (monitor.rcWork.right - monitor.rcWork.left - width) / 2;
    int y = monitor.rcWork.bottom - Scale(kBottomOffset, dpi) - height;
    if (y < monitor.rcWork.top)
        y = monitor.rcWork.top;
    SetWindowPos(window_, HWND_TOPMOST, x, y, width, height, SWP_NOACTIVATE);

    NONCLIENTMETRICSW metrics = {};
    metrics.cbSize = sizeof(metrics);
    if (SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0, dpi))
        font_ = CreateFontIndirectW(&metrics.lfMessageFont);

    int y_row = kMargin;
    const int mode_ids[3] = { kIdScreen, kIdWindow, kIdArea };
    const unsigned mode_text[3] = { IDS_REC_PANEL_SCREEN, IDS_REC_PANEL_WINDOW, IDS_REC_PANEL_AREA };
    for (int i = 0; i < 3; i++) {
        HWND button = AddButton(mode_ids[i], LoadStr(mode_text[i]),
                                BS_AUTORADIOBUTTON | BS_PUSHLIKE | (i == 0 ? WS_GROUP : 0),
                                kMargin + i * (kModeWidth + kGap), y_row, kModeWidth, kRowHeight);
        if (button && i == mode_)
            SendMessageW(button, BM_SETCHECK, BST_CHECKED, 0);
    }
    y_row += kRowHeight + kGap;
    summary_ = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE | SS_CENTER | SS_CENTERIMAGE | SS_NOPREFIX | SS_ENDELLIPSIS,
                               Scale(kMargin, dpi), Scale(y_row, dpi), Scale(kClientWidth - 2 * kMargin, dpi),
                               Scale(kTextHeight, dpi), window_, nullptr, instance, nullptr);
    if (summary_)
        SendMessageW(summary_, WM_SETFONT, reinterpret_cast<WPARAM>(font_), FALSE);
    y_row += kTextHeight + kGap;
    const int half = (kClientWidth - 2 * kMargin - kGap) / 2;
    HWND system_box = AddButton(kIdSystemAudio, LoadStr(IDS_REC_MENU_SYSTEM_AUDIO), BS_AUTOCHECKBOX | WS_GROUP, kMargin,
                                y_row, half, kTextHeight);
    HWND mic_box = AddButton(kIdMicrophone, LoadStr(IDS_REC_MENU_MICROPHONE), BS_AUTOCHECKBOX, kMargin + half + kGap,
                             y_row, half, kTextHeight);
    if (system_box)
        SendMessageW(system_box, BM_SETCHECK, system_audio_ ? BST_CHECKED : BST_UNCHECKED, 0);
    if (mic_box)
        SendMessageW(mic_box, BM_SETCHECK, microphone_ ? BST_CHECKED : BST_UNCHECKED, 0);
    y_row += kTextHeight + 2 * kGap;
    record_ = AddButton(kIdRecord, LoadStr(IDS_REC_PANEL_RECORD), BS_DEFPUSHBUTTON | WS_GROUP, kMargin, y_row,
                        2 * kModeWidth + kGap, kRowHeight);
    AddButton(kIdClose, LoadStr(IDS_REC_PANEL_CLOSE), BS_PUSHBUTTON, kMargin + 2 * (kModeWidth + kGap), y_row,
              kModeWidth, kRowHeight);

    ShowWindow(window_, SW_SHOW);
    SetForegroundWindow(window_);
    if (record_)
        SetFocus(record_);
    return true;
}

void RecPanel::Destroy()
{
    HWND window = window_;
    window_ = nullptr;
    summary_ = record_ = nullptr;
    if (window)
        DestroyWindow(window);
    if (font_) {
        DeleteObject(font_);
        font_ = nullptr;
    }
}

void RecPanel::SetVisible(bool visible)
{
    if (!window_)
        return;
    ShowWindow(window_, visible ? SW_SHOW : SW_HIDE);
    if (visible) {
        SetForegroundWindow(window_);
        if (record_)
            SetFocus(IsWindowEnabled(record_) ? record_ : GetDlgItem(window_, kIdScreen + mode_));
    }
}

void RecPanel::SetSummary(const std::wstring &text)
{
    if (summary_)
        SetWindowTextW(summary_, text.c_str());
}

void RecPanel::SetRecordEnabled(bool enabled)
{
    if (record_)
        EnableWindow(record_, enabled);
}

// Runs one of the handlers. Each may destroy the panel, so nothing touches `this` afterwards.
LRESULT RecPanel::OnCommand(int id)
{
    switch (id) {
    case kIdScreen:
    case kIdWindow:
    case kIdArea:
        mode_ = static_cast<Mode>(id - kIdScreen);
        if (events_.mode)
            events_.mode(mode_);
        break;
    case kIdSystemAudio:
    case kIdMicrophone:
        system_audio_ = IsDlgButtonChecked(window_, kIdSystemAudio) == BST_CHECKED;
        microphone_ = IsDlgButtonChecked(window_, kIdMicrophone) == BST_CHECKED;
        if (events_.audio)
            events_.audio();
        break;
    case kIdRecord:
        if (record_ && IsWindowEnabled(record_) && events_.record)
            events_.record();
        break;
    case kIdClose:
        if (events_.close)
            events_.close();
        break;
    default:
        break;
    }
    return 0;
}

LRESULT CALLBACK RecPanel::WindowProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam)
{
    auto *self = reinterpret_cast<RecPanel *>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
        self = static_cast<RecPanel *>(reinterpret_cast<CREATESTRUCTW *>(lparam)->lpCreateParams);
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    } else if (self && self->window_ == window) {
        if (message == WM_COMMAND && (HIWORD(wparam) == BN_CLICKED))
            return self->OnCommand(LOWORD(wparam));
        if (message == WM_CLOSE)
            return self->OnCommand(kIdClose);
        if (message == WM_CTLCOLORSTATIC) {
            SetBkMode(reinterpret_cast<HDC>(wparam), TRANSPARENT);
            return reinterpret_cast<LRESULT>(GetSysColorBrush(COLOR_BTNFACE));
        }
    }
    return DefWindowProcW(window, message, wparam, lparam);
}

LRESULT CALLBACK RecPanel::ChildProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam)
{
    HWND panel = GetParent(window);
    if (message == WM_KEYDOWN && panel) {
        if (wparam == VK_ESCAPE) {
            PostMessageW(panel, WM_CLOSE, 0, 0);
            return 0;
        }
        if (wparam == VK_RETURN) {
            PostMessageW(panel, WM_COMMAND, MAKEWPARAM(kIdRecord, BN_CLICKED), 0);
            return 0;
        }
        if (wparam == VK_TAB) {
            HWND next = GetNextDlgTabItem(panel, window, GetKeyState(VK_SHIFT) < 0);
            if (next)
                SetFocus(next);
            return 0;
        }
    }
    if (message == WM_GETDLGCODE && lparam) {
        const MSG *msg = reinterpret_cast<const MSG *>(lparam);
        if (msg->message == WM_KEYDOWN && (msg->wParam == VK_RETURN || msg->wParam == VK_ESCAPE || msg->wParam == VK_TAB))
            return DLGC_WANTMESSAGE;
    }
    return CallWindowProcW(g_button_proc, window, message, wparam, lparam);
}

} // namespace tmt
