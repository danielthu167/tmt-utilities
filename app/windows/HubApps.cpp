// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "HubApps.h"

#include <shellapi.h>

#include <cstdint>
#include <cwchar>

#include "AppPeers.h"
#include "HostWindow.h"
#include "HubLink.h"
#include "Settings.h"
#include "Strings.h"

extern "C" {
#include "hub_ipc.h"
#include "hub_migrate.h"
}

namespace tmt {
namespace {

const wchar_t kRunKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
const DWORD kResetQuitWaitMs = 5000;   // how long Reset to Defaults waits for the apps to quit

// "ProductVersion" of the exe's version resource (the display version, "-beta" included).
std::wstring FileVersion(const std::wstring &path)
{
    DWORD ignored = 0;
    DWORD size = GetFileVersionInfoSizeW(path.c_str(), &ignored);
    if (size == 0)
        return std::wstring();
    std::vector<BYTE> data(size);
    if (!GetFileVersionInfoW(path.c_str(), 0, size, data.data()))
        return std::wstring();
    // The block app.rc writes; every TMT exe carries the same one.
    void *value = nullptr;
    UINT len = 0;
    if (VerQueryValueW(data.data(), L"\\StringFileInfo\\040904B0\\ProductVersion", &value, &len) && value && len > 1)
        return std::wstring(static_cast<const wchar_t *>(value), len - 1);
    VS_FIXEDFILEINFO *fixed = nullptr;
    if (!VerQueryValueW(data.data(), L"\\", reinterpret_cast<void **>(&fixed), &len) || !fixed ||
        len < sizeof(VS_FIXEDFILEINFO))
        return std::wstring();
    wchar_t buf[48];
    std::swprintf(buf, sizeof(buf) / sizeof(buf[0]), L"%u.%u.%u", HIWORD(fixed->dwProductVersionMS),
                  LOWORD(fixed->dwProductVersionMS), HIWORD(fixed->dwProductVersionLS));
    return buf;
}
} // namespace

void HubApps::Scan()
{
    apps_.clear();
    for (size_t i = 0; i < HUB_APP_COUNT; i++) {
        const HubApp *app = hub_app_at(i);
        if (!app)
            break;
        HubAppInfo info;
        info.app = app;
        info.channel_name = Utf8ToWide(app->name);
#if TMT_IS_BETA
        info.channel_name += L" Beta";
#endif
        apps_.push_back(std::move(info));
    }
    for (size_t i = 0; i < apps_.size(); i++)
        Rescan(i);
}

bool HubApps::Rescan(size_t index)
{
    if (index >= apps_.size())
        return false;
    HubAppInfo &info = apps_[index];
    info.path = FindInstalledApp(info.channel_name + L".exe");
    info.installed = !info.path.empty();
    info.running = info.installed && IsRunning(info.channel_name);
    info.version = info.installed ? FileVersion(info.path) : std::wstring();
    return true;
}

HWND HubApps::HostWindow(size_t index) const
{
    if (index >= apps_.size() || !apps_[index].installed)
        return nullptr;
    const HubAppInfo &info = apps_[index];
    // Top-level only (the host is not a message-only window); several apps share the class.
    for (HWND w = FindWindowExW(nullptr, nullptr, kHostWindowClass, info.channel_name.c_str()); w;
         w = FindWindowExW(nullptr, w, kHostWindowClass, info.channel_name.c_str())) {
        if (WindowOwnedByImage(w, info.path))
            return w;
    }
    return nullptr;
}

bool HubApps::Show(size_t index)
{
    if (!Rescan(index) || !apps_[index].running)
        return false;
    HWND host = HostWindow(index);
    if (!host)
        return false;
    // The Hub is foreground (its menu just closed): let the app take the foreground for the
    // menu or window it opens.
    DWORD pid = 0;
    if (GetWindowThreadProcessId(host, &pid) && pid)
        AllowSetForegroundWindow(pid);
    return PostMessageW(host, kHostTrayMessage, 0, MAKELPARAM(NIN_SELECT, 0)) != FALSE;
}

bool HubApps::Quit(size_t index)
{
    if (!Rescan(index) || !apps_[index].running)
        return false;
    HWND host = HostWindow(index);
    return host && PostMessageW(host, WM_CLOSE, 0, 0) != FALSE;
}

size_t HubApps::Find(const char *id) const
{
    const HubApp *app = hub_app_find(id);
    for (size_t i = 0; app && i < apps_.size(); i++) {
        if (apps_[i].app == app)
            return i;
    }
    return SIZE_MAX;
}

bool HubApps::Open(size_t index)
{
    if (!Rescan(index))
        return false;
    HubAppInfo &info = apps_[index];
    if (!info.installed || info.running)
        return false;
    return LaunchApp(info.path, nullptr);
}

void HubApps::StartAll()
{
    for (size_t i = 0; i < apps_.size(); i++) {
        if (apps_[i].app->background)
            Open(i);
    }
}

bool HubApps::IsRunning(const std::wstring &channel_name)
{
    // main.cpp creates this mutex in every app (channel-correct by name).
    std::wstring name = L"Local\\" + channel_name + L" Single Instance";
    HANDLE mutex = OpenMutexW(SYNCHRONIZE, FALSE, name.c_str());
    if (!mutex)
        return false;
    CloseHandle(mutex);
    return true;
}

void HubApps::ResetSettings(const std::string &product_id, const std::wstring &channel_name)
{
    // The key name carries the channel (" Beta"), so a Hub never reaches the other channel's apps.
    HKEY key;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, RegistrySubkey(Utf8ToWide(product_id.c_str()), TMT_IS_BETA != 0).c_str(), 0,
                      KEY_QUERY_VALUE | KEY_SET_VALUE, &key) == ERROR_SUCCESS) {
        // Names first: deleting while enumerating skips entries.
        std::vector<std::wstring> names;
        for (DWORD i = 0;; i++) {
            wchar_t name[512];
            DWORD size = static_cast<DWORD>(sizeof(name) / sizeof(name[0]));
            LSTATUS rc = RegEnumValueW(key, i, name, &size, nullptr, nullptr, nullptr, nullptr);
            if (rc == ERROR_MORE_DATA)
                continue;   // a name longer than any TMT app writes: not ours to judge
            if (rc != ERROR_SUCCESS)
                break;      // the end (ERROR_NO_MORE_ITEMS), or an error that would repeat forever
            std::wstring value(name, size);
            if (!hub_reset_keeps_windows_value(product_id.c_str(), WideToUtf8(value).c_str()))
                names.push_back(std::move(value));
        }
        for (const std::wstring &name : names)
            RegDeleteValueW(key, name.c_str());
        RegCloseKey(key);
    }
    // "Launch at startup": the app registers itself again on its next first run if the Hub
    // defaults say so (TrayApp, prod only).
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunKey, 0, KEY_SET_VALUE, &key) == ERROR_SUCCESS) {
        RegDeleteValueW(key, channel_name.c_str());
        RegCloseKey(key);
    }
}

