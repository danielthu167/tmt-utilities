// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "cam_platform.h"
#include "cam_state.h"

#include <windows.h>
#include <dbt.h>
#include <setupapi.h>
#include <wchar.h>

static const wchar_t kConsentKey[] =
    L"Software\\Microsoft\\Windows\\CurrentVersion\\CapabilityAccessManager\\ConsentStore\\webcam";
static const GUID kCameraClass =
    {0xe5323777, 0xf976, 0x4f5b, {0x9b, 0x55, 0xb9, 0x46, 0x99, 0xc4, 0x6e, 0x44}};
static CamChangeCallback g_cb;
static void *g_ctx;
static HWND g_window;
static HANDLE g_stop;
static HANDLE g_thread;
static HANDLE g_changed;
static HKEY g_watch_key;
static HDEVNOTIFY g_device_notify;

static ULONGLONG read_qword(HKEY key, LPCWSTR name)
{
    ULONGLONG value = 0;
    DWORD size = sizeof(value);
    DWORD type = 0;
    LONG status = RegQueryValueExW(key, name, NULL, &type, (BYTE *)&value, &size);
    if (status != ERROR_SUCCESS || type != REG_QWORD || size != sizeof(value))
        return 0;
    return value;
}

static int key_active(HKEY parent)
{
    DWORD index = 0;
    wchar_t name[256];
    for (;;) {
        DWORD count = 256;
        FILETIME time;
        LONG rc = RegEnumKeyExW(parent, index++, name, &count, NULL, NULL, NULL, &time);
        if (rc != ERROR_SUCCESS)
            return 0;   /* no more items, or the key is gone: retrying would never end */
        HKEY key;
        if (RegOpenKeyExW(parent, name, 0, KEY_READ, &key) != ERROR_SUCCESS)
            continue;
        ULONGLONG start = read_qword(key, L"LastUsedTimeStart");
        ULONGLONG stop = read_qword(key, L"LastUsedTimeStop");
        int active = cam_usage_active(start, stop);
        if (!active && wcscmp(name, L"NonPackaged") == 0)
            active = key_active(key);
        RegCloseKey(key);
        if (active)
            return 1;
    }
}

static DWORD WINAPI watcher_thread(void *unused)
{
    (void)unused;
    HANDLE events[2] = {g_stop, g_changed};
    for (;;) {
        DWORD result = WaitForMultipleObjects(2, events, FALSE, INFINITE);
        if (result == WAIT_OBJECT_0)
            break;
        if (result == WAIT_OBJECT_0 + 1) {
            PostMessageW(g_window, WM_APP + 1, 0, 0);
            if (RegNotifyChangeKeyValue(g_watch_key, TRUE,
                                        REG_NOTIFY_CHANGE_NAME | REG_NOTIFY_CHANGE_LAST_SET,
                                        g_changed, TRUE) != ERROR_SUCCESS)
                break;
        } else {
            break;
        }
    }
    return 0;
}

static LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam)
{
    if (message == WM_APP + 1 || message == WM_DEVICECHANGE) {
        if (g_cb)
            g_cb(g_ctx);
        return 0;
    }
    return DefWindowProcW(window, message, wparam, lparam);
}

