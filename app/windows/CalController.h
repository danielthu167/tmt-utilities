// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#pragma once
#include <string>
#include <vector>

#include "CalWindow.h"
#include "ModuleController.h"

namespace tmt {

// Cal: today's day number drawn into the tray icon (the lunar day, with the lunar month under
// it on larger icons, or the solar day: cal_text_icon maps the format setting) and the full
// date in the tooltip, both refreshed at local midnight (each minute with the time), on resume
// and when the clock or time zone changes; the calendar popup opened by a left-click.
class CalController : public ModuleController {
public:
    explicit CalController(const std::wstring &product_id);
    ~CalController() override { Shutdown(); }

    bool Create(ModuleHost *host, HWND window) override;
    void Shutdown() override;
    bool Tooltip(wchar_t *out, size_t capacity) override;
    std::vector<MenuEntry> MenuEntries() override;
    void OnCommand(UINT id) override;
    bool OnTrayClick() override;
    void OnResume() override;
    void OnTimeChange() override;
    HICON TrayIcon() override;
    void OnIconReset() override;

    static LRESULT CALLBACK TimerProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam);

private:
    void Refresh();
    void ScheduleTimer();
    void LoadSettings();
    void SaveSettings() const;
    bool ShowsTime() const;

    std::wstring subkey_;
    ModuleHost *host_ = nullptr;
    HWND window_ = nullptr;         // the host's window (popup owner)
    HWND timer_window_ = nullptr;   // message-only, receives WM_TIMER
    bool started_ = false;
    int format_ = 0;                // cal.statusFormat: CAL_STATUS_*
    bool show_time_ = false;        // cal.showTime
    std::wstring tooltip_;
    std::string icon_day_;          // what the icon shows; empty: the app icon
    std::string icon_month_;
    int icon_px_ = 0;               // size the texts above were chosen for
    HICON icon_ = nullptr;          // owned; built on demand by TrayIcon()
    CalWindow popup_;
};

} // namespace tmt
