// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "TrayApp.h"

#include "HostWindow.h"
#include "HubLink.h"
#include "Products.h"
#include "Settings.h"
#include "Strings.h"
#include "resource.h"

extern "C" {
#include "hub_defaults.h"
#include "tmt_version.h"
}

#include <commctrl.h>

#include <cwchar>

namespace tmt {
namespace {

const UINT kTrayId = 1;
// IconChanged() may come from any thread; the icon is swapped on the UI thread.
const UINT kIconChangedMessage = WM_APP + 11;
// Retries NIM_ADD while the shell's tray is not ready yet (e.g. right after login).
const UINT_PTR kAddRetryTimer = 0x7A11;
const UINT kAddRetryMs = 2000;
const int kAddRetryMax = 30;   // ~60 s, then wait for TaskbarCreated only

// One stable tray GUID per product and channel: Windows keys the user's "show in taskbar"
// choice to it, and prod and beta must never share one. Never change an existing entry.
struct TrayGuid {
    const wchar_t *product;
    int beta;
    GUID guid;
};
const TrayGuid kTrayGuids[] = {
    {L"hub", 0, {0x0bfba1d7, 0x0320, 0x46d7, {0xae, 0x5b, 0xc6, 0xc5, 0x05, 0x9e, 0x75, 0xc2}}},
    {L"hub", 1, {0x4f124384, 0xce8b, 0x46fd, {0xa7, 0x40, 0x15, 0xe2, 0x6e, 0x6b, 0xef, 0x69}}},
    {L"pulse", 0, {0x95615931, 0xf7c5, 0x497b, {0xab, 0x64, 0x62, 0x01, 0xd8, 0xa5, 0x0e, 0xbf}}},
    {L"pulse", 1, {0x2a427cfa, 0xf51a, 0x45df, {0xb0, 0xbb, 0x7d, 0xbc, 0xb8, 0x82, 0x39, 0xa2}}},
    {L"clip", 0, {0x56da9bb9, 0x972f, 0x4476, {0xba, 0xb6, 0x68, 0x5e, 0x04, 0xde, 0xc7, 0x55}}},
    {L"clip", 1, {0xc87897dc, 0x3851, 0x4f2b, {0xa0, 0xd5, 0x81, 0xa1, 0x8c, 0x2c, 0x21, 0x1a}}},
    {L"snap", 0, {0x1ce14b1b, 0xde61, 0x4182, {0xb8, 0xee, 0x48, 0xfc, 0xdc, 0x8e, 0x83, 0x24}}},
    {L"snap", 1, {0x92a8cb7a, 0xfb45, 0x4e56, {0x98, 0x22, 0x1e, 0xd5, 0xa9, 0x6f, 0xbc, 0x22}}},
    {L"sweep", 0, {0x1e968882, 0xd28a, 0x4325, {0xa4, 0x92, 0xb4, 0xb9, 0x93, 0x7d, 0xbb, 0x15}}},
    {L"sweep", 1, {0x920e037f, 0x1a9e, 0x4a95, {0xb9, 0xc1, 0x9b, 0x22, 0xcd, 0xee, 0x58, 0xde}}},
    {L"mic", 0, {0x12a40b00, 0x3f5a, 0x404a, {0x81, 0x26, 0xcf, 0x6d, 0x56, 0x68, 0xfa, 0x69}}},
    {L"mic", 1, {0x86056ef6, 0x5ad5, 0x4c7e, {0xbf, 0xcc, 0xd4, 0xc0, 0x8a, 0xf3, 0x4b, 0x2f}}},
    {L"cam", 0, {0xdbadaf54, 0x968f, 0x469c, {0x8b, 0x59, 0x92, 0x26, 0x1c, 0x94, 0x99, 0x45}}},
    {L"cam", 1, {0x4eb01ee3, 0x2555, 0x481f, {0x9c, 0x8b, 0x70, 0xdb, 0xa5, 0xb9, 0x28, 0xcd}}},
    {L"wave", 0, {0x6a5bb444, 0xcff8, 0x4c9b, {0x99, 0x14, 0xda, 0x11, 0xa4, 0x03, 0xf0, 0x9a}}},
    {L"wave", 1, {0xc77d3be0, 0xf4db, 0x45a4, {0x89, 0x79, 0x26, 0x08, 0x45, 0x2c, 0x5a, 0xb4}}},
    {L"rec", 0, {0x2622e86e, 0x2716, 0x4c1f, {0xbb, 0x84, 0xa8, 0x5d, 0xc8, 0xa8, 0x03, 0xd1}}},
    {L"rec", 1, {0xf421902f, 0x06b6, 0x45a0, {0xa6, 0x26, 0xb2, 0xd2, 0x40, 0x60, 0x85, 0x01}}},
    {L"term", 0, {0xee5fc409, 0x85d4, 0x460c, {0xba, 0xc3, 0xd0, 0xec, 0x48, 0xe2, 0x83, 0xd2}}},
    {L"term", 1, {0x1badf0bf, 0x2d55, 0x4b46, {0xbd, 0x4a, 0xf7, 0xa6, 0x5b, 0xd0, 0xe1, 0x62}}},
    {L"break", 0, {0x537dd21d, 0xdb5b, 0x4e66, {0xb1, 0x6d, 0x72, 0xcd, 0x5b, 0x7a, 0xae, 0x85}}},
    {L"break", 1, {0x0e16d16f, 0x5484, 0x4e93, {0xa9, 0x49, 0x1a, 0xb2, 0x72, 0x6e, 0xe2, 0x14}}},
    {L"cal", 0, {0x08d63a58, 0xe6a1, 0x4e2d, {0x89, 0x24, 0xea, 0x1a, 0xce, 0xfc, 0x9d, 0x2f}}},
    {L"cal", 1, {0x1be2f8ec, 0x13a0, 0x4da9, {0xb9, 0xd0, 0x0f, 0x03, 0x8f, 0x10, 0x75, 0x7a}}},
};

// The GUID of the running product and channel; false (icon keyed by hWnd + uID) if missing.
bool FindTrayGuid(GUID *out)
{
    for (const TrayGuid &g : kTrayGuids) {
        if (g.beta == TMT_IS_BETA && std::wcscmp(g.product, TMT_PRODUCT_ID_W) == 0) {
            *out = g.guid;
            return true;
        }
    }
    return false;
}

// The product's icon at the tray's small-icon size for the current DPI (caller destroys it).
HICON LoadTrayIcon(HINSTANCE instance)
{
    HICON icon = nullptr;
    if (FAILED(LoadIconMetric(instance, MAKEINTRESOURCEW(IDI_TMT_APP), LIM_SMALL, &icon)) || !icon)
        icon = nullptr;
    return icon;
}

#ifndef TMT_CONTROLLER_HUB
// The module apps' side of the Hub channel (the Hub's controller owns its own link).
HubLink g_hub_link;
#endif

// Appends a controller's rows (recursively) to a popup menu.
void AppendEntries(HMENU menu, const std::vector<MenuEntry> &entries)
{
    for (const MenuEntry &e : entries) {
        switch (e.kind) {
        case MenuEntry::Separator:
            AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
            break;
        case MenuEntry::Submenu: {
            HMENU sub = CreatePopupMenu();
            AppendEntries(sub, e.children);
            AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(sub), e.text.c_str());
            break;
        }
        case MenuEntry::Item:
            AppendMenuW(menu, MF_STRING | (e.checked ? MF_CHECKED : MF_UNCHECKED) | (e.grayed ? MF_GRAYED : 0),
                        e.id, e.text.c_str());
            break;
        }
    }
}

// First run of an installed (prod) app: "Launch at startup" starts as the Hub defaults say,
// like Open at Login on macOS (on, except Sweep, Term and Cal). Beta builds run from a build
// folder and never register themselves. Later runs keep whatever the user chose.
void ApplyFirstRunDefaults()
{
#if !TMT_IS_BETA
    HKEY key;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, RegistrySubkey(TMT_PRODUCT_ID_W, false).c_str(), 0, nullptr, 0,
                        KEY_QUERY_VALUE | KEY_SET_VALUE, nullptr, &key, nullptr) != ERROR_SUCCESS)
        return;
    DWORD done = 0, size = sizeof(done);
    if (RegQueryValueExW(key, L"FirstRunDone", nullptr, nullptr, reinterpret_cast<BYTE *>(&done), &size) !=
            ERROR_SUCCESS ||
        !done) {
        HubDefaults defaults;
        hub_defaults_builtin(&defaults);
        int launch = defaults.launch_at_login;   // the Hub is not in the catalog: the common value
        if (const HubAppDefaults *app = hub_defaults_app(&defaults, WideToUtf8(TMT_PRODUCT_ID_W).c_str()))
            launch = app->launch_at_login;
        if (!launch || SetLaunchAtStartup(true)) {
            done = 1;
            RegSetValueExW(key, L"FirstRunDone", 0, REG_DWORD, reinterpret_cast<const BYTE *>(&done), sizeof(done));
        }
    }
    RegCloseKey(key);
