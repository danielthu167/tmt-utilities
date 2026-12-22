// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#pragma once

#include "ModuleController.h"
#include "TrayIcons.h"

namespace tmt {
class MicController final : public ModuleController {
public:
    ~MicController() override { Shutdown(); }
    bool Create(ModuleHost *host, HWND window) override;
    void Shutdown() override;
    bool Tooltip(wchar_t *out, size_t capacity) override;
    std::vector<MenuEntry> MenuEntries() override;
    void OnCommand(UINT id) override;
    HICON TrayIcon() override;
    void OnIconReset() override { badge_.Reset(); }
private:
    static void Changed(void *ctx);
    static LRESULT CALLBACK WindowProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam);
    void Toggle();
    void Refresh();
    void RegisterShortcut();
    void LoadSettings();
    void SaveSettings() const;

    ModuleHost *host_ = nullptr;
    HWND owner_ = nullptr;
    HWND window_ = nullptr;     // message-only window for the hotkey
    bool started_ = false;
    bool hotkey_ = false;       // the chosen shortcut is registered
    unsigned shortcut_ = 0;     // index of the shortcut choice
    bool muted_ = false;
    bool has_input_ = false;
    bool unmute_on_quit_ = true;
    bool muted_by_app_ = false;  // the mute in effect was made by Mic (survives a crash)
    BadgeIcon badge_;
};
}
