// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#pragma once
#include <windows.h>

#include <string>

namespace tmt {

// Where the TMT apps of this channel are and which process is one of them. An app is trusted
// by its image path only: the exe beside this one (every TMT app installs into one folder),
// else the one registered under App Paths. Window titles and class names prove nothing.

// Full path of the installed `exe` ("TMT Rec.exe"); empty when it is not installed.
std::wstring FindInstalledApp(const std::wstring &exe);
// True when `window` belongs to a process whose image is `path`.
bool WindowOwnedByImage(HWND window, const std::wstring &path);
// Starts `path` through the shell (no command line is built). `show` is a ShowWindow command.
bool LaunchApp(const std::wstring &path, const wchar_t *arguments, int show = SW_SHOWNORMAL);

// A peer is another TMT app of this channel, named by its catalog id ("rec", "wave").
// "TMT Rec" (+ " Beta" on the beta channel); empty for an unknown id.
std::wstring PeerChannelName(const char *id);
// The peer's installed exe; empty when it is not installed.
std::wstring PeerPath(const char *id);
// The peer's Hub link window, owned by its installed exe; nullptr when it is not running.
HWND PeerLinkWindow(const char *id);
// True when `window` belongs to the peer's installed exe.
bool PeerOwnsWindow(const char *id, HWND window);
// Starts the peer without giving it the foreground. False when it is not installed.
bool PeerLaunch(const char *id);

} // namespace tmt
