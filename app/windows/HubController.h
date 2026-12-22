// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#pragma once
#include <vector>

#include "HubApps.h"
#include "HubLink.h"
#include "ModuleController.h"

namespace tmt {

// The Hub (TMT Utilities): lists the TMT apps of its channel in the tray menu with their
// installed / running state, opens them, starts the background ones, and listens for their
// ANNOUNCE messages over the TMTHubLink window. Its tray icon carries the state Mic and Cam
// announce, as the robot does on macOS: a dot in the bottom-right corner while the microphone
// is muted, one in the top-right corner while a camera is in use.
class HubController : public ModuleController {
public:
    HubController() = default;
    ~HubController() override { Shutdown(); }

    bool Create(ModuleHost *host, HWND window) override;
    void Shutdown() override;
    bool Tooltip(wchar_t *out, size_t capacity) override;
    std::vector<MenuEntry> MenuEntries() override;
    void OnCommand(UINT id) override;
    HICON TrayIcon() override;
    void OnIconReset() override;

private:
    struct Announced {
        bool icon = false;
        HubAppState state = HUB_STATE_NONE;
    };

    void RequestAnnounce();
    void OnMessage(HubMessage message, const HubWire &wire, HWND sender);
    HubAppState StateOf(const char *id) const;
    void StatesChanged();
    void DropStoppedStates();
    void ResetToDefaults();
    static void CALLBACK StateTimer(HWND, UINT, UINT_PTR id, DWORD);

    ModuleHost *host_ = nullptr;
    HWND window_ = nullptr;      // the host's window: owner of the reset dialogs
    HICON state_icon_ = nullptr; // owned; the base icon with the current dots
    bool icon_mic_ = false;      // what state_icon_ shows
    bool icon_cam_ = false;
    UINT_PTR state_timer_ = 0;   // runs while a dot shows: drops it when its app stops
    HubApps apps_;
    HubLink link_;
    std::vector<Announced> announced_;   // parallel to apps_
    bool com_ready_ = false;
};

} // namespace tmt
