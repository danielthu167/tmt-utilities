// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "SnapController.h"
#include "SnapReceipt.h"
#include "Strings.h"
#include "resource.h"
extern "C" {
#include "snap_cli.h"
#include "snap_platform.h"
#include "snap_shortcut.h"
#include "snap_windows.h"
}

#include <mmsystem.h>
#include <shlobj.h>

namespace tmt {
namespace {
constexpr UINT_PTR kCaptureTimer = 1;
constexpr UINT_PTR kMenuTimer = 2;
constexpr UINT kMenuDelayMs = 250;   // the tray menu fades out before the screen is frozen
constexpr UINT kHotkeyWarning = WM_APP + 1;
constexpr int kHotkeyArea = 1, kHotkeyScreen = 2;
constexpr wchar_t kEnabledValue[] = L"Enabled";
constexpr wchar_t kShortcutsValue[] = L"Shortcuts";
constexpr wchar_t kOutputSizeValue[] = L"OutputSize";
constexpr wchar_t kSaveToValue[] = L"SaveTo";
constexpr wchar_t kOutputFolderValue[] = L"OutputFolder";

SnapOutputSize OutputSize()
{
    return snap_output_from_key(WideToUtf8(SnapReadSetting(kOutputSizeValue, L"native")).c_str());
}

void PlayCaptureSound()
{
    // The user's "Asterisk" sound; silent when the scheme has none.
    PlaySoundW(L"SystemAsterisk", nullptr, SND_ALIAS | SND_ASYNC | SND_NODEFAULT);
}
}

bool SnapController::Create(ModuleHost *host, HWND window)
{
    host_ = host;
    owner_ = window;
    WNDCLASSW wc = {};
    wc.lpfnWndProc = WindowProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = kSnapMessageWindowClass;
    RegisterClassW(&wc);
    // Titled with the channel's app name: a second instance finds its own channel's window.
    window_ = CreateWindowExW(0, kSnapMessageWindowClass, TMT_APP_NAME_W, 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr,
                              wc.hInstance, this);
    if (!window_)
        return false;
    enabled_ = SnapReadNumber(kEnabledValue, 1) != 0;
    pair_ = snap_shortcut_index(static_cast<long>(SnapReadNumber(kShortcutsValue, 0)));
    RegisterHotkeys();
    SnapRegisterUrlScheme();
    if (SnapTakeLaunchUrl())
        PostMessageW(window_, SnapReceiptUrlMessage(), 0, 0);
    return true;
}

void SnapController::Shutdown()
{
    overlay_.Close();
    if (window_) {
        UnregisterHotkeys();
        KillTimer(window_, kCaptureTimer);
        KillTimer(window_, kMenuTimer);
        DestroyWindow(window_);
    }
    window_ = nullptr;
    snap_image_release(fallback_);
    fallback_ = nullptr;
}

void SnapController::UnregisterHotkeys()
{
    if (window_ && hotkeys_) {
        UnregisterHotKey(window_, kHotkeyArea);
        UnregisterHotKey(window_, kHotkeyScreen);
    }
    hotkeys_ = false;
}

// All or nothing: a half-registered pair would be confusing. When another program owns one of
// the two, Snap says so after startup (never a dialog inside Create) and keeps working from
// its menu.
void SnapController::RegisterHotkeys()
{
    UnregisterHotkeys();
    if (enabled_ && window_) {
        const SnapShortcutPair *pair = snap_shortcut_pair(pair_);
        UINT modifiers = MOD_NOREPEAT | ((pair->modifiers & SNAP_MOD_CTRL) ? MOD_CONTROL : 0u) |
                         ((pair->modifiers & SNAP_MOD_ALT) ? MOD_ALT : 0u) |
                         ((pair->modifiers & SNAP_MOD_SHIFT) ? MOD_SHIFT : 0u);
        bool area = RegisterHotKey(window_, kHotkeyArea, modifiers, static_cast<UINT>(pair->area_key)) != 0;
        bool screen = area && RegisterHotKey(window_, kHotkeyScreen, modifiers, static_cast<UINT>(pair->screen_key)) != 0;
        hotkeys_ = area && screen;
        if (!hotkeys_) {
            if (area)
                UnregisterHotKey(window_, kHotkeyArea);
            PostMessageW(window_, kHotkeyWarning, 0, 0);
        }
    }
    if (host_)
        host_->TooltipChanged();
}

std::wstring SnapController::ShortcutLabel(bool screen) const
{
    const SnapShortcutPair *pair = snap_shortcut_pair(pair_);
    char label[32];
    if (snap_shortcut_label(pair->modifiers, screen ? pair->screen_key : pair->area_key, label, sizeof(label)) < 0)
        return std::wstring();
    return Utf8ToWide(label);
}

bool SnapController::Tooltip(wchar_t *out, size_t capacity)
{
    if (capacity == 0)
        return false;
    std::wstring text = hotkeys_ ? LoadStrWithArg(IDS_SNAP_TOOLTIP, WideToUtf8(ShortcutLabel(false)).c_str())
                                 : LoadStr(IDS_SNAP_TOOLTIP_MENU);
    wcsncpy_s(out, capacity, text.c_str(), _TRUNCATE);
    return true;
}

std::vector<MenuEntry> SnapController::MenuEntries()
{
    std::wstring area = LoadStr(IDS_SNAP_MENU_AREA), screen = LoadStr(IDS_SNAP_MENU_SCREEN);
    if (hotkeys_) {
        area += L"\t" + ShortcutLabel(false);
        screen += L"\t" + ShortcutLabel(true);
    }
    std::vector<MenuEntry> pairs;
    for (int i = 0; i < SNAP_SHORTCUT_PAIR_COUNT; i++) {
        char label[80];
        if (snap_shortcut_pair_label(snap_shortcut_pair(i), label, sizeof(label)) < 0)
            continue;
        // A pair that could not be registered (another program owns it) shows no check mark;
        // while Snap is off the saved choice is shown, greyed.
        pairs.push_back(MenuEntry::MakeItem(IDM_SNAP_PAIR_BASE + static_cast<UINT>(i), Utf8ToWide(label),
                                            i == pair_ && (hotkeys_ || !enabled_), !enabled_));
    }
    SnapOutputSize size = OutputSize();
    std::vector<MenuEntry> sizes = {
        MenuEntry::MakeItem(IDM_SNAP_SIZE_BASE + SNAP_OUTPUT_NATIVE, LoadStr(IDS_SNAP_SIZE_NATIVE),
                            size == SNAP_OUTPUT_NATIVE),
        MenuEntry::MakeItem(IDM_SNAP_SIZE_BASE + SNAP_OUTPUT_1X, LoadStr(IDS_SNAP_SIZE_1X), size == SNAP_OUTPUT_1X),
        MenuEntry::MakeItem(IDM_SNAP_SIZE_BASE + SNAP_OUTPUT_2X, LoadStr(IDS_SNAP_SIZE_2X), size == SNAP_OUTPUT_2X),
    };
    bool custom = !SnapReadSetting(kOutputFolderValue, L"").empty();
    SnapSaveTo save_to = SnapSaveLocation();
    std::vector<MenuEntry> folders = {
        MenuEntry::MakeItem(IDM_SNAP_SAVE_DESKTOP, LoadStr(IDS_SNAP_SAVE_DESKTOP),
                            !custom && save_to == SnapSaveTo::Desktop),
        MenuEntry::MakeItem(IDM_SNAP_SAVE_PICTURES, LoadStr(IDS_SNAP_SAVE_PICTURES),
                            !custom && save_to == SnapSaveTo::Pictures),
    };
    return {
        MenuEntry::MakeItem(IDM_SNAP_AREA, area, false, !enabled_),
        MenuEntry::MakeItem(IDM_SNAP_SCREEN, screen, false, !enabled_),
        MenuEntry::MakeItem(IDM_SNAP_WINDOW, LoadStr(IDS_SNAP_MENU_WINDOW), false, !enabled_),
        MenuEntry::MakeSeparator(),
        MenuEntry::MakeItem(IDM_SNAP_ENABLE, LoadStr(IDS_SNAP_MENU_ENABLE), enabled_),
        MenuEntry::MakeSubmenu(LoadStr(IDS_SNAP_MENU_SHORTCUTS), std::move(pairs)),
        MenuEntry::MakeSubmenu(LoadStr(IDS_SNAP_MENU_SIZE), std::move(sizes)),
        MenuEntry::MakeSubmenu(LoadStr(IDS_SNAP_MENU_SAVE_TO), std::move(folders)),
        MenuEntry::MakeItem(IDM_SNAP_FOLDER, LoadStr(IDS_SNAP_MENU_FOLDER)),
    };
}

void SnapController::OnCommand(UINT id)
{
    if (id == IDM_SNAP_AREA || id == IDM_SNAP_WINDOW || id == IDM_SNAP_SCREEN) {
        if (!enabled_ || !window_)
            return;
        menu_command_ = id;
        SetTimer(window_, kMenuTimer, kMenuDelayMs, nullptr);
    } else if (id == IDM_SNAP_ENABLE) {
        enabled_ = !enabled_;
        SnapWriteNumber(kEnabledValue, enabled_ ? 1 : 0);
        RegisterHotkeys();   // off: the shortcuts are free for other programs again
    } else if (id >= IDM_SNAP_PAIR_BASE && id < IDM_SNAP_PAIR_BASE + SNAP_SHORTCUT_PAIR_COUNT) {
        pair_ = static_cast<int>(id - IDM_SNAP_PAIR_BASE);
        SnapWriteNumber(kShortcutsValue, static_cast<DWORD>(pair_));
        RegisterHotkeys();
    } else if (id >= IDM_SNAP_SIZE_BASE && id <= IDM_SNAP_SIZE_BASE + SNAP_OUTPUT_2X) {
        SnapWriteSetting(kOutputSizeValue,
                         Utf8ToWide(snap_output_key(static_cast<SnapOutputSize>(id - IDM_SNAP_SIZE_BASE))));
    } else if (id == IDM_SNAP_SAVE_DESKTOP || id == IDM_SNAP_SAVE_PICTURES) {
        SnapWriteSetting(kSaveToValue, id == IDM_SNAP_SAVE_PICTURES ? L"pictures" : L"desktop");
        SnapWriteSetting(kOutputFolderValue, L"");   // a hand-set folder gives way to the choice
    } else if (id == IDM_SNAP_FOLDER) {
        std::wstring folder = SnapOutputFolder();
        SHCreateDirectoryExW(nullptr, folder.c_str(), nullptr);
        ShellExecuteW(owner_, L"open", folder.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    }
}

void SnapController::Capture(UINT id)
{
    if (!enabled_ || overlay_.IsOpen() || fallback_)
        return;   // off, or a capture is already under way
    if (id == IDM_SNAP_SCREEN)
        CaptureScreen();
    else
        StartOverlay(id == IDM_SNAP_WINDOW ? SnapOverlay::Mode::Window : SnapOverlay::Mode::Area);
}

LRESULT CALLBACK SnapController::WindowProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam)
{
    auto *self = reinterpret_cast<SnapController *>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
        self = static_cast<SnapController *>(reinterpret_cast<CREATESTRUCTW *>(lparam)->lpCreateParams);
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    } else if (self && message == WM_HOTKEY) {
        // Straight away: what is on screen now (open menus included) is what gets frozen.
        self->Capture(wparam == kHotkeyArea ? IDM_SNAP_AREA : IDM_SNAP_SCREEN);
        return 0;
    } else if (self && message == WM_TIMER && wparam == kMenuTimer) {
        KillTimer(window, kMenuTimer);
        self->Capture(self->menu_command_);
        return 0;
    } else if (self && message == WM_TIMER && wparam == kCaptureTimer) {
        KillTimer(window, kCaptureTimer);   // the overlay has left the screen by now
        // The window on its own (covering windows left out); OnCaptured falls back to the cut
        // from the frozen screen when this fails.
        self->window_attempt_ = true;
        snap_capture_window(self->pending_.window_id, 1.0, OnCaptured, self);
        return 0;
    } else if (self && message == kHotkeyWarning) {
        if (!self->warning_open_ && !self->hotkeys_ && self->enabled_) {
            const SnapShortcutPair *pair = snap_shortcut_pair(self->pair_);
            char label[80] = "";
            snap_shortcut_pair_label(pair, label, sizeof(label));
            self->warning_open_ = true;
            MessageBoxW(self->owner_, LoadStrWithArg(IDS_SNAP_ERR_HOTKEY, label).c_str(), TMT_APP_NAME_W,
                        MB_OK | MB_ICONWARNING | MB_SETFOREGROUND);
            self->warning_open_ = false;
        }
        return 0;
    } else if (self && message != 0 && message == SnapReceiptUrlMessage()) {
        self->HandleReceiptUrl();
        return 0;
    }
    return DefWindowProcW(window, message, wparam, lparam);
}