#endif
}

// Whether this app shows its tray icon. As on macOS, the Hub defaults decide until the user flips
// the Hub's "Show icon" switch: only Pulse shows one (its live tooltip); the other module apps
// run without one and are reached from the Hub, or by starting them again (main.cpp). The Hub
// itself always shows its icon.
const wchar_t kShowIconValue[] = L"ShowIcon";

bool LoadShowIcon()
{
#ifdef TMT_CONTROLLER_HUB
    return true;
#else
    HubDefaults defaults;
    hub_defaults_builtin(&defaults);
    const HubAppDefaults *app = hub_defaults_app(&defaults, WideToUtf8(TMT_PRODUCT_ID_W).c_str());
    bool shown = !app || app->show_icon != 0;
    HKEY key;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, RegistrySubkey(TMT_PRODUCT_ID_W, TMT_IS_BETA != 0).c_str(), 0, KEY_READ,
                      &key) == ERROR_SUCCESS) {
        DWORD value = 0, type = 0, size = sizeof(value);
        if (RegQueryValueExW(key, kShowIconValue, nullptr, &type, reinterpret_cast<BYTE *>(&value), &size) ==
                ERROR_SUCCESS &&
            type == REG_DWORD)
            shown = value != 0;
        RegCloseKey(key);
    }
    return shown;
