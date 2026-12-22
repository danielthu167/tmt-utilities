// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "BreakSignals.h"

#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>

#include <cstddef>
#include <cwchar>

extern "C" {
#include "break_hold.h"
}

namespace tmt {
namespace {

constexpr size_t kMaxDisplays = 16;

bool QueryQword(HKEY key, const wchar_t *name, ULONGLONG *value)
{
    DWORD size = sizeof(*value), type = 0;
    return RegQueryValueExW(key, name, nullptr, &type, reinterpret_cast<BYTE *>(value), &size) == ERROR_SUCCESS &&
           type == REG_QWORD;
}

// ConsentStore keeps LastUsedTimeStop == 0 while an app uses the device.
bool LeafInUse(HKEY key)
{
    ULONGLONG start = 0, stop = 1;
    return QueryQword(key, L"LastUsedTimeStart", &start) && QueryQword(key, L"LastUsedTimeStop", &stop) &&
           stop == 0 && start != 0;
}

// Next subkey name of `key` at `index`; false at the end.
bool SubkeyAt(HKEY key, DWORD index, wchar_t *name)
{
    DWORD len = 256;
    return RegEnumKeyExW(key, index, name, &len, nullptr, nullptr, nullptr, nullptr) == ERROR_SUCCESS;
}

// Packaged apps have their own key; desktop apps sit one level lower under NonPackaged.
bool ConsentInUse(HKEY parent, const wchar_t *path)
{
    HKEY key;
    if (RegOpenKeyExW(parent, path, 0, KEY_READ, &key) != ERROR_SUCCESS)
        return false;
    bool in_use = false;
    wchar_t name[256];
    for (DWORD i = 0; !in_use && SubkeyAt(key, i, name); ++i) {
        HKEY app;
        if (RegOpenKeyExW(key, name, 0, KEY_READ, &app) != ERROR_SUCCESS)
            continue;
        if (wcscmp(name, L"NonPackaged") == 0) {
            wchar_t sub[256];
            for (DWORD j = 0; !in_use && SubkeyAt(app, j, sub); ++j) {
                HKEY leaf;
                if (RegOpenKeyExW(app, sub, 0, KEY_READ, &leaf) != ERROR_SUCCESS)
                    continue;
                in_use = LeafInUse(leaf);
                RegCloseKey(leaf);
            }
        } else {
            in_use = LeafInUse(app);
        }
        RegCloseKey(app);
    }
    RegCloseKey(key);
    return in_use;
}

bool DeviceInUse(const wchar_t *device)
{
    wchar_t path[256];
    swprintf(path, 256, L"Software\\Microsoft\\Windows\\CurrentVersion\\CapabilityAccessManager\\ConsentStore\\%ls",
             device);
    return ConsentInUse(HKEY_CURRENT_USER, path);
}

struct DisplayList {
    BreakDisplay items[kMaxDisplays];
    size_t count = 0;
};

BOOL CALLBACK CollectMonitor(HMONITOR, HDC, LPRECT rc, LPARAM param)
{
    DisplayList *list = reinterpret_cast<DisplayList *>(param);
    if (list->count < kMaxDisplays) {
        BreakDisplay &d = list->items[list->count++];
        d.bounds = BreakRect{static_cast<double>(rc->left), static_cast<double>(rc->top),
                             static_cast<double>(rc->right - rc->left), static_cast<double>(rc->bottom - rc->top)};
        d.fullscreen_space = break_hold_fullscreen_space();
    }
    return TRUE;
}

bool TaskbarAutoHide()
{
    APPBARDATA data = {};
    data.cbSize = sizeof(data);
    return (SHAppBarMessage(ABM_GETSTATE, &data) & ABS_AUTOHIDE) != 0;
}

bool ForegroundFullscreen(int notify_state)
{
    HWND fg = GetForegroundWindow();
    if (!fg || !IsWindowVisible(fg))
        return false;
    DWORD pid = 0;
    GetWindowThreadProcessId(fg, &pid);
    if (pid == 0 || pid == GetCurrentProcessId())
        return false;
    RECT rc;
    if (!GetWindowRect(fg, &rc))
        return false;

    BreakWindow win = {};
    win.pid = static_cast<int>(pid);
    win.layer = break_hold_window_layer((GetWindowLongW(fg, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0);
    win.alpha = 1.0;
    win.bounds = BreakRect{static_cast<double>(rc.left), static_cast<double>(rc.top),
                           static_cast<double>(rc.right - rc.left), static_cast<double>(rc.bottom - rc.top)};

    DisplayList displays;
    EnumDisplayMonitors(nullptr, nullptr, CollectMonitor, reinterpret_cast<LPARAM>(&displays));
    if (displays.count == 0)
        return false;

    return break_hold_fullscreen(&win, 1, static_cast<int>(pid), notify_state, TaskbarAutoHide() ? 1 : 0,
                                 displays.items, displays.count) != 0;
}

} // namespace

uint64_t BreakAwakeMs()
{
    ULONGLONG ticks100ns = 0;   // 100 ns units, sleep time excluded
    QueryUnbiasedInterruptTime(&ticks100ns);
    return ticks100ns / 10000u;
}

uint64_t BreakContinuousMs()
{
    static LARGE_INTEGER freq = [] {
        LARGE_INTEGER f;
        QueryPerformanceFrequency(&f);
        return f;
    }();
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    if (freq.QuadPart <= 0)
        return 0;
    return static_cast<uint64_t>(now.QuadPart) / static_cast<uint64_t>(freq.QuadPart) * 1000u +
           static_cast<uint64_t>(now.QuadPart) % static_cast<uint64_t>(freq.QuadPart) * 1000u /
               static_cast<uint64_t>(freq.QuadPart);
}

uint64_t BreakIdleMs()
{
    LASTINPUTINFO info = {};
    info.cbSize = sizeof(info);
    if (!GetLastInputInfo(&info))
        return 0;
    return static_cast<DWORD>(GetTickCount() - info.dwTime);   // unsigned wrap-around is correct
}

uint32_t BreakToday()
{
    SYSTEMTIME t;
    GetLocalTime(&t);
    return static_cast<uint32_t>(t.wYear) * 10000u + t.wMonth * 100u + t.wDay;
}

unsigned BreakHoldNow()
{
    bool camera = DeviceInUse(L"webcam");
    bool microphone = DeviceInUse(L"microphone");
    QUERY_USER_NOTIFICATION_STATE state = QUNS_ACCEPTS_NOTIFICATIONS;
    if (FAILED(SHQueryUserNotificationState(&state)))
        state = QUNS_ACCEPTS_NOTIFICATIONS;
    int notify_state = static_cast<int>(state);
    bool sharing = break_hold_sharing(notify_state, GetSystemMetrics(SM_REMOTECONTROL)) != 0;
    return break_hold_bits(camera, microphone, sharing, ForegroundFullscreen(notify_state));
}

} // namespace tmt