// The window image covers the whole window; the highlight (and so the capture) is the window
// clipped to its monitor. Returns the cropped image (or `image` when no crop is needed).
SnapImage *SnapController::CropToPick(SnapImage *image) const
{
    SnapRect frame;
    if (!snap_windows_window_frame(pending_.window_id, &frame) ||
        snap_image_width(image) != static_cast<uint32_t>(frame.w) ||
        snap_image_height(image) != static_cast<uint32_t>(frame.h))
        return image;   // the window moved or resized: keep what was captured
    SnapPixelRect crop = { static_cast<int32_t>(pending_.source.x - frame.x),
                           static_cast<int32_t>(pending_.source.y - frame.y),
                           static_cast<int32_t>(pending_.source.w), static_cast<int32_t>(pending_.source.h) };
    if (crop.x == 0 && crop.y == 0 && crop.w == static_cast<int32_t>(frame.w) &&
        crop.h == static_cast<int32_t>(frame.h))
        return image;
    SnapImage *cropped = snap_image_crop(image, crop);
    if (!cropped)
        return image;
    snap_image_release(image);
    return cropped;
}

void SnapController::StartOverlay(SnapOverlay::Mode mode)
{
    if (!overlay_.Show(mode, [this](const SnapPick &pick, SnapImage *image) { OnPick(pick, image); }))
        Fail(IDS_SNAP_ERR_CAPTURE);
}