#endif
}

void SaveShowIcon(bool shown)
{
    HKEY key;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, RegistrySubkey(TMT_PRODUCT_ID_W, TMT_IS_BETA != 0).c_str(), 0, nullptr, 0,
                        KEY_SET_VALUE, nullptr, &key, nullptr) != ERROR_SUCCESS)
        return;
    DWORD value = shown ? 1 : 0;
    RegSetValueExW(key, kShowIconValue, 0, REG_DWORD, reinterpret_cast<const BYTE *>(&value), sizeof(value));
    RegCloseKey(key);
}

} // namespace

bool TrayApp::Create(HINSTANCE instance)
{
    instance_ = instance;
    controller_ = CreateController(TMT_PRODUCT_ID_W);
    if (!controller_)
        return false;

    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = WndProc;
    wc.hInstance = instance;
    wc.lpszClassName = kHostWindowClass;
    if (!RegisterClassExW(&wc))
        return false;

    // A hidden top-level window (not HWND_MESSAGE) so it receives the
    // TaskbarCreated broadcast and WM_POWERBROADCAST.
    hwnd_ = CreateWindowExW(0, kHostWindowClass, TMT_APP_NAME_W, 0, 0, 0, 0, 0, nullptr, nullptr, instance, this);
    if (!hwnd_)
        return false;
    taskbar_created_ = RegisterWindowMessageW(L"TaskbarCreated");
    // An elevated instance would otherwise never get the broadcast (UIPI) after Explorer restarts.
    if (taskbar_created_)
        ChangeWindowMessageFilterEx(hwnd_, taskbar_created_, MSGFLT_ALLOW, nullptr);
    has_guid_ = FindTrayGuid(&guid_);
    icon_ = LoadTrayIcon(instance);
    show_icon_ = LoadShowIcon();
    // Not fatal: at login the shell's tray is often not ready yet. Keep running and retry
    // on a timer; TaskbarCreated also re-adds it once Explorer is up.
    if (!AddIcon())
        StartAddRetry();

    if (!controller_->Create(this, hwnd_))
        return false;
    ApplyFirstRunDefaults();
#ifndef TMT_CONTROLLER_HUB
    // Not fatal: without the link the app still works, the Hub just cannot see it.
    g_hub_link.SetIconHandlers([this] { return show_icon_; }, [this](bool shown) { SetIconShown(shown); });
    g_hub_link.SetPeerHandler([this](HubMessage message, const HubWire &wire, HWND sender) {
        if (controller_)
            controller_->OnPeerMessage(static_cast<int>(message), &wire, sender);
    });
    g_hub_link.Create(instance, nullptr);
#endif
    return true;
}

