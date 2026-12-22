// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#pragma once
#include <windows.h>

#include <cstddef>
#include <string>
#include <vector>

extern "C" {
#include "hub_catalog.h"
}

namespace tmt {

// What the Hub knows about one catalog app on this channel.
struct HubAppInfo {
    const HubApp *app = nullptr;   // catalog entry (brand name, not translated)
    std::wstring channel_name;     // "TMT Pulse" / "TMT Pulse Beta": window title, exe stem, mutex stem
    std::wstring path;             // full exe path when installed, else empty
    std::wstring version;          // ProductVersion of the installed exe ("1.49.5"), else empty
    bool installed = false;
    bool running = false;
};

// The Hub's view of the TMT apps of its own channel: installed (exe beside the Hub, else
// registered under App Paths), running (single-instance mutex), and how to start them.
class HubApps {
public:
    // One entry per catalog app, in catalog order.
    void Scan();
    const std::vector<HubAppInfo> &Apps() const { return apps_; }
    // Refreshes one entry; false when the index is out of range.
    bool Rescan(size_t index);
    // Index of the catalog app with this id, or SIZE_MAX.
    size_t Find(const char *id) const;

    // Starts the app when it is not running; a running app is left alone (see Show). False when
    // it is not installed, already running, or the launch failed.
    bool Open(size_t index);
    // A running app: does what a left-click on its tray icon does (its menu or its window).
    // False when it is not running or its host window is not found.
    bool Show(size_t index);
    // A running app: asks it to quit (WM_CLOSE to its host window, which ends the app).
    bool Quit(size_t index);
    // Starts every installed, not running app marked `background` in the catalog.
    void StartAll();
    // Reset to Defaults for every catalog app of this channel: quits the running ones, clears
    // each app's settings key (HKCU\Software\TMT\<App>, " Beta" on the beta channel; values
    // hub_reset_keeps_windows_value keeps stay) and its "Launch at startup" entry, then starts
    // again the apps that ran. Data folders are not touched. Returns the names of the apps that
    // did not quit in time and were therefore left alone.
    std::vector<std::wstring> ResetAll();
    // Clears the settings key and startup entry of one product of this channel (`product_id` is
    // the catalog id, or "hub"; `channel_name` its "TMT <Name>[ Beta]").
    static void ResetSettings(const std::string &product_id, const std::wstring &channel_name);
    // True while the app of this channel runs, installed beside the Hub or not.
    static bool IsRunning(const std::wstring &channel_name);

    // The app's Hub link window (class TMTHubLink, titled with the channel name), owned by a
    // process whose image is the detected exe; nullptr when not found. The Hub reads an app's
    // status only from this window (HubLink::Query), never from a message it received.
    HWND LinkWindow(size_t index) const;

private:
    // The app's hidden host window (TrayApp), owned by a process whose image is the detected
    // exe; nullptr when not found.
    HWND HostWindow(size_t index) const;

    std::vector<HubAppInfo> apps_;
};

} // namespace tmt