std::vector<std::wstring> HubApps::ResetAll()
{
    Scan();
    // An app rewrites its settings while it runs: quit them first, restart them afterwards.
    std::vector<bool> was_running(apps_.size(), false);
    for (size_t i = 0; i < apps_.size(); i++) {
        was_running[i] = apps_[i].running;
        if (apps_[i].running)
            Quit(i);
    }
    for (DWORD waited = 0; waited < kResetQuitWaitMs; waited += 50) {
        bool any = false;
        for (const HubAppInfo &info : apps_)
            any = any || IsRunning(info.channel_name);
        if (!any)
            break;
        Sleep(50);
    }

    std::vector<std::wstring> failed;
    for (size_t i = 0; i < apps_.size(); i++) {
        const HubAppInfo &info = apps_[i];
        if (IsRunning(info.channel_name)) {
            failed.push_back(Utf8ToWide(info.app->name));
            continue;
        }
        ResetSettings(info.app->id, info.channel_name);
        if (was_running[i] && info.installed)
            LaunchApp(info.path, nullptr);
    }
    return failed;
}

HWND HubApps::LinkWindow(size_t index) const
{
    if (index >= apps_.size() || !apps_[index].installed)
        return nullptr;
    const HubAppInfo &info = apps_[index];
    // Class and title only narrow the search (anyone can create such a window); the image path
    // of the owning process is what counts.
    for (HWND w = FindWindowExW(HWND_MESSAGE, nullptr, kHubLinkClass, info.channel_name.c_str()); w;
         w = FindWindowExW(HWND_MESSAGE, w, kHubLinkClass, info.channel_name.c_str())) {
        if (WindowOwnedByImage(w, info.path))
            return w;
    }
    return nullptr;
}

} // namespace tmt
