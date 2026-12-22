// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "HubController.h"

#include <objbase.h>

#include <cstring>
#include <cwchar>

#include "Settings.h"
#include "Strings.h"
#include "TrayIcons.h"
#include "resource.h"

extern "C" {
#include "hub_defaults.h"
}

namespace tmt {

static_assert(IDM_HUB_APP_BASE + HUB_APP_COUNT - 1 <= IDM_HUB_APP_LAST, "Hub app commands overflow their id range");
static_assert(IDM_HUB_QUIT_BASE + HUB_APP_COUNT - 1 <= IDM_HUB_QUIT_LAST, "Hub quit commands overflow their id range");
static_assert(IDM_HUB_ICON_BASE + HUB_APP_COUNT - 1 <= IDM_HUB_ICON_LAST, "Hub icon commands overflow their id range");

namespace {

// The colours Mic and Cam use on their own tray icons.
constexpr COLORREF kMicMutedDot = RGB(232, 17, 35);
constexpr COLORREF kCamInUseDot = RGB(232, 17, 35);
constexpr UINT kStateTimerMs = 2000;

// The one Hub of this process, for the thread timer (which carries no context).
HubController *g_hub = nullptr;

std::wstring AppRow(const HubAppInfo &info)
{
    wchar_t label[128];
    std::swprintf(label, sizeof(label) / sizeof(label[0]), LoadStr(IDS_HUB_APP_ROW).c_str(),
                  Utf8ToWide(info.app->name).c_str());
    std::wstring row = label;
    if (!info.version.empty())
        row += L" " + info.version;   // locale-neutral, from the exe's version resource
    if (!info.installed)
        row += L" (" + LoadStr(IDS_HUB_NOT_INSTALLED) + L")";
    else if (info.running)
        row += L" (" + LoadStr(IDS_HUB_RUNNING) + L")";
    return row;
}

// Mic and Cam report a live state only while they run; any other state comes from no one else.
bool StateAllowed(const HubAppInfo &info, HubAppState state)
{
    if (state == HUB_STATE_NONE)
        return true;
    bool mic = state == HUB_STATE_MIC_MUTED || state == HUB_STATE_MIC_LIVE;
    const char *id = info.app->id;
    if (!info.running || !id)
        return false;
    return mic ? std::strcmp(id, "mic") == 0 : std::strcmp(id, "cam") == 0;
}

} // namespace

bool HubController::Create(ModuleHost *host, HWND window)
{
    host_ = host;
    window_ = window;
    g_hub = this;
    // ShellExecute wants COM initialized on the calling thread.
    com_ready_ = SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED));
    apps_.Scan();
    announced_.assign(apps_.Apps().size(), Announced());
    if (!link_.Create(GetModuleHandleW(nullptr), [this](HubMessage m, const HubWire &w, HWND from) { OnMessage(m, w, from); }))
        return false;
    RequestAnnounce();
    return true;
}

void HubController::Shutdown()
{
    if (state_timer_) {
        KillTimer(nullptr, state_timer_);
        state_timer_ = 0;
    }
    if (g_hub == this)
        g_hub = nullptr;
    host_ = nullptr;
    if (state_icon_) {
        DestroyIcon(state_icon_);
        state_icon_ = nullptr;
    }
    link_.Destroy();
    if (com_ready_) {
        com_ready_ = false;
        CoUninitialize();
    }
}

bool HubController::Tooltip(wchar_t *out, size_t capacity)
{
    if (!out || capacity == 0)
        return false;
    // The app name, then one line per dot on the icon. Nothing to add: the host shows the name.
    std::wstring text;
    if (StateOf("mic") == HUB_STATE_MIC_MUTED)
        text += L"\n" + LoadStr(IDS_HUB_TOOLTIP_MIC_MUTED);
    if (StateOf("cam") == HUB_STATE_CAM_IN_USE)
        text += L"\n" + LoadStr(IDS_HUB_TOOLTIP_CAM_IN_USE);
    if (!text.empty())
        text.insert(0, TMT_APP_NAME_W);
    std::wcsncpy(out, text.c_str(), capacity - 1);
    out[capacity - 1] = L'\0';
    return true;
}

HubAppState HubController::StateOf(const char *id) const
{
    size_t index = apps_.Find(id);
    return index < announced_.size() ? announced_[index].state : HUB_STATE_NONE;
}