void TrayApp::SetIconShown(bool shown)
{
    if (shown == show_icon_)
        return;
    show_icon_ = shown;
    SaveShowIcon(shown);
    if (shown) {
        if (!AddIcon())
            StartAddRetry();
    } else {
        KillTimer(hwnd_, kAddRetryTimer);
        RemoveIcon();
    }
}

void TrayApp::Destroy()
{
#ifndef TMT_CONTROLLER_HUB
    g_hub_link.Destroy();
#endif
    if (controller_)
        controller_->Shutdown();  // stops callbacks before `this` goes away
    RemoveIcon();
    if (hwnd_) {
        KillTimer(hwnd_, kAddRetryTimer);
        DestroyWindow(hwnd_);
    }
    hwnd_ = nullptr;
    controller_.reset();   // drops state icons built from icon_
    if (icon_)
        DestroyIcon(icon_);
    icon_ = nullptr;
}

UINT TrayApp::GuidFlag() const
{
    // With a GUID every call must name the icon by it, not by hWnd + uID.
    return has_guid_ ? NIF_GUID : 0u;
}

bool TrayApp::AddIcon()
{
    if (icon_added_ || !show_icon_)
        return true;   // hidden on purpose: nothing to add or retry
    nid_ = {};
    nid_.cbSize = sizeof(nid_);
    nid_.hWnd = hwnd_;
    nid_.uID = kTrayId;
    nid_.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP | NIF_SHOWTIP | GuidFlag();
    nid_.guidItem = guid_;
    nid_.uCallbackMessage = kHostTrayMessage;
    nid_.hIcon = CurrentIcon();
    wcsncpy_s(nid_.szTip, TMT_APP_NAME_W, _TRUNCATE);
    if (!TryAdd()) {
        if (!has_guid_)
            return false;
        // A GUID entry left by a previous instance (crash, Explorer restart) makes NIM_ADD
        // fail: drop it by GUID and try once more.
        NOTIFYICONDATAW stale = {};
        stale.cbSize = sizeof(stale);
        stale.uFlags = NIF_GUID;
        stale.guidItem = guid_;
        Shell_NotifyIconW(NIM_DELETE, &stale);
        if (!TryAdd()) {
            // The shell binds the GUID of an unsigned exe to the path that first used it, so
            // the same app run from another folder can never add it. While the shell is up,
            // drop the GUID for this process and key the icon by hWnd + uID instead: an app
            // left running with no icon would have no menu, no Exit, and block relaunches.
            if (!FindWindowW(L"Shell_TrayWnd", nullptr))
                return false;   // shell not ready yet: the retry timer / TaskbarCreated retries
            has_guid_ = false;
            nid_.uFlags &= ~static_cast<UINT>(NIF_GUID);
            nid_.guidItem = GUID{};
            if (!TryAdd())
                return false;
        }
    }
    icon_added_ = true;
    nid_.uVersion = NOTIFYICON_VERSION_4;
    Shell_NotifyIconW(NIM_SETVERSION, &nid_);
    UpdateTooltip();   // the controller's text, if it has any yet
    return true;
}

