// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "Settings.h"

#include <windows.h>
#include <string>

namespace tmt {
namespace {

const wchar_t kRunKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";

std::wstring QuotedExePath()
{
    wchar_t path[MAX_PATH * 2];
    DWORD n = GetModuleFileNameW(nullptr, path, static_cast<DWORD>(sizeof(path) / sizeof(path[0])));
    return L"\"" + std::wstring(path, n) + L"\"";
}

} // namespace

bool IsLaunchAtStartupEnabled()
{
    HKEY key;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunKey, 0, KEY_READ, &key) != ERROR_SUCCESS)
        return false;
    // On only when the entry starts this exe: after the app was moved, a stale entry would
    // show the item checked while nothing starts at sign-in (toggling then rewrites it).
    wchar_t value[MAX_PATH * 2 + 4] = {};
    DWORD type = 0, size = sizeof(value) - sizeof(wchar_t);
    bool ok = RegQueryValueExW(key, TMT_APP_NAME_W, nullptr, &type, reinterpret_cast<BYTE *>(value), &size) ==
                  ERROR_SUCCESS &&
              type == REG_SZ;
    RegCloseKey(key);
    return ok && CompareStringOrdinal(value, -1, QuotedExePath().c_str(), -1, TRUE) == CSTR_EQUAL;
}

bool SetLaunchAtStartup(bool enabled)
{
    HKEY key;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunKey, 0, KEY_SET_VALUE, &key) != ERROR_SUCCESS)
        return false;
    LSTATUS rc;
    if (enabled) {
        std::wstring cmd = QuotedExePath();
        rc = RegSetValueExW(key, TMT_APP_NAME_W, 0, REG_SZ, reinterpret_cast<const BYTE *>(cmd.c_str()),
                            static_cast<DWORD>((cmd.size() + 1) * sizeof(wchar_t)));
    } else {
        rc = RegDeleteValueW(key, TMT_APP_NAME_W);
        if (rc == ERROR_FILE_NOT_FOUND)
            rc = ERROR_SUCCESS;
    }
    RegCloseKey(key);
    return rc == ERROR_SUCCESS;
}

} // namespace tmt
