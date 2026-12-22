// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "AppPeers.h"

#include <shellapi.h>

#include "HubLink.h"
#include "Strings.h"

extern "C" {
#include "hub_catalog.h"
}

namespace tmt {
namespace {

const wchar_t kAppPathsKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\App Paths\\";

bool FileExists(const std::wstring &path)
{
    DWORD attrs = GetFileAttributesW(path.c_str());
    return attrs != INVALID_FILE_ATTRIBUTES && !(attrs & FILE_ATTRIBUTE_DIRECTORY);
}

std::wstring FullPath(const std::wstring &path)
{
    wchar_t buf[MAX_PATH * 4];
    DWORD n = GetFullPathNameW(path.c_str(), static_cast<DWORD>(sizeof(buf) / sizeof(buf[0])), buf, nullptr);
    return n > 0 && n < sizeof(buf) / sizeof(buf[0]) ? std::wstring(buf, n) : path;
}

std::wstring FolderOf(const std::wstring &path)
{
    size_t slash = path.find_last_of(L"\\/");
    return slash == std::wstring::npos ? std::wstring() : path.substr(0, slash);
}

std::wstring OwnFolder()
{
    wchar_t buf[MAX_PATH * 4];
    DWORD n = GetModuleFileNameW(nullptr, buf, static_cast<DWORD>(sizeof(buf) / sizeof(buf[0])));
    if (n == 0 || n >= sizeof(buf) / sizeof(buf[0]))
        return std::wstring();
    return FolderOf(std::wstring(buf, n));
}

// Default value of App Paths\<exe> under `root`, quotes removed; empty when absent.
std::wstring AppPathsValue(HKEY root, const std::wstring &exe)
{
    wchar_t buf[MAX_PATH * 4];
    DWORD size = sizeof(buf) - sizeof(wchar_t);
    std::wstring key = std::wstring(kAppPathsKey) + exe;
    LSTATUS rc = RegGetValueW(root, key.c_str(), nullptr, RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ | RRF_SUBKEY_WOW6464KEY,
                              nullptr, buf, &size);
    if (rc != ERROR_SUCCESS)
        return std::wstring();
    std::wstring value(buf);
    if (value.size() >= 2 && value.front() == L'"' && value.back() == L'"')
        value = value.substr(1, value.size() - 2);
    return value;
}

} // namespace

// Sibling exe first (every TMT app installs into one folder), then App Paths under HKCU and HKLM.
std::wstring FindInstalledApp(const std::wstring &exe)
{
    const std::wstring hub_folder = OwnFolder();
    if (!hub_folder.empty()) {
        std::wstring sibling = hub_folder + L"\\" + exe;
        if (FileExists(sibling))
            return sibling;
    }
    for (HKEY root : {HKEY_CURRENT_USER, HKEY_LOCAL_MACHINE}) {
        std::wstring registered = AppPathsValue(root, exe);
        if (!registered.empty() && FileExists(registered))
            return FullPath(registered);
    }
    return std::wstring();
}

// True when `window` belongs to a process whose image is `path`.
bool WindowOwnedByImage(HWND window, const std::wstring &path)
{
    DWORD pid = 0;
    if (!GetWindowThreadProcessId(window, &pid) || pid == 0)
        return false;
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!process)
        return false;
    wchar_t image[MAX_PATH * 4];
    DWORD size = static_cast<DWORD>(sizeof(image) / sizeof(image[0]));
    BOOL ok = QueryFullProcessImageNameW(process, 0, image, &size);
    CloseHandle(process);
    if (!ok)
        return false;
    std::wstring actual = FullPath(std::wstring(image, size));
    std::wstring wanted = FullPath(path);
    return CompareStringOrdinal(actual.c_str(), -1, wanted.c_str(), -1, TRUE) == CSTR_EQUAL;
}

bool LaunchApp(const std::wstring &path, const wchar_t *arguments, int show)
{
    std::wstring folder = FolderOf(path);
    HINSTANCE rc = ShellExecuteW(nullptr, L"open", path.c_str(), arguments, folder.empty() ? nullptr : folder.c_str(),
                                 show);
    return reinterpret_cast<INT_PTR>(rc) > 32;
}

std::wstring PeerChannelName(const char *id)
{
    const HubApp *app = hub_app_find(id);
    if (!app)
        return std::wstring();
    std::wstring name = Utf8ToWide(app->name);
#if TMT_IS_BETA
    name += L" Beta";
#endif
    return name;
}

std::wstring PeerPath(const char *id)
{
    std::wstring name = PeerChannelName(id);
    return name.empty() ? std::wstring() : FindInstalledApp(name + L".exe");
}

HWND PeerLinkWindow(const char *id)
{
    const std::wstring name = PeerChannelName(id);
    const std::wstring path = PeerPath(id);
    if (name.empty() || path.empty())
        return nullptr;
    for (HWND w = FindWindowExW(HWND_MESSAGE, nullptr, kHubLinkClass, name.c_str()); w;
         w = FindWindowExW(HWND_MESSAGE, w, kHubLinkClass, name.c_str())) {
        if (WindowOwnedByImage(w, path))
            return w;
    }
    return nullptr;
}

bool PeerOwnsWindow(const char *id, HWND window)
{
    const std::wstring path = PeerPath(id);
    return window && !path.empty() && WindowOwnedByImage(window, path);
}

bool PeerLaunch(const char *id)
{
    const std::wstring path = PeerPath(id);
    return !path.empty() && LaunchApp(path, nullptr, SW_SHOWNOACTIVATE);
}

} // namespace tmt
