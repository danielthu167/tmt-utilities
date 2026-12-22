// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#pragma once
#include <windows.h>

namespace tmt {

// Every TMT app's hidden host window (TrayApp). Its title is the channel app name. The Hub
// finds a running app by this class and posts it kHostTrayMessage with NIN_SELECT (Open: the
// app's own tray left-click path) or WM_CLOSE (Quit). Changing either breaks that contract
// with already-installed apps.
inline constexpr wchar_t kHostWindowClass[] = L"TMTUtilitiesTrayWindow";
inline constexpr UINT kHostTrayMessage = WM_APP + 10;

} // namespace tmt
