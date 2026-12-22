// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#pragma once
#include <windows.h>

#include <string>

namespace tmt {

// Snap's settings (HKCU, one key per channel) and where its pictures go. Shared by the tray
// controller and the command line, which runs without the controller.
std::wstring SnapReadSetting(const wchar_t *name, const std::wstring &fallback);
DWORD SnapReadNumber(const wchar_t *name, DWORD fallback);
void SnapWriteSetting(const wchar_t *name, const std::wstring &value);   // empty deletes the value
void SnapWriteNumber(const wchar_t *name, DWORD value);

// The folder pictures are saved in: the Desktop (default, as on macOS) or Pictures\<app name>;
// an "OutputFolder" value in the settings key overrides both.
enum class SnapSaveTo { Desktop, Pictures };
SnapSaveTo SnapSaveLocation();
std::wstring SnapOutputFolder();
// A free "<prefix> YYYY-MM-DD <joiner> HH.MM.SS.png" path in that folder (created when missing);
// empty when none is free.
std::wstring SnapNewOutputPath();

// The receipt frame from outside the app: the command line (`"TMT Snap.exe" receipt …`, run
// before anything starts) and the link `<scheme>://receipt` (a web page that put a bill image
// on the clipboard). Both frame the image (snap_image_receipt), save a PNG and copy it.

// Class of the controller's message-only window (its title is the channel's app name) and the
// message a second instance posts to it for `<scheme>://receipt`. The message carries no data.
inline constexpr wchar_t kSnapMessageWindowClass[] = L"TMTSnapMsgWindow";
UINT SnapReceiptUrlMessage();

// Called first in main. A Snap command line runs here and its exit code (>= 0) is returned.
// A link of this app's scheme is handed to the running copy (returns 0), or remembered for
// SnapTakeLaunchUrl when no copy runs yet. -1: an ordinary start.
int SnapHandleLaunch();
// True once when this process was started by `<scheme>://receipt`.
bool SnapTakeLaunchUrl();
// Points HKCU\Software\Classes\<scheme> (tmt-snap, beta: tmt-snap-beta) at this exe.
void SnapRegisterUrlScheme();
// The link's action: the clipboard image framed, saved and copied back. False with *error_id
// set to the string id of the reason.
bool SnapReceiptFromClipboard(unsigned *error_id);

}
