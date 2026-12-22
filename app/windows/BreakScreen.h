// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#pragma once
#include <windows.h>

#include <cstdint>
#include <functional>
#include <utility>
#include <vector>

#include "BreakCard.h"
#include "BreakKiosk.h"

namespace tmt {

// What the controller feeds the break screen (break-core values; strings come from IDS_BREAK_*).
struct BreakScreenState {
    uint64_t remaining_ms = 0;
    uint64_t elapsed_ms = 0;
    unsigned tip_index = 0;
    bool music_enabled = false;
};

// The break screen: one top-most window per monitor with the card on the monitor under the
// cursor, plus the kiosk keyboard lock while it is open. Use from the UI thread.
class BreakScreen {
public:
    BreakScreen() = default;
    ~BreakScreen() { Close(); }
    BreakScreen(const BreakScreen &) = delete;
    BreakScreen &operator=(const BreakScreen &) = delete;

    // End Break pressed / Play Music pressed. The callbacks may call Close().
    void SetOnEnd(std::function<void()> cb) { on_end_ = std::move(cb); }
    void SetOnMusic(std::function<void()> cb) { on_music_ = std::move(cb); }

    // Opens the windows and installs the kiosk hook; no-op when already open.
    bool Show(const BreakScreenState &state);
    // The controller's ~1 s refresh; the screen advances the values locally in between.
    void Update(const BreakScreenState &state);
    // Rebuilds the windows for the current monitors (resume; also done on WM_DISPLAYCHANGE).
    void Rebuild();
    // Closes the windows and removes the hook; idempotent (end of break, Shutdown, destructor).
    void Close();
    bool IsOpen() const { return open_; }

    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam);

private:
    struct Window {
        HWND hwnd;
        HMONITOR monitor;
    };
    LRESULT Handle(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam);
    void Build();
    void DestroyWindows();
    void Tick();
    void Paint(HWND hwnd);
    BreakCardState Current(int dpi) const;
    RECT CardRect(HWND hwnd, int dpi) const;
    HMONITOR CursorMonitor() const;
    HMONITOR MonitorOf(HWND hwnd) const;

    std::vector<Window> windows_;
    BreakKiosk kiosk_;
    BreakScreenState state_;
    ULONGLONG stamp_ = 0;   // GetTickCount64() when state_ was set
    HMONITOR card_monitor_ = nullptr;
    BreakCardButton hot_ = BreakCardButton::None;
    unsigned ticks_ = 0;
    bool open_ = false;
    std::function<void()> on_end_;
    std::function<void()> on_music_;
};

} // namespace tmt