HICON HubController::TrayIcon()
{
    bool mic = StateOf("mic") == HUB_STATE_MIC_MUTED, cam = StateOf("cam") == HUB_STATE_CAM_IN_USE;
    if (!mic && !cam)
        return nullptr;   // the plain product icon
    if (state_icon_ && mic == icon_mic_ && cam == icon_cam_)
        return state_icon_;
    if (state_icon_)
        DestroyIcon(state_icon_);
    IconDot dots[2];
    size_t count = 0;
    if (mic)
        dots[count++] = { IconCorner::BottomRight, kMicMutedDot };
    if (cam)
        dots[count++] = { IconCorner::TopRight, kCamInUseDot };
    state_icon_ = MakeDottedIcon(host_ ? host_->BaseIcon() : nullptr, dots, count);
    icon_mic_ = mic;
    icon_cam_ = cam;
    return state_icon_;
}

void HubController::OnIconReset()
{
    // Built from the old base icon: draw it again at the new size.
    if (state_icon_)
        DestroyIcon(state_icon_);
    state_icon_ = nullptr;
}

// A Mic or Cam state changed: redraw the icon and keep watching while a dot shows.
void HubController::StatesChanged()
{
    bool any = StateOf("mic") != HUB_STATE_NONE || StateOf("cam") != HUB_STATE_NONE;
    if (any && !state_timer_) {
        state_timer_ = SetTimer(nullptr, 0, kStateTimerMs, StateTimer);
    } else if (!any && state_timer_) {
        KillTimer(nullptr, state_timer_);
        state_timer_ = 0;
    }
    if (host_) {
        host_->IconChanged();
        host_->TooltipChanged();
    }
}

void CALLBACK HubController::StateTimer(HWND, UINT, UINT_PTR id, DWORD)
{
    if (g_hub && id == g_hub->state_timer_)
        g_hub->DropStoppedStates();
}

// The dots are a privacy indicator: an app that stopped (quit or crashed) says nothing any more.
void HubController::DropStoppedStates()
{
    bool changed = false;
    for (size_t i = 0; i < apps_.Apps().size() && i < announced_.size(); i++) {
        if (announced_[i].state != HUB_STATE_NONE && !HubApps::IsRunning(apps_.Apps()[i].channel_name)) {
            announced_[i].state = HUB_STATE_NONE;
            changed = true;
        }
    }
    if (changed)
        StatesChanged();
}

std::vector<MenuEntry> HubController::MenuEntries()
{
    apps_.Scan();
    announced_.resize(apps_.Apps().size());
    DropStoppedStates();
    RequestAnnounce();

    std::vector<MenuEntry> entries;
    entries.push_back(MenuEntry::MakeItem(0, LoadStr(IDS_HUB_MENU_HEADER), false, true));
    for (size_t i = 0; i < apps_.Apps().size(); i++) {
        const HubAppInfo &info = apps_.Apps()[i];
        UINT open = static_cast<UINT>(IDM_HUB_APP_BASE + i);
        if (info.running) {
            // Open / Quit and the icon switch, like the macOS Hub's card; the switch shows what
            // the app last announced.
            entries.push_back(MenuEntry::MakeSubmenu(AppRow(info), {
                MenuEntry::MakeItem(open, LoadStr(IDS_HUB_MENU_OPEN)),
                MenuEntry::MakeItem(static_cast<UINT>(IDM_HUB_ICON_BASE + i), LoadStr(IDS_HUB_MENU_SHOW_ICON),
                                    i < announced_.size() && announced_[i].icon),
                MenuEntry::MakeSeparator(),
                MenuEntry::MakeItem(static_cast<UINT>(IDM_HUB_QUIT_BASE + i), LoadStr(IDS_HUB_MENU_QUIT)),
            }));
        } else {
            // Clicking an installed, stopped app starts it.
            entries.push_back(MenuEntry::MakeItem(open, AppRow(info), false, !info.installed));
        }
    }
    entries.push_back(MenuEntry::MakeSeparator());
    entries.push_back(MenuEntry::MakeItem(IDM_HUB_START_ALL, LoadStr(IDS_HUB_MENU_START_ALL)));
    entries.push_back(MenuEntry::MakeItem(IDM_HUB_RESET, LoadStr(IDS_HUB_MENU_RESET)));
    return entries;
}