int cam_platform_supported(void) { return 1; }
int cam_platform_start(CamChangeCallback cb, void *ctx)
{
    WNDCLASSW wc = {0};
    wc.lpfnWndProc = window_proc;
    wc.hInstance = GetModuleHandleW(NULL);
    wc.lpszClassName = L"TMTCamNotify";
    RegisterClassW(&wc);
    g_window = CreateWindowExW(0, wc.lpszClassName, L"", 0, 0, 0, 0, 0,
                               HWND_MESSAGE, NULL, wc.hInstance, NULL);
    if (!g_window)
        return -1;
    DEV_BROADCAST_DEVICEINTERFACE_W filter = {0};
    filter.dbcc_size = sizeof(filter);
    filter.dbcc_devicetype = DBT_DEVTYP_DEVICEINTERFACE;
    filter.dbcc_classguid = kCameraClass;
    g_device_notify = RegisterDeviceNotificationW(g_window, &filter, DEVICE_NOTIFY_WINDOW_HANDLE);
    if (!g_device_notify) {
        cam_platform_stop();
        return -1;
    }
    g_cb = cb;
    g_ctx = ctx;
    g_stop = CreateEventW(NULL, TRUE, FALSE, NULL);
    g_changed = CreateEventW(NULL, FALSE, FALSE, NULL);
    if (!g_stop || !g_changed ||
        RegOpenKeyExW(HKEY_CURRENT_USER, kConsentKey, 0, KEY_NOTIFY, &g_watch_key) != ERROR_SUCCESS ||
        RegNotifyChangeKeyValue(g_watch_key, TRUE,
                                REG_NOTIFY_CHANGE_NAME | REG_NOTIFY_CHANGE_LAST_SET,
                                g_changed, TRUE) != ERROR_SUCCESS) {
        cam_platform_stop();
        return -1;
    }
    g_thread = CreateThread(NULL, 0, watcher_thread, NULL, 0, NULL);
    if (!g_thread) {
        cam_platform_stop();
        return -1;
    }
    return 0;
}
void cam_platform_stop(void)
{
    if (g_stop)
        SetEvent(g_stop);
    if (g_thread) {
        WaitForSingleObject(g_thread, INFINITE);
        CloseHandle(g_thread);
    }
    if (g_stop)
        CloseHandle(g_stop);
    if (g_changed)
        CloseHandle(g_changed);
    if (g_watch_key)
        RegCloseKey(g_watch_key);
    if (g_device_notify)
        UnregisterDeviceNotification(g_device_notify);
    if (g_window)
        DestroyWindow(g_window);
    g_thread = NULL;
    g_stop = NULL;
    g_changed = NULL;
    g_watch_key = NULL;
    g_device_notify = NULL;
    g_window = NULL;
    g_cb = NULL;
    g_ctx = NULL;
}
int cam_platform_has_camera(void)
{
    HDEVINFO set = SetupDiGetClassDevsW(&kCameraClass, NULL, NULL,
                                        DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (set == INVALID_HANDLE_VALUE)
        return 0;
    SP_DEVICE_INTERFACE_DATA data = {0};
    data.cbSize = sizeof(data);
    int found = SetupDiEnumDeviceInterfaces(set, NULL, &kCameraClass, 0, &data) != FALSE;
    SetupDiDestroyDeviceInfoList(set);
    return found;
}
int cam_platform_in_use(void)
{
    HKEY key;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kConsentKey, 0, KEY_READ, &key) != ERROR_SUCCESS)
        return 0;
    int active = key_active(key);
    RegCloseKey(key);
    return active;
}
int cam_platform_can_block(void) { return 1; }
int cam_platform_is_blocked(void)
{
    wchar_t wide[16];
    char value[16];
    DWORD size = sizeof(wide);
    if (RegGetValueW(HKEY_CURRENT_USER, kConsentKey, L"Value", RRF_RT_REG_SZ, NULL, wide, &size) != ERROR_SUCCESS)
        return 0;
    if (!WideCharToMultiByte(CP_UTF8, 0, wide, -1, value, sizeof(value), NULL, NULL))
        return 0;
    return cam_consent_parse(value) == CAM_CONSENT_DENY;
}
int cam_platform_set_blocked(int blocked)
{
    wchar_t wide[16];
    if (!MultiByteToWideChar(CP_UTF8, 0, cam_consent_string(blocked), -1, wide, 16))
        return -1;
    DWORD bytes = (DWORD)((wcslen(wide) + 1) * sizeof(wchar_t));
    if (RegSetKeyValueW(HKEY_CURRENT_USER, kConsentKey, L"Value", REG_SZ, wide, bytes) != ERROR_SUCCESS)
        return -1;
    if (g_window)
        PostMessageW(g_window, WM_APP + 1, 0, 0);
    return 0;
}
