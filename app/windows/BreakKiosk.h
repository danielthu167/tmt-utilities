// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#pragma once
#include <windows.h>

namespace tmt {

// True for the key combinations the kiosk lock swallows: Alt+Tab, Alt+Esc, both Win keys,
// Ctrl+Esc and Ctrl+Shift+Esc. Ctrl+Alt+Del never reaches a hook and is not listed.
bool BreakKioskBlocks(DWORD vk, bool alt, bool ctrl);

// Low-level keyboard hook that keeps the user on the break screen. No registry or policy
// change is made: the hook disappears with the process. Use from the UI thread (the hook needs
// its message loop). At most one hook exists per process, so a rebuild never installs a second.
class BreakKiosk {
public:
    BreakKiosk() = default;
    ~BreakKiosk() { Remove(); }
    BreakKiosk(const BreakKiosk &) = delete;
    BreakKiosk &operator=(const BreakKiosk &) = delete;

    // Installs the hook; true when this object owns it afterwards (also when already installed).
    bool Install();
    // Idempotent: close, Shutdown, WM_ENDSESSION (via Shutdown) and the destructor all reach it.
    void Remove();
    bool Installed() const { return hook_ != nullptr; }

private:
    static LRESULT CALLBACK HookProc(int code, WPARAM wparam, LPARAM lparam);
    HHOOK hook_ = nullptr;
};

} // namespace tmt
