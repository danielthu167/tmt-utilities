// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "BreakKiosk.h"

namespace tmt {
namespace {

// The one hook of the process. Windows drops a hook whose callback is slower than
// LowLevelHooksTimeout, so HookProc only reads key state and returns.
HHOOK g_hook = nullptr;

bool KeyDown(int vk)
{
    return (GetAsyncKeyState(vk) & 0x8000) != 0;
}

} // namespace

bool BreakKioskBlocks(DWORD vk, bool alt, bool ctrl)
{
    switch (vk) {
    case VK_LWIN:
    case VK_RWIN:
        return true;
    case VK_TAB:
        return alt;
    case VK_ESCAPE:
        return alt || ctrl;   // Alt+Esc, Ctrl+Esc and Ctrl+Shift+Esc
    default:
        return false;
    }
}

LRESULT CALLBACK BreakKiosk::HookProc(int code, WPARAM wparam, LPARAM lparam)
{
    if (code == HC_ACTION) {
        const KBDLLHOOKSTRUCT *key = reinterpret_cast<const KBDLLHOOKSTRUCT *>(lparam);
        (void)wparam;
        const bool alt = (key->flags & LLKHF_ALTDOWN) != 0 || KeyDown(VK_MENU);
        const bool ctrl = KeyDown(VK_CONTROL);
        if (BreakKioskBlocks(key->vkCode, alt, ctrl))
            return 1;
    }
    return CallNextHookEx(g_hook, code, wparam, lparam);
}

bool BreakKiosk::Install()
{
    if (hook_)
        return true;
    if (g_hook)
        return false;   // another object owns it: never a second hook
    g_hook = SetWindowsHookExW(WH_KEYBOARD_LL, HookProc, GetModuleHandleW(nullptr), 0);
    hook_ = g_hook;
    return hook_ != nullptr;
}

void BreakKiosk::Remove()
{
    if (!hook_)
        return;
    UnhookWindowsHookEx(hook_);
    if (g_hook == hook_)
        g_hook = nullptr;
    hook_ = nullptr;
}

} // namespace tmt
