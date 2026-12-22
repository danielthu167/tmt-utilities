// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#pragma once

#include "ModuleController.h"
#include "TrayIcons.h"

namespace tmt {
class CamController final : public ModuleController {
public:
    ~CamController() override { Shutdown(); }
    bool Create(ModuleHost *host, HWND window) override;
    void Shutdown() override;
    bool Tooltip(wchar_t *out, size_t capacity) override;
    std::vector<MenuEntry> MenuEntries() override;
    void OnCommand(UINT id) override;
    HICON TrayIcon() override;
    void OnIconReset() override { badge_.Reset(); }
private:
    static void Changed(void *ctx);
    static LRESULT CALLBACK ToastProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam);
    void Refresh(bool notify);
    void ShowToast();
    void HideToast();
    void LoadSettings();
    void SaveSettings() const;

    ModuleHost *host_ = nullptr;
    HWND toast_ = nullptr;        // "camera turned on" popup, while shown
    bool started_ = false;
    bool in_use_ = false;
    bool blocked_ = false;
    bool has_camera_ = false;
    bool notify_ = false;
    BadgeIcon badge_;
};
}
