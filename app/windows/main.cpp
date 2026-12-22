// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include <windows.h>

#include "HostWindow.h"
#include "Strings.h"
#include "TrayApp.h"
#include "resource.h"
#ifdef TMT_CONTROLLER_SNAP
#include "SnapReceipt.h"
#endif
#ifdef TMT_CONTROLLER_TERM
#include "TermAskpass.h"
#endif

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int)
{
#ifdef TMT_CONTROLLER_SNAP
    // `"TMT Snap.exe" receipt …` from a terminal runs and exits; a receipt link goes to the running copy.
    int snap_exit = tmt::SnapHandleLaunch();
    if (snap_exit >= 0)
        return snap_exit;
#endif
#ifdef TMT_CONTROLLER_TERM
    // ssh started this exe as its askpass helper: relay one prompt, show nothing, exit.
    int askpass_code = 0;
    if (tmt::TermAskpassClientMain(&askpass_code))
        return askpass_code;
#endif
    // One instance per channel: prod and beta may run side by side.
    HANDLE mutex = CreateMutexW(nullptr, TRUE, L"Local\\" TMT_APP_NAME_W L" Single Instance");
    if (mutex && GetLastError() == ERROR_ALREADY_EXISTS) {
        // Started again (Start menu, Explorer): bring up the running copy as a click on its tray
        // icon would, which is the way back to an app whose icon is hidden.
        if (HWND running = FindWindowW(tmt::kHostWindowClass, TMT_APP_NAME_W)) {
            DWORD pid = 0;
            GetWindowThreadProcessId(running, &pid);
            AllowSetForegroundWindow(pid);
            PostMessageW(running, tmt::kHostTrayMessage, 0, MAKELPARAM(NIN_SELECT, 0));
        }
        CloseHandle(mutex);
        return 0;
    }

    tmt::InitUiLanguage();

    tmt::TrayApp app;
    if (!app.Create(instance)) {
        MessageBoxW(nullptr, tmt::LoadStrWithAppName(IDS_SHARED_ERROR_STARTUP).c_str(), TMT_APP_NAME_W, MB_OK | MB_ICONERROR);
        app.Destroy();
        if (mutex)
            CloseHandle(mutex);
        return 1;
    }

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    app.Destroy();
    if (mutex)
        CloseHandle(mutex);
    return 0;
}
