// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "BreakBanner.h"
#include "BreakScreen.h"
#include "BreakStore.h"
#include "ModuleController.h"
#include "TrayIcons.h"

extern "C" {
#include "break_timer.h"
}

namespace tmt {

// Break: one BreakTimer fed by a 5 s tick (1 s during a break), the tray menu and tooltip,
// the nudges and the break screen. Everything runs on the UI thread.
class BreakController : public ModuleController {
public:
    explicit BreakController(const std::wstring &product_id);
    ~BreakController() override { Shutdown(); }

    bool Create(ModuleHost *host, HWND window) override;
    void Shutdown() override;
    bool Tooltip(wchar_t *out, size_t capacity) override;
    std::vector<MenuEntry> MenuEntries() override;
    void OnCommand(UINT id) override;
    void OnResume() override;
    // An orange dot while a break is due (the macOS status item tints orange then).
    HICON TrayIcon() override;
    void OnIconReset() override { badge_.Reset(); }

    static LRESULT CALLBACK TimerProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam);

private:
    void Tick();
    void ScheduleTimer();
    void ApplyEvents(unsigned ev);
    void ApplyBreakScreen();
    void ApplyNudges();
    void OpenBreakScreen();
    void EndBreakFromScreen();
    void HandleAction(BreakAction action);
    BreakScreenState ScreenState() const;
    void SaveIfNeeded(unsigned ev);
    void Save();
    void UpdateStatus();
    std::wstring StatusText() const;
    std::wstring HeldReason() const;
    BreakConfig ConfigFromStore() const;
    void SetMinutes(const wchar_t *name, unsigned minutes);
    bool HasMusic() const;
    void PlayMusic();
    void ChooseMusic();

    BreakStore store_;
    BreakTimer timer_ = {};
    BreakScreen screen_;
    BreakNudge nudge_;
    ModuleHost *host_ = nullptr;
    HWND window_ = nullptr;      // the host's window (dialog owner)
    HWND timer_window_ = nullptr;   // message-only, receives WM_TIMER
    bool started_ = false;
    UINT tick_ms_ = 0;
    uint64_t last_save_awake_ms_ = 0;
    BreakStats saved_ = {};
    bool music_enabled_ = false;
    bool music_button_ = false;  // the screen offers Play Music
    std::wstring music_path_;
    std::wstring status_;
    bool tinted_ = false;        // the tray icon shows the due dot
    BadgeIcon badge_;
    std::wstring nudge_text_;
    std::vector<unsigned> work_options_, length_options_, idle_options_;
};

} // namespace tmt