void SnapController::OnPick(const SnapPick &pick, SnapImage *image)
{
    if (pick.kind == SNAP_PICK_NONE) {
        snap_image_release(image);
        return;   // cancelled
    }
    scale_ = snap_windows_monitor_scale(pick.monitor_id);
    if (pick.kind == SNAP_PICK_WINDOW && window_) {
        pending_ = pick;
        fallback_ = image;
        SetTimer(window_, kCaptureTimer, 80, nullptr);
        return;
    }
    // An area or a whole display: exactly the pixels that were highlighted.
    if (image)
        Save(image, scale_);
    else
        Fail(IDS_SNAP_ERR_CAPTURE);
}

void SnapController::CaptureScreen()
{
    void *dpi = snap_windows_dpi_enter();
    POINT p;
    GetCursorPos(&p);
    std::vector<SnapMonitorInfo> monitors(16);
    monitors.resize(snap_windows_monitors(monitors.data(), monitors.size()));
    snap_windows_dpi_leave(dpi);
    int m = snap_overlay_monitor_at(monitors.data(), monitors.size(), { static_cast<double>(p.x), static_cast<double>(p.y) });
    if (m < 0) {
        Fail(IDS_SNAP_ERR_CAPTURE);
        return;
    }
    scale_ = snap_windows_monitor_scale(monitors[static_cast<size_t>(m)].id);
    snap_capture_display(monitors[static_cast<size_t>(m)].id, 0, 0, OnCaptured, this);
}

