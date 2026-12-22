// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "MicController.h"
#include "HubLink.h"
#include "Settings.h"
#include "Strings.h"
#include "resource.h"
extern "C" {
#include "mic_platform.h"
}

#include <cwchar>
#include <string>

namespace tmt {
namespace {
constexpr int kHotkeyId = 1;
constexpr wchar_t kClass[] = L"TMTMicController";
constexpr wchar_t kUnmuteOnQuitValue[] = L"UnmuteOnQuit";
constexpr wchar_t kMutedByAppValue[] = L"MutedByApp";
constexpr wchar_t kShortcutValue[] = L"Shortcut";
constexpr COLORREF kMutedDot = RGB(232, 17, 35);

// Shortcut choices, all on M like the macOS app. The first one is the default.
struct Shortcut {
    UINT modifiers;
    const wchar_t *label;
};
constexpr Shortcut kShortcuts[] = {
    { MOD_CONTROL | MOD_ALT, L"Ctrl+Alt+M" },
    { MOD_CONTROL | MOD_SHIFT, L"Ctrl+Shift+M" },
    { MOD_WIN | MOD_ALT, L"Win+Alt+M" },
};
constexpr unsigned kShortcutCount = sizeof(kShortcuts) / sizeof(kShortcuts[0]);
static_assert(IDM_MIC_SHORTCUT_LAST - IDM_MIC_SHORTCUT_FIRST + 1 == kShortcutCount,
              "one menu command per shortcut choice");

// "<shortcut> is used by another program".
std::wstring TakenNote(const wchar_t *label)
{
    std::wstring note = LoadStr(IDS_MIC_HOTKEY_TAKEN);
    size_t at = note.find(L"%ls");
    if (at != std::wstring::npos)
        note.replace(at, 3, label);
    return note;
}

const std::wstring &Subkey()
{
    static const std::wstring key = RegistrySubkey(TMT_PRODUCT_ID_W, TMT_IS_BETA != 0);
    return key;
}

bool ReadFlag(HKEY key, const wchar_t *name, bool fallback)
{
    DWORD value = 0, size = sizeof(value), type = 0;
    if (RegQueryValueExW(key, name, nullptr, &type, reinterpret_cast<BYTE *>(&value), &size) != ERROR_SUCCESS ||
        type != REG_DWORD)
        return fallback;
    return value != 0;
}

void WriteFlag(HKEY key, const wchar_t *name, bool flag)
{
    DWORD value = flag ? 1 : 0;
    RegSetValueExW(key, name, 0, REG_DWORD, reinterpret_cast<const BYTE *>(&value), sizeof(value));
}
}

bool MicController::Create(ModuleHost *host, HWND window)
{
    host_ = host;
    owner_ = window;
    LoadSettings();
    if (mic_platform_start(Changed, this) != 0)
        return false;
    started_ = true;
    // Left muted by Mic (crash, or Unmute on Quit off): follow it again so new devices get
    // muted. A mute the user made elsewhere is only displayed.
    if (muted_by_app_) {
        if (mic_platform_any_muted()) {
            mic_platform_set_muted(1);
        } else {
            muted_by_app_ = false;
            SaveSettings();
        }
    }

    // Not fatal: without the window or the hotkey the tray menu still mutes.
    WNDCLASSW wc = {};
    wc.lpfnWndProc = WindowProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = kClass;
    RegisterClassW(&wc);
    window_ = CreateWindowExW(0, kClass, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, wc.hInstance, this);
    // A shortcut another program owns is reported in the tooltip and the menu, never in a
    // dialog: Mic keeps working from the tray.
    RegisterShortcut();
    Refresh();
    if (!hotkey_)
        host_->TooltipChanged();   // Refresh() is silent when the device state did not change
    return true;
}

// Registers the chosen shortcut, replacing the one in effect.
void MicController::RegisterShortcut()
{
    if (!window_)
        return;
    if (hotkey_)
        UnregisterHotKey(window_, kHotkeyId);
    hotkey_ = RegisterHotKey(window_, kHotkeyId, kShortcuts[shortcut_].modifiers | MOD_NOREPEAT, 'M') != 0;
}

void MicController::Shutdown()
{
    if (window_) {
        if (hotkey_)
            UnregisterHotKey(window_, kHotkeyId);
        DestroyWindow(window_);
        window_ = nullptr;
    }
    hotkey_ = false;
    if (started_) {
        // Only Mic's own mute is undone (a mute or volume 0 set in Sound settings stays).
        // Not gated on is_muted(): a partial state is unmuted too, and volume-only endpoints
        // get their saved level back before the stash goes away with the process.
        if (unmute_on_quit_ && muted_by_app_) {
            mic_platform_set_muted(0);
            muted_by_app_ = false;
            SaveSettings();
        }
        mic_platform_stop();
        started_ = false;
    }
    host_ = nullptr;
}

LRESULT CALLBACK MicController::WindowProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam)
{
    auto *self = reinterpret_cast<MicController *>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
        self = static_cast<MicController *>(reinterpret_cast<CREATESTRUCTW *>(lparam)->lpCreateParams);
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    } else if (self && message == WM_HOTKEY && wparam == kHotkeyId) {
        self->Toggle();
        return 0;
    }
    return DefWindowProcW(window, message, wparam, lparam);
}

void MicController::Changed(void *ctx)
{
    static_cast<MicController *>(ctx)->Refresh();
}