bool TrayApp::TryAdd()
{
    if (Shell_NotifyIconW(NIM_ADD, &nid_))
        return true;
    // Right after login NIM_ADD can time out although the shell did add the icon: if a modify
    // of the same icon succeeds, it exists (otherwise it would stay as a ghost at exit).
    return GetLastError() == ERROR_TIMEOUT && Shell_NotifyIconW(NIM_MODIFY, &nid_);
}

void TrayApp::RemoveIcon()
{
    if (!icon_added_)
        return;
    nid_.uFlags = GuidFlag();
    Shell_NotifyIconW(NIM_DELETE, &nid_);
    icon_added_ = false;
}

void TrayApp::StartAddRetry()
{
    add_retries_ = 0;
    if (hwnd_)
        SetTimer(hwnd_, kAddRetryTimer, kAddRetryMs, nullptr);
}

void TrayApp::OnAddRetry()
{
    if (AddIcon() || ++add_retries_ >= kAddRetryMax)
        KillTimer(hwnd_, kAddRetryTimer);   // given up: TaskbarCreated still re-adds it
}

void TrayApp::TooltipChanged()
{
    UpdateTooltip();
}

void TrayApp::IconChanged()
{
    if (hwnd_)
        PostMessageW(hwnd_, kIconChangedMessage, 0, 0);
}

HICON TrayApp::CurrentIcon() const
{
    if (controller_) {
        if (HICON state = controller_->TrayIcon())
            return state;
    }
    return icon_ ? icon_ : LoadIconW(nullptr, IDI_APPLICATION);
}

void TrayApp::UpdateIcon()
{
    if (!icon_added_)
        return;   // AddIcon() picks up the current icon once the icon exists
    nid_.hIcon = CurrentIcon();
    nid_.uFlags = NIF_ICON | GuidFlag();
    Shell_NotifyIconW(NIM_MODIFY, &nid_);
}

void TrayApp::UpdateTooltip()
{
    if (!icon_added_)
        return;   // AddIcon() pulls the current text once the icon exists
    // The controller writes straight into szTip (no allocation: this runs on every changed tick).
    if (!controller_ || !controller_->Tooltip(nid_.szTip, sizeof(nid_.szTip) / sizeof(nid_.szTip[0])))
        return;   // no text yet: keep the tip AddIcon set
    if (nid_.szTip[0] == L'\0')   // everything hidden: show the app name, not a stale tip
        wcsncpy_s(nid_.szTip, TMT_APP_NAME_W, _TRUNCATE);
    nid_.uFlags = NIF_TIP | NIF_SHOWTIP | GuidFlag();
    Shell_NotifyIconW(NIM_MODIFY, &nid_);
}

void TrayApp::ShowMenu()
{
    HMENU menu = CreatePopupMenu();
    AppendEntries(menu, controller_->MenuEntries());

    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING | (IsLaunchAtStartupEnabled() ? MF_CHECKED : MF_UNCHECKED), IDM_SHARED_LAUNCH_STARTUP,
                LoadStr(IDS_SHARED_MENU_LAUNCH_STARTUP).c_str());
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, IDM_SHARED_ABOUT, LoadStrWithAppName(IDS_SHARED_MENU_ABOUT).c_str());
    AppendMenuW(menu, MF_STRING, IDM_SHARED_EXIT, LoadStrWithAppName(IDS_SHARED_MENU_EXIT).c_str());

    POINT pt;
    GetCursorPos(&pt);
    SetForegroundWindow(hwnd_);  // required so the menu closes on outside click
    UINT cmd = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_NONOTIFY, pt.x, pt.y, 0, hwnd_, nullptr);
    PostMessageW(hwnd_, WM_NULL, 0, 0);
    DestroyMenu(menu);  // also destroys the submenus
    if (cmd)
        OnCommand(cmd);
}

