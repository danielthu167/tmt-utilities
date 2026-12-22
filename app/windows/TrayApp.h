// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#pragma once
#include <windows.h>
#include <shellapi.h>

#include <memory>

#include "ModuleController.h"

namespace tmt {

// The generic host: owns the hidden window, tray icon, popup menu, startup entry and About.
// Everything product-specific lives in the ModuleController made by CreateController().
class TrayApp : public ModuleHost {
public:
    bool Create(HINSTANCE instance);
    void Destroy();

    void TooltipChanged() override;
    void IconChanged() override;
    HICON BaseIcon() const override { return icon_; }

private:
    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
    LRESULT Handle(UINT msg, WPARAM wp, LPARAM lp);

    void UpdateTooltip();
    void UpdateIcon();
    HICON CurrentIcon() const;
    bool AddIcon();
    bool TryAdd();
    void RemoveIcon();
    void StartAddRetry();
    void SetIconShown(bool shown);
    void OnAddRetry();
    UINT GuidFlag() const;
    void ShowMenu();
    void OnCommand(UINT id);

    HINSTANCE instance_ = nullptr;
    HWND hwnd_ = nullptr;
    UINT taskbar_created_ = 0;
    NOTIFYICONDATAW nid_ = {};
    HICON icon_ = nullptr;      // owned (LoadIconMetric); nullptr = stock fallback
    GUID guid_ = {};
    bool has_guid_ = false;
    bool icon_added_ = false;
    bool show_icon_ = true;     // the user's / Hub default choice (LoadShowIcon)
    int add_retries_ = 0;
    std::unique_ptr<ModuleController> controller_;
};

} // namespace tmt