void HubController::OnCommand(UINT id)
{
    if (id >= IDM_HUB_APP_BASE && id <= IDM_HUB_APP_LAST) {
        size_t index = id - IDM_HUB_APP_BASE;
        if (index >= apps_.Apps().size())
            return;
        apps_.Rescan(index);
        if (apps_.Apps()[index].running)
            apps_.Show(index);   // as a click on its tray icon: its menu or its window
        else
            apps_.Open(index);
    } else if (id >= IDM_HUB_QUIT_BASE && id <= IDM_HUB_QUIT_LAST) {
        size_t index = id - IDM_HUB_QUIT_BASE;
        if (index < apps_.Apps().size())
            apps_.Quit(index);
    } else if (id >= IDM_HUB_ICON_BASE && id <= IDM_HUB_ICON_LAST) {
        size_t index = id - IDM_HUB_ICON_BASE;
        if (index >= apps_.Apps().size() || index >= announced_.size() || !apps_.Rescan(index) ||
            !apps_.Apps()[index].running)
            return;
        bool shown = !announced_[index].icon;
        HubWire wire;
        hub_wire_init(&wire);
        hub_wire_set(&wire, HUB_KEY_APP, apps_.Apps()[index].app->id);
        hub_wire_set(&wire, HUB_KEY_ICON, shown ? "1" : "0");
        // The app persists the choice and answers with an ANNOUNCE; OnMessage then reads the
        // new state from the app.
        if (HubLink::Send(apps_.Apps()[index].channel_name, HUB_MSG_SET_ICON, wire, link_.window()))
            announced_[index].icon = shown;
    } else if (id == IDM_HUB_START_ALL) {
        apps_.StartAll();
    } else if (id == IDM_HUB_RESET) {
        ResetToDefaults();
    }
}

// Every TMT app of this channel back to its first-install settings (user data stays), as the
// macOS Hub's Reset to Defaults does; Windows has no privacy grants to clear.
void HubController::ResetToDefaults()
{
    // "No" is the default button: a reset is never one keypress away.
    if (MessageBoxW(window_, LoadStr(IDS_HUB_RESET_CONFIRM).c_str(), TMT_APP_NAME_W,
                    MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2 | MB_SETFOREGROUND) != IDYES)
        return;
    std::vector<std::wstring> failed = apps_.ResetAll();

    // The Hub last: its own settings, then "Launch at startup" as on a first run (the Hub
    // defaults; a beta build never registers itself).
    HubApps::ResetSettings("hub", TMT_APP_NAME_W);
#if !TMT_IS_BETA
    HubDefaults defaults;
    hub_defaults_builtin(&defaults);
    if (defaults.launch_at_login)
        SetLaunchAtStartup(true);
    HKEY key;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, RegistrySubkey(L"hub", false).c_str(), 0, nullptr, 0, KEY_SET_VALUE, nullptr,
                        &key, nullptr) == ERROR_SUCCESS) {
        DWORD done = 1;   // the host's first-run marker: the default above is not applied twice
        RegSetValueExW(key, L"FirstRunDone", 0, REG_DWORD, reinterpret_cast<const BYTE *>(&done), sizeof(done));
        RegCloseKey(key);
    }
#endif

    apps_.Scan();
    announced_.assign(apps_.Apps().size(), Announced());
    StatesChanged();
    RequestAnnounce();   // the restarted apps also announce themselves once they are up

    if (failed.empty()) {
        MessageBoxW(window_, LoadStr(IDS_HUB_RESET_DONE).c_str(), TMT_APP_NAME_W, MB_OK | MB_ICONINFORMATION);
    } else {
        std::wstring names;
        for (const std::wstring &name : failed)
            names += (names.empty() ? L"" : L", ") + name;
        std::wstring text = LoadStr(IDS_HUB_RESET_FAILED);
        size_t at = text.find(L"%ls");
        if (at != std::wstring::npos)
            text.replace(at, 3, names);
        MessageBoxW(window_, text.c_str(), TMT_APP_NAME_W, MB_OK | MB_ICONWARNING);
    }
}

void HubController::RequestAnnounce()
{
    HubWire wire;
    hub_wire_init(&wire);
    for (const HubAppInfo &info : apps_.Apps()) {
        if (info.running)
            HubLink::Send(info.channel_name, HUB_MSG_REQUEST, wire, link_.window());
    }
}

// An ANNOUNCE only names an app whose status may have changed. Anyone running as the user can
// send one and choose every field of it (the sender window included), so nothing is taken
// from the message: the Hub looks up that app's link window itself, checks that the installed
// exe owns it and asks it (HubLink::Query). A forged ANNOUNCE therefore costs one question and
// changes nothing. Residual risk, accepted: a program that runs code inside the app's process
// answers as the app. An app that does not answer (hung, or built before Query) keeps the
// status the Hub last read.
void HubController::OnMessage(HubMessage message, const HubWire &wire, HWND)
{
    if (message != HUB_MSG_ANNOUNCE)
        return;
    size_t index = apps_.Find(hub_wire_get(&wire, HUB_KEY_APP));
    HubLinkStatus status;
    if (index == SIZE_MAX || !apps_.Rescan(index) || !HubLink::Query(apps_.LinkWindow(index), &status))
        return;
    HubAppState state = status.state;
    if (!StateAllowed(apps_.Apps()[index], state))
        state = HUB_STATE_NONE;
    if (index >= announced_.size())
        announced_.resize(apps_.Apps().size());
    announced_[index].icon = status.icon;
    if (announced_[index].state != state) {
        announced_[index].state = state;
        StatesChanged();
    }
}

} // namespace tmt