// Re-reads the devices; the tooltip and the icon change only when the state did.
void MicController::Refresh()
{
    bool muted = mic_platform_is_muted() != 0;
    bool has_input = mic_platform_has_input() != 0;
    if (muted == muted_ && has_input == has_input_)
        return;
    muted_ = muted;
    has_input_ = has_input;
    // What the Hub shows on its own icon, as on macOS: nothing without a microphone.
    HubLink::SetModuleState(!has_input ? HUB_STATE_NONE : muted ? HUB_STATE_MIC_MUTED : HUB_STATE_MIC_LIVE);
    if (host_) {
        host_->TooltipChanged();
        host_->IconChanged();
    }
}

void MicController::Toggle()
{
    if (!started_ || !mic_platform_has_input())
        return;
    bool mute = !mic_platform_is_muted();
    // -1: no controllable device, so Mic's intent did not change; -2 (some writes failed) still counts.
    if (mic_platform_set_muted(mute ? 1 : 0) != -1 && muted_by_app_ != mute) {
        muted_by_app_ = mute;
        SaveSettings();
    }
    Refresh();
}

HICON MicController::TrayIcon()
{
    return has_input_ && muted_ ? badge_.Get(host_ ? host_->BaseIcon() : nullptr, kMutedDot) : nullptr;
}

bool MicController::Tooltip(wchar_t *out, size_t capacity)
{
    if (!out || capacity == 0)
        return false;
    unsigned id = !mic_platform_has_input() ? IDS_MIC_TOOLTIP_NONE
        : mic_platform_is_muted() ? IDS_MIC_TOOLTIP_MUTED : IDS_MIC_TOOLTIP_ON;
    std::wstring text = LoadStr(id);
    if (window_ && !hotkey_) {
        text += L'\n';
        text += TakenNote(kShortcuts[shortcut_].label);
    }
    std::wcsncpy(out, text.c_str(), capacity - 1);
    out[capacity - 1] = L'\0';
    return true;
}

std::vector<MenuEntry> MicController::MenuEntries()
{
    const wchar_t *label = kShortcuts[shortcut_].label;
    std::vector<MenuEntry> entries;
    // The shortcut is shown next to the row only while it works.
    std::wstring mute = LoadStr(IDS_MIC_MENU_MUTE);
    if (hotkey_) {
        mute += L'\t';
        mute += label;
    }
    entries.push_back(MenuEntry::MakeItem(IDM_MIC_TOGGLE_MUTE, std::move(mute), mic_platform_is_muted() != 0,
                                          mic_platform_has_input() == 0));
    std::vector<MenuEntry> shortcuts;
    for (unsigned i = 0; i < kShortcutCount; i++)
        shortcuts.push_back(MenuEntry::MakeItem(IDM_MIC_SHORTCUT_FIRST + i, kShortcuts[i].label, i == shortcut_));
    entries.push_back(MenuEntry::MakeSubmenu(LoadStr(IDS_MIC_MENU_SHORTCUT), std::move(shortcuts)));
    entries.push_back(
        MenuEntry::MakeItem(IDM_MIC_UNMUTE_ON_QUIT, LoadStr(IDS_MIC_MENU_UNMUTE_ON_QUIT), unmute_on_quit_));
    // A shortcut another program owns: say so here (a greyed row), never with a blocking dialog.
    if (window_ && !hotkey_)
        entries.push_back(MenuEntry::MakeItem(0, TakenNote(label), false, true));
    return entries;
}

void MicController::OnCommand(UINT id)
{
    if (id == IDM_MIC_TOGGLE_MUTE) {
        Toggle();
    } else if (id == IDM_MIC_UNMUTE_ON_QUIT) {
        unmute_on_quit_ = !unmute_on_quit_;
        SaveSettings();
    } else if (id >= IDM_MIC_SHORTCUT_FIRST && id <= IDM_MIC_SHORTCUT_LAST) {
        shortcut_ = id - IDM_MIC_SHORTCUT_FIRST;
        SaveSettings();
        RegisterShortcut();
        if (host_)
            host_->TooltipChanged();
    }
}

void MicController::LoadSettings()
{
    unmute_on_quit_ = true;
    muted_by_app_ = false;
    shortcut_ = 0;
    HKEY key;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, Subkey().c_str(), 0, KEY_READ, &key) != ERROR_SUCCESS)
        return;
    unmute_on_quit_ = ReadFlag(key, kUnmuteOnQuitValue, true);
    muted_by_app_ = ReadFlag(key, kMutedByAppValue, false);
    DWORD value = 0, size = sizeof(value), type = 0;
    if (RegQueryValueExW(key, kShortcutValue, nullptr, &type, reinterpret_cast<BYTE *>(&value), &size) ==
            ERROR_SUCCESS &&
        type == REG_DWORD && value < kShortcutCount)
        shortcut_ = value;
    RegCloseKey(key);
}

void MicController::SaveSettings() const
{
    HKEY key;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, Subkey().c_str(), 0, nullptr, 0, KEY_WRITE, nullptr, &key, nullptr) !=
        ERROR_SUCCESS)
        return;
    WriteFlag(key, kUnmuteOnQuitValue, unmute_on_quit_);
    WriteFlag(key, kMutedByAppValue, muted_by_app_);
    DWORD shortcut = shortcut_;
    RegSetValueExW(key, kShortcutValue, 0, REG_DWORD, reinterpret_cast<const BYTE *>(&shortcut), sizeof(shortcut));
    RegCloseKey(key);
}
}
