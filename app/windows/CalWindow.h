// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#pragma once
#include <windows.h>

#include <memory>

namespace tmt {

// Cal's calendar popup: a month grid, the selected day's details and a solar <-> lunar
// converter, drawn with GDI. Everything runs on the UI thread. The popup closes when it loses
// activation; a click within 300 ms of that close only toggles it shut, so the tray click that
// deactivated it does not reopen it.
class CalWindow {
public:
    CalWindow();
    ~CalWindow();
    CalWindow(const CalWindow &) = delete;
    CalWindow &operator=(const CalWindow &) = delete;

    // Opens the popup on today (next to the tray, inside the work area), or closes it when it
    // is open or was closed by deactivation less than 300 ms ago. `owner` is the host's hidden
    // window. Returns true when the call left the popup open.
    bool Toggle(HWND owner);
    // Opens the popup on today when closed; brings it to the front when open.
    void Open(HWND owner);
    // Destroys the popup. Idempotent.
    void Close();
    bool IsOpen() const;
    // The day or a setting changed: recomputes today's marker and repaints. No-op when closed.
    void Refresh();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace tmt
