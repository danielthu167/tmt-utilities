// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "SweepController.h"

#include <windows.h>

#include <objbase.h>
#include <shellapi.h>

#include "Strings.h"
#include "resource.h"

namespace tmt {

bool SweepController::Create(ModuleHost *, HWND window)
{
    window_ = window;
    // The file dialog and shortcut targets (IShellLink) need COM on the UI thread.
    HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    com_inited_ = SUCCEEDED(hr);   // RPC_E_CHANGED_MODE: COM is usable but not ours to release
    return true;
}

void SweepController::Shutdown()
{
    sweep_.Destroy();
    if (com_inited_) {
        CoUninitialize();
        com_inited_ = false;
    }
}

bool SweepController::Tooltip(wchar_t *out, size_t capacity)
{
    if (capacity == 0)
        return false;
    out[0] = L'\0';   // the app name
    return true;
}

std::vector<MenuEntry> SweepController::MenuEntries()
{
    return { MenuEntry::MakeItem(IDM_SWEEP_OPEN_WINDOW, LoadStr(IDS_SWEEP_MENU_OPEN)),
             MenuEntry::MakeItem(IDM_SWEEP_CHOOSE_APP, LoadStr(IDS_SWEEP_MENU_CHOOSE)),
             MenuEntry::MakeSeparator(),
             MenuEntry::MakeItem(IDM_SWEEP_OPEN_APPS, LoadStr(IDS_SWEEP_MENU_APPS)) };
}

void SweepController::OnCommand(UINT id)
{
    if (id == IDM_SWEEP_OPEN_WINDOW)
        sweep_.Show();
    else if (id == IDM_SWEEP_CHOOSE_APP)
        sweep_.ChooseApp();
    else if (id == IDM_SWEEP_OPEN_APPS)
        ShellExecuteW(window_, L"open", L"ms-settings:appsfeatures", nullptr, nullptr, SW_SHOWNORMAL);
}

bool SweepController::OnTrayClick()
{
    return sweep_.Show();
}

} // namespace tmt