void SnapController::OnCaptured(SnapImage *image, int status, const char *, void *ctx)
{
    auto *self = static_cast<SnapController *>(ctx);
    bool window_attempt = self->window_attempt_;
    SnapImage *fallback = window_attempt ? self->fallback_ : nullptr;
    self->window_attempt_ = false;
    if (window_attempt)
        self->fallback_ = nullptr;
    if (status != SNAP_OK || !image) {
        snap_image_release(image);
        if (fallback)
            self->Save(fallback, self->scale_);   // the highlighted part of the frozen screen
        else
            self->Fail(IDS_SNAP_ERR_CAPTURE);
        return;
    }
    snap_image_release(fallback);
    self->Save(window_attempt ? self->CropToPick(image) : image, self->scale_);
}

// Takes ownership of image. scale is the capture's pixels per point (the monitor's DPI / 96).
void SnapController::Save(SnapImage *image, double scale)
{
    // An invalid plan or a failed resample falls back to the native capture on purpose.
    SnapImage *out = image;
    double out_scale = scale;
    SnapOutputPlan plan = {};
    if (snap_output_plan(snap_image_width(image), snap_image_height(image), scale, OutputSize(), &plan)) {
        SnapImage *scaled = plan.resample ? snap_image_scale(image, plan.width, plan.height) : nullptr;
        if (!plan.resample || scaled) {
            out = scaled ? scaled : image;
            out_scale = plan.scale;
        }
    }
    std::string utf8 = WideToUtf8(SnapNewOutputPath());
    bool saved = !utf8.empty() && snap_image_write_png(out, utf8.c_str(), out_scale) == SNAP_OK;
    bool copied = snap_image_copy_to_clipboard(out, out_scale, saved ? utf8.c_str() : nullptr) == SNAP_OK;
    if (out != image)
        snap_image_release(out);
    snap_image_release(image);
    if (saved || copied)
        PlayCaptureSound();
    if (!saved && copied)
        Fail(IDS_SNAP_CLIPBOARD_ONLY);
    else if (!saved)
        Fail(IDS_SNAP_ERR_SAVE);
}

void SnapController::Fail(unsigned int message_id)
{
    MessageBoxW(owner_, LoadStr(message_id).c_str(), TMT_APP_NAME_W, MB_OK | MB_ICONWARNING);
}

// Any web page may open the link: one run per interval, never a second message over the first.
void SnapController::HandleReceiptUrl()
{
    if (receipt_alert_open_ || !snap_url_accept(GetTickCount64() / 1000.0, &last_receipt_url_))
        return;
    unsigned error_id = IDS_SNAP_RECEIPT_SAVE_FAILED;
    if (SnapReceiptFromClipboard(&error_id)) {
        PlayCaptureSound();
        return;
    }
    std::wstring text = LoadStr(IDS_SNAP_RECEIPT_TITLE) + L"\n\n" + LoadStr(error_id);
    receipt_alert_open_ = true;
    MessageBoxW(owner_, text.c_str(), TMT_APP_NAME_W, MB_OK | MB_ICONWARNING | MB_SETFOREGROUND);
    receipt_alert_open_ = false;
}

}