void TrayApp::OnCommand(UINT id)
{
    switch (id) {
    case IDM_SHARED_LAUNCH_STARTUP:
        if (!SetLaunchAtStartup(!IsLaunchAtStartupEnabled()))
            MessageBoxW(hwnd_, LoadStr(IDS_SHARED_ERROR_LAUNCH_STARTUP).c_str(), TMT_APP_NAME_W, MB_OK | MB_ICONWARNING);
        break;
    case IDM_SHARED_ABOUT: {
        wchar_t text[256];
        std::swprintf(text, 256, LoadStr(IDS_SHARED_ABOUT_TEXT).c_str(), TMT_APP_NAME_W, Utf8ToWide(TMT_APP_VERSION_DISPLAY).c_str());
        MessageBoxW(hwnd_, text, LoadStrWithAppName(IDS_SHARED_ABOUT_TITLE).c_str(), MB_OK | MB_ICONINFORMATION);
        break;
    }
    case IDM_SHARED_EXIT:
        PostQuitMessage(0);
        break;
    default:
        controller_->OnCommand(id);
        break;
    }
}

LRESULT CALLBACK TrayApp::WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_NCCREATE) {
        auto *cs = reinterpret_cast<CREATESTRUCTW *>(lp);
        auto *created = static_cast<TrayApp *>(cs->lpCreateParams);
        // hwnd_ must be valid before CreateWindowExW returns: Handle() passes
        // it to DefWindowProcW, and WM_NCCREATE failing aborts creation.
        created->hwnd_ = hwnd;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(created));
    }
    auto *self = reinterpret_cast<TrayApp *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    return self ? self->Handle(msg, wp, lp) : DefWindowProcW(hwnd, msg, wp, lp);
}

LRESULT TrayApp::Handle(UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == taskbar_created_ && taskbar_created_ != 0) {
        // Explorer restarted: delete first so a stale entry does not make NIM_ADD fail, and
        // reload the icon in case the DPI changed meanwhile. (A DPI change alone does not
        // send TaskbarCreated; the icon then keeps its size until the next restart.)
        KillTimer(hwnd_, kAddRetryTimer);
        RemoveIcon();
        if (HICON fresh = LoadTrayIcon(instance_)) {
            if (controller_)
                controller_->OnIconReset();   // state icons were built from the old one
            if (icon_)
                DestroyIcon(icon_);
            icon_ = fresh;
        }
        if (!AddIcon())
            StartAddRetry();
        return 0;
    }
    switch (msg) {
    case kIconChangedMessage:
        UpdateIcon();
        return 0;
    case WM_CLOSE:
        // Restart Manager, an installer or the Hub's Quit: end the app. The default would only
        // destroy the hidden window and leave the process running with no icon, holding the
        // single-instance mutex so the app could not be started again.
        PostQuitMessage(0);
        return 0;
    case WM_TIMECHANGE:
        if (controller_)
            controller_->OnTimeChange();
        return 0;
    case WM_TIMER:
        if (wp == kAddRetryTimer) {
            OnAddRetry();
            return 0;
        }
        break;
    case kHostTrayMessage:
        // NOTIFYICON_VERSION_4: the event is in LOWORD(lParam).
        if (LOWORD(lp) == WM_CONTEXTMENU) {
            ShowMenu();
        } else if (LOWORD(lp) == NIN_SELECT || LOWORD(lp) == NIN_KEYSELECT) {
            if (!(controller_ && controller_->OnTrayClick()))
                ShowMenu();
        }
        return 0;
    case WM_POWERBROADCAST:
        if (wp == PBT_APMRESUMEAUTOMATIC && controller_)
            controller_->OnResume();
        return TRUE;
    case WM_ENDSESSION:
        // Logoff/shutdown: stop the module and remove the icon immediately
        // so neither a worker thread nor the icon lingers while the
        // process is torn down by the session manager.
        if (wp == TRUE) {
            if (controller_)
                controller_->Shutdown();
            KillTimer(hwnd_, kAddRetryTimer);
            RemoveIcon();
            return 0;
        }
        break;
    }
    return DefWindowProcW(hwnd_, msg, wp, lp);
}

} // namespace tmt
