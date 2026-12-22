// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "RecController.h"

#include <dwmapi.h>
#include <knownfolders.h>
#include <shellapi.h>
#include <shlobj.h>

#include <cwchar>
#include <ctime>

#include "AppPeers.h"
#include "HubLink.h"
#include "Settings.h"
#include "Strings.h"
#include "resource.h"

extern "C" {
#include "rec_budget.h"
#include "rec_filename.h"
#include "rec_quick.h"
#include "rec_size.h"
#include "rec_time.h"
}

namespace tmt {
namespace {

const wchar_t kFolderValue[] = L"RecFolder";
const wchar_t kFormatValue[] = L"RecFormat";           // DWORD: 1 = HEVC, 0 = H.264
const wchar_t kModeValue[] = L"RecMode";               // DWORD: RecPanel::Mode
const wchar_t kSystemAudioValue[] = L"RecSystemAudio"; // DWORD 0 / 1, default 1
const wchar_t kMicrophoneValue[] = L"RecMicrophone";   // DWORD 0 / 1, default 0
const wchar_t kCursorValue[] = L"RecCursor";           // DWORD 0 / 1, default 1
const wchar_t kRevealValue[] = L"RecReveal";           // DWORD 0 / 1, default 1
const wchar_t kFpsValue[] = L"RecFps";                 // DWORD 30 / 60
const wchar_t kShortcutValue[] = L"RecShortcut";       // DWORD: index into kShortcuts, kShortcutCount = off
const wchar_t kMessageClass[] = L"TMTRecMessageWindow";
constexpr int kStartHotkeyId = 1, kStopHotkeyId = 2;
constexpr UINT kMsgPicked = WM_APP + 1;            // the picker overlay closed with a result
constexpr UINT kMsgCancelCountdown = WM_APP + 2;   // Esc on the countdown
const uint32_t kCountdownMs = 3000;
const UINT kCountdownTickMs = 100;
const UINT kRecordingTickMs = 250;
const unsigned kSpaceCheckTicks = 20;   // every 5 s while recording
const uint32_t kAudioBitsPerSecond = 160000;
const int kMinSide = 16;                // smaller picks are slips of the hand

// The start shortcuts, in the order of the macOS ones (Cmd+Shift+5, Option+Cmd+R) with
// Ctrl+Alt as the modifiers; the stop shortcut (macOS Cmd+Shift+E) exists only while a
// recording runs. Key names are the same in every language.
struct Shortcut {
    UINT key;
    const wchar_t *label;
};
const Shortcut kShortcuts[] = { { '5', L"Ctrl+Alt+5" }, { 'R', L"Ctrl+Alt+R" } };
constexpr int kShortcutCount = static_cast<int>(sizeof(kShortcuts) / sizeof(kShortcuts[0]));
const Shortcut kStopShortcut = { 'E', L"Ctrl+Alt+E" };
constexpr UINT kShortcutModifiers = MOD_CONTROL | MOD_ALT | MOD_NOREPEAT;

uint64_t NowMs()
{
    static LARGE_INTEGER freq = [] {
        LARGE_INTEGER f;
        QueryPerformanceFrequency(&f);
        return f;
    }();
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    return static_cast<uint64_t>(now.QuadPart) * 1000ULL / static_cast<uint64_t>(freq.QuadPart);
}

std::wstring VideosFolder()
{
    PWSTR raw = nullptr;
    std::wstring out;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Videos, KF_FLAG_DEFAULT, nullptr, &raw)) && raw)
        out = raw;
    CoTaskMemFree(raw);
    return out;
}

bool FileExists(const std::wstring &path)
{
    return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES;
}

std::wstring Format1(unsigned id, const wchar_t *value)
{
    wchar_t text[160] = {};
    std::swprintf(text, 160, LoadStr(id).c_str(), value);
    return text;
}

// "1920 x 1080" (with a multiplication sign): the size the video will have for this source.
std::wstring SizeSummary(int width, int height, bool hevc)
{
    RecSize fit = rec_fit_size(static_cast<uint32_t>(width > 0 ? width : 0), static_cast<uint32_t>(height > 0 ? height : 0),
                               hevc ? REC_MAX_SIDE_HEVC : REC_MAX_SIDE_H264);
    wchar_t text[48] = {};
    std::swprintf(text, 48, L"%u \u00D7 %u", fit.width, fit.height);
    return text;
}

} // namespace

RecController::RecController(const std::wstring &product_id) : subkey_(RegistrySubkey(product_id, TMT_IS_BETA != 0))
{
    rec_session_init(&session_, kCountdownMs);
}

bool RecController::Create(ModuleHost *host, HWND window)
{
    host_ = host;
    window_ = window;
    HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    com_inited_ = SUCCEEDED(hr);
    LoadSettings();
    hevc_available_ = RecRecorder::HevcAvailable();

    WNDCLASSW wc = {};
    wc.lpfnWndProc = MessageProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = kMessageClass;
    if (RegisterClassW(&wc) || GetLastError() == ERROR_CLASS_ALREADY_EXISTS)
        message_window_ =
            CreateWindowExW(0, kMessageClass, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, wc.hInstance, this);
    // The shortcut is optional: when another program owns it the menu says so and still works.
    RegisterStartHotkey();
    UpdateTip();
    return true;
}

void RecController::Shutdown()
{
    ClosePanel();
    countdown_.Close();
    if (session_.state == REC_RECORDING)
        StopRecording(true);
    else
        recorder_.Stop();
    session_.state = REC_IDLE;
    SetTick(0);
    frame_.Hide();
    active_ = false;
    SetStopHotkey(false);
    UnregisterStartHotkey();
    if (message_window_) {
        DestroyWindow(message_window_);
        message_window_ = nullptr;
    }
    if (com_inited_) {
        CoUninitialize();
        com_inited_ = false;
    }
}

bool RecController::Tooltip(wchar_t *out, size_t capacity)
{
    if (capacity == 0)
        return true;
    std::wcsncpy(out, tip_, capacity - 1);
    out[capacity - 1] = L'\0';
    return true;
}

std::vector<MenuEntry> RecController::MenuEntries()
{
    const bool idle = session_.state == REC_IDLE;
    const bool has_shortcut = shortcut_ < kShortcutCount;
    std::wstring toggle;
    if (idle) {
        toggle = LoadStr(IDS_REC_MENU_START);
        if (hotkey_)
            toggle += std::wstring(L"\t") + kShortcuts[shortcut_].label;
    } else if (session_.state == REC_COUNTDOWN) {
        toggle = LoadStr(IDS_REC_MENU_CANCEL);
    } else {
        toggle = LoadStr(IDS_REC_MENU_STOP);
        if (stop_hotkey_)
            toggle += std::wstring(L"\t") + kStopShortcut.label;
    }
    std::vector<MenuEntry> rows;
    rows.push_back(MenuEntry::MakeItem(IDM_REC_TOGGLE, toggle, false, session_.state == REC_FINISHING));
    if (has_shortcut && !hotkey_)   // said here, not in a dialog: the tray keeps working
        rows.push_back(MenuEntry::MakeItem(0, Format1(IDS_REC_SHORTCUT_BUSY, kShortcuts[shortcut_].label), false, true));
    rows.push_back(MenuEntry::MakeSeparator());
    rows.push_back(MenuEntry::MakeItem(IDM_REC_SYSTEM_AUDIO, LoadStr(IDS_REC_MENU_SYSTEM_AUDIO), system_audio_, !idle));
    rows.push_back(MenuEntry::MakeItem(IDM_REC_MICROPHONE, LoadStr(IDS_REC_MENU_MICROPHONE), microphone_, !idle));
    rows.push_back(MenuEntry::MakeItem(IDM_REC_CURSOR, LoadStr(IDS_REC_MENU_CURSOR), cursor_, !idle));
    std::vector<MenuEntry> rates;
    rates.push_back(MenuEntry::MakeItem(IDM_REC_FPS_30, Format1(IDS_REC_FPS_VALUE, L"30"), fps_ != 60, !idle));
    rates.push_back(MenuEntry::MakeItem(IDM_REC_FPS_60, Format1(IDS_REC_FPS_VALUE, L"60"), fps_ == 60, !idle));
    rows.push_back(MenuEntry::MakeSubmenu(LoadStr(IDS_REC_MENU_FPS), std::move(rates)));
    if (hevc_available_) {
        std::vector<MenuEntry> formats;
        formats.push_back(MenuEntry::MakeItem(IDM_REC_FORMAT_HEVC, LoadStr(IDS_REC_FORMAT_HEVC), hevc_, !idle));
        formats.push_back(MenuEntry::MakeItem(IDM_REC_FORMAT_H264, LoadStr(IDS_REC_FORMAT_H264), !hevc_, !idle));
        rows.push_back(MenuEntry::MakeSubmenu(LoadStr(IDS_REC_MENU_FORMAT), std::move(formats)));
    }
    std::vector<MenuEntry> shortcuts;
    for (int i = 0; i < kShortcutCount; i++)
        shortcuts.push_back(MenuEntry::MakeItem(IDM_REC_SHORTCUT_BASE + static_cast<UINT>(i), kShortcuts[i].label,
                                                shortcut_ == i && hotkey_, !idle));
    shortcuts.push_back(MenuEntry::MakeItem(IDM_REC_SHORTCUT_OFF, LoadStr(IDS_REC_SHORTCUT_OFF), !has_shortcut, !idle));
    rows.push_back(MenuEntry::MakeSubmenu(LoadStr(IDS_REC_MENU_SHORTCUTS), std::move(shortcuts)));
    rows.push_back(MenuEntry::MakeSeparator());
    rows.push_back(MenuEntry::MakeItem(IDM_REC_REVEAL, LoadStr(IDS_REC_MENU_REVEAL), reveal_));
    rows.push_back(MenuEntry::MakeItem(IDM_REC_CHOOSE_FOLDER, LoadStr(IDS_REC_MENU_CHOOSE_FOLDER), false, !idle));
    rows.push_back(MenuEntry::MakeItem(IDM_REC_OPEN_FOLDER, LoadStr(IDS_REC_MENU_OPEN_FOLDER)));
    return rows;
}

void RecController::OnCommand(UINT id)
{
    switch (id) {
    case IDM_REC_TOGGLE: Toggle(); return;
    case IDM_REC_OPEN_FOLDER: OpenFolder(); return;
    case IDM_REC_REVEAL:
        reveal_ = !reveal_;
        SaveDword(kRevealValue, reveal_ ? 1 : 0);
        return;
    default: break;
    }
    const bool ours = (id >= IDM_REC_CHOOSE_FOLDER && id <= IDM_REC_SHORTCUT_OFF) ||
                      (id >= IDM_REC_SHORTCUT_BASE && id < IDM_REC_SHORTCUT_BASE + static_cast<UINT>(kShortcutCount));
    if (!ours || session_.state != REC_IDLE)
        return;   // the rest are settings of the next recording
    ClosePanel();   // an open panel would keep showing the old choices
    switch (id) {
    case IDM_REC_CHOOSE_FOLDER: ChooseFolder(); break;
    case IDM_REC_FORMAT_HEVC:
    case IDM_REC_FORMAT_H264:
        hevc_ = id == IDM_REC_FORMAT_HEVC;
        SaveDword(kFormatValue, hevc_ ? 1 : 0);
        break;
    case IDM_REC_SYSTEM_AUDIO:
        system_audio_ = !system_audio_;
        SaveDword(kSystemAudioValue, system_audio_ ? 1 : 0);
        break;
    case IDM_REC_MICROPHONE:
        microphone_ = !microphone_;
        SaveDword(kMicrophoneValue, microphone_ ? 1 : 0);
        break;
    case IDM_REC_CURSOR:
        cursor_ = !cursor_;
        SaveDword(kCursorValue, cursor_ ? 1 : 0);
        break;
    case IDM_REC_FPS_30:
    case IDM_REC_FPS_60:
        fps_ = id == IDM_REC_FPS_60 ? 60 : 30;
        SaveDword(kFpsValue, fps_);
        break;
    default:
        shortcut_ = id == IDM_REC_SHORTCUT_OFF ? kShortcutCount : static_cast<int>(id - IDM_REC_SHORTCUT_BASE);
        SaveDword(kShortcutValue, static_cast<DWORD>(shortcut_));
        RegisterStartHotkey();
        if (shortcut_ < kShortcutCount && !hotkey_)   // the user just asked for it: answer now
            MessageBoxW(window_, Format1(IDS_REC_SHORTCUT_BUSY, kShortcuts[shortcut_].label).c_str(), TMT_APP_NAME_W,
                        MB_OK | MB_ICONWARNING);
        break;
    }
}

bool RecController::OnTrayClick()
{
    if (session_.state != REC_IDLE)
        return false;   // the menu, with Stop on top
    OpenPanel();
    return true;
}

VOID CALLBACK RecController::TimerProc(HWND, UINT, UINT_PTR id, DWORD)
{
    reinterpret_cast<RecController *>(id)->Tick();
}

LRESULT CALLBACK RecController::MessageProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam)
{
    auto *self = reinterpret_cast<RecController *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        self = static_cast<RecController *>(reinterpret_cast<CREATESTRUCTW *>(lparam)->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    } else if (self && msg == WM_HOTKEY) {
        if (wparam == kStartHotkeyId && self->session_.state != REC_FINISHING)
            self->Toggle();
        else if (wparam == kStopHotkeyId && self->session_.state == REC_RECORDING)
            self->StopRecording(false);
        return 0;
    } else if (self && msg == kMsgPicked) {
        self->OnPicked();
        return 0;
    } else if (self && msg == kMsgCancelCountdown) {
        self->CancelCountdown();
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wparam, lparam);
}

HICON RecController::TrayIcon()
{
    return active_ && host_ ? badge_.Get(host_->BaseIcon(), RGB(255, 59, 48)) : nullptr;
}

void RecController::UnregisterStartHotkey()
{
    if (hotkey_ && message_window_)
        UnregisterHotKey(message_window_, kStartHotkeyId);
    hotkey_ = false;
}

void RecController::RegisterStartHotkey()
{
    UnregisterStartHotkey();
    if (message_window_ && shortcut_ < kShortcutCount)
        hotkey_ = RegisterHotKey(message_window_, kStartHotkeyId, kShortcutModifiers, kShortcuts[shortcut_].key) != 0;
}

// Ctrl+Alt+E exists only while recording, so it never shadows other programs otherwise.
void RecController::SetStopHotkey(bool on)
{
    if (stop_hotkey_ && message_window_)
        UnregisterHotKey(message_window_, kStopHotkeyId);
    stop_hotkey_ = on && message_window_ &&
                   RegisterHotKey(message_window_, kStopHotkeyId, kShortcutModifiers, kStopShortcut.key) != 0;
}

HWND RecController::DialogOwner() const
{
    return panel_.IsOpen() ? panel_.Handle() : window_;
}

// (Re)starts the timer on the host window at `interval_ms`; 0 stops it. The timer id is `this`.
void RecController::SetTick(UINT interval_ms)
{
    if (timer_on_) {
        KillTimer(window_, reinterpret_cast<UINT_PTR>(this));
        timer_on_ = false;
    }
    if (interval_ms && window_ && SetTimer(window_, reinterpret_cast<UINT_PTR>(this), interval_ms, TimerProc))
        timer_on_ = true;
}

void RecController::Tick()
{
    uint64_t now = NowMs();
    if (session_.state == REC_COUNTDOWN) {
        countdown_.SetNumber(rec_session_countdown_left(&session_, now));
        if (rec_session_tick(&session_, now)) {
            countdown_.Close();
            BeginRecording();
        }
    } else if (session_.state == REC_RECORDING) {
        if (recorder_.ErrorCode() != RecRecorder::kNone || !recorder_.Running()) {
            StopRecording(false);   // an error, or the recorded window closed
            return;
        }
        if (QuickOwnerGone()) {
            StopRecording(false);   // Wave is gone without a REC_STOP: save what was recorded
            return;
        }
        if (run_.window) {   // the frame follows the window
            int x = 0, y = 0, width = 0, height = 0;
            HWND followed = static_cast<HWND>(run_.window);
            if (!IsIconic(followed) && RecRecorder::WindowFrame(followed, &x, &y, &width, &height)) {
                RECT rect = { x, y, x + width, y + height };
                frame_.Show(rect);
            } else {
                frame_.Hide();
            }
        }
        if (++ticks_ % kSpaceCheckTicks == 0 && !EnoughSpace(recorder_.BitsPerSecond(), REC_SPACE_RUN_SECONDS)) {
            StopRecording(false, IDS_REC_STOPPED_SPACE);
            return;
        }
    }
    UpdateTip();
}

// The start shortcut and the first menu row: open the panel, cancel the countdown, or stop.
void RecController::Toggle()
{
    switch (session_.state) {
    case REC_IDLE: OpenPanel(); break;
    case REC_COUNTDOWN: CancelCountdown(); break;
    case REC_RECORDING: StopRecording(false); break;
    default: break;
    }
}

void RecController::OpenPanel()
{
    if (session_.state != REC_IDLE || overlay_.IsOpen())
        return;
    if (panel_.IsOpen()) {
        panel_.SetVisible(true);
        return;
    }
    RecPanel::Events events;
    events.mode = [this](RecPanel::Mode mode) { ApplyMode(mode); };
    events.audio = [this] {
        system_audio_ = panel_.system_audio();
        microphone_ = panel_.microphone();
        SaveDword(kSystemAudioValue, system_audio_ ? 1 : 0);
        SaveDword(kMicrophoneValue, microphone_ ? 1 : 0);
    };
    events.record = [this] { Record(); };
    events.close = [this] { ClosePanel(); };
    if (!panel_.Create(mode_, system_audio_, microphone_, std::move(events)))
        return;
    ApplyMode(mode_);
}

// Closes the panel and everything that belongs to choosing a target.
void RecController::ClosePanel()
{
    overlay_.Close();
    panel_.Destroy();
    if (session_.state == REC_IDLE) {
        frame_.Hide();
        target_ = Target();
    }
}

// Screen needs no pick (the screen under the pointer when Record is pressed); Window and Area
// hand over to Snap's picker, with the panel out of its way.
void RecController::ApplyMode(RecPanel::Mode mode)
{
    mode_ = mode;
    SaveDword(kModeValue, static_cast<DWORD>(mode));
    overlay_.Close();
    frame_.Hide();
    target_ = Target();
    if (mode == RecPanel::Screen) {
        panel_.SetSummary(LoadStr(IDS_REC_PANEL_HINT_SCREEN));
        panel_.SetRecordEnabled(true);
        return;
    }
    panel_.SetSummary(LoadStr(mode == RecPanel::Window ? IDS_REC_PANEL_HINT_WINDOW : IDS_REC_PANEL_HINT_AREA));
    panel_.SetRecordEnabled(false);
    panel_.SetVisible(false);
    DwmFlush();   // the picker freezes the screen: let the panel leave it first
    HWND messages = message_window_;
    // The overlay calls back from its own window procedure: remember the pick, handle it later.
    bool shown = overlay_.Show(mode == RecPanel::Window ? SnapOverlay::Mode::Window : SnapOverlay::Mode::Area,
                               [this, messages](const SnapPick &pick, SnapImage *image) {
                                   snap_image_release(image);   // only the rectangle is needed
                                   picked_ = pick;
                                   PostMessageW(messages, kMsgPicked, 0, 0);
                               });
    if (!shown)
        panel_.SetVisible(true);
}

void RecController::OnPicked()
{
    if (!panel_.IsOpen() || session_.state != REC_IDLE)
        return;
    const SnapPick pick = picked_;
    Target target;
    std::wstring summary;
    if (pick.kind == SNAP_PICK_WINDOW && pick.window_id != 0) {
        HWND window = reinterpret_cast<HWND>(static_cast<UINT_PTR>(pick.window_id));
        int x = 0, y = 0, width = 0, height = 0;
        if (RecRecorder::WindowFrame(window, &x, &y, &width, &height)) {
            target.valid = true;
            target.window = window;
            target.rect = { x, y, x + width, y + height };
            wchar_t title[64] = {};
            GetWindowTextW(window, title, 64);
            summary = title;
        }
    } else if (pick.kind == SNAP_PICK_AREA || pick.kind == SNAP_PICK_DISPLAY || pick.kind == SNAP_PICK_WINDOW) {
        target.valid = true;
        target.whole_screen = pick.kind == SNAP_PICK_DISPLAY;
        target.rect = { static_cast<LONG>(pick.source.x), static_cast<LONG>(pick.source.y),
                        static_cast<LONG>(pick.source.x + pick.source.w), static_cast<LONG>(pick.source.y + pick.source.h) };
    }
    const int width = target.rect.right - target.rect.left, height = target.rect.bottom - target.rect.top;
    if (target.valid && (width < kMinSide || height < kMinSide))
        target = Target();
    target_ = target;
    if (target.valid) {
        if (!target.whole_screen)
            frame_.Show(target.rect);
        if (summary.empty())
            summary = SizeSummary(width, height, hevc_available_ && hevc_);
        panel_.SetSummary(summary);
    }
    // Cancelled: the hint stays and the mode button picks again.
    panel_.SetRecordEnabled(target.valid);
    panel_.SetVisible(true);
}

// The panel's Record button: settle the target, check what can be checked before the countdown.
void RecController::Record()
{
    if (!panel_.IsOpen() || session_.state != REC_IDLE)
        return;
    Target target = target_;
    if (panel_.mode() == RecPanel::Screen) {
        POINT pointer = {};
        GetCursorPos(&pointer);
        MONITORINFO monitor = {};
        monitor.cbSize = sizeof(monitor);
        if (!GetMonitorInfoW(MonitorFromPoint(pointer, MONITOR_DEFAULTTONEAREST), &monitor))
            return;
        target = Target();
        target.valid = true;
        target.whole_screen = true;
        target.rect = monitor.rcMonitor;
    } else if (target.window) {
        int x = 0, y = 0, width = 0, height = 0;
        if (!RecRecorder::WindowFrame(target.window, &x, &y, &width, &height)) {
            frame_.Hide();
            target_ = Target();
            panel_.SetRecordEnabled(false);
            MessageBoxW(DialogOwner(), LoadStr(IDS_REC_ERROR_TARGET).c_str(), TMT_APP_NAME_W, MB_OK | MB_ICONWARNING);
            return;
        }
        target.rect = { x, y, x + width, y + height };
    }
    if (!target.valid)
        return;
    const int width = target.rect.right - target.rect.left, height = target.rect.bottom - target.rect.top;
    const bool hevc = hevc_available_ && hevc_;
    if (!EnsureFolder()) {
        MessageBoxW(DialogOwner(), LoadStr(IDS_REC_ERROR_FOLDER).c_str(), TMT_APP_NAME_W, MB_OK | MB_ICONERROR);
        return;
    }
    RecSize fit = rec_fit_size(static_cast<uint32_t>(width), static_cast<uint32_t>(height),
                               hevc ? REC_MAX_SIDE_HEVC : REC_MAX_SIDE_H264);
    if (!EnoughSpace(rec_video_bitrate(fit.width, fit.height, fps_) + kAudioBitsPerSecond, REC_SPACE_START_SECONDS)) {
        MessageBoxW(DialogOwner(), LoadStr(IDS_REC_ERROR_SPACE).c_str(), TMT_APP_NAME_W, MB_OK | MB_ICONERROR);
        return;
    }
    bool microphone = panel_.microphone();
    if (microphone && !RecRecorder::MicrophoneAvailable()) {
        // The recording goes on without the microphone; the message says where to fix it.
        microphone = false;
        MessageBoxW(DialogOwner(), LoadStr(IDS_REC_ERROR_MIC).c_str(), TMT_APP_NAME_W, MB_OK | MB_ICONWARNING);
    }
    if (!panel_.IsOpen() || session_.state != REC_IDLE)
        return;   // closed while a message was up

    run_ = RecOptions();
    run_.hevc = hevc;
    run_.x = target.rect.left;
    run_.y = target.rect.top;
    run_.width = width;
    run_.height = height;
    run_.window = target.window;
    run_.fps = fps_;
    run_.cursor = cursor_;
    run_.system_audio = panel_.system_audio();
    run_.microphone = microphone;
    target_ = target;
    panel_.Destroy();
    if (rec_session_arm(&session_, NowMs()) != 0) {
        frame_.Hide();
        target_ = Target();
        return;
    }
    MONITORINFO monitor = {};
    monitor.cbSize = sizeof(monitor);
    if (!GetMonitorInfoW(MonitorFromRect(&target.rect, MONITOR_DEFAULTTONEAREST), &monitor))
        monitor.rcMonitor = target.rect;
    HWND messages = message_window_;
    countdown_.Show(monitor.rcMonitor, rec_session_countdown_left(&session_, NowMs()),
                    [messages] { PostMessageW(messages, kMsgCancelCountdown, 0, 0); });
    SetTick(kCountdownTickMs);
    UpdateTip();
}

// Wave's fullscreen view: R asks for a quick recording of the screen that view is on
// (REC_TOGGLE), closing the view ends it (REC_STOP). Any program running as the user can send
// these, so a toggle counts only while the foreground window belongs to the installed TMT
// Wave of this channel (checked by its image path, never by a title), and only for the
// monitor that window is on. As on macOS there is no further limit: the sender ignores key
// repeats, and each accepted request flips the state it is judged against.
// A quick recording belongs to Wave's view. Wave tells Rec when the view closes (REC_STOP),
// but a Wave that crashed or was ended says nothing: the recording then stops here, and the
// file is kept. The link window is the one checked by image path when the recording started.
bool RecController::QuickOwnerGone() const
{
    if (!quick_run_ || !quick_owner_)
        return false;
    DWORD pid = 0;
    return !IsWindow(quick_owner_) || !GetWindowThreadProcessId(quick_owner_, &pid) || pid != quick_owner_pid_;
}

void RecController::OnPeerMessage(int message, const HubWire *wire, HWND)
{
    if (message == HUB_MSG_REC_STOP) {
        if (rec_quick_stop(session_.state, quick_run_ ? 1 : 0) == REC_QUICK_STOP)
            StopRecording(false);
        return;
    }
    if (message != HUB_MSG_REC_TOGGLE || !wire)
        return;
    HWND front = GetForegroundWindow();
    const bool frontmost = front && PeerOwnsWindow("wave", front);
    HMONITOR monitor = frontmost ? MonitorFromWindow(front, MONITOR_DEFAULTTONULL) : nullptr;
    MONITORINFO info = {};
    info.cbSize = sizeof(info);
    // The window ids to leave out are checked for form only: the recorder copies the screen and
    // cannot drop single windows, so Wave keeps its badge out of captures itself.
    uint64_t display = 0, excluded[HUB_EXCLUDE_MAX];
    const char *display_text = hub_wire_get(wire, HUB_KEY_DISPLAY);
    const char *exclude_text = hub_wire_get(wire, HUB_KEY_EXCLUDE);
    const bool display_ok = monitor && display_text && exclude_text &&
                            rec_quick_parse_id(display_text, &display) == 0 &&
                            rec_quick_parse_ids(exclude_text, excluded, HUB_EXCLUDE_MAX) >= 0 &&
                            display == static_cast<uint64_t>(reinterpret_cast<UINT_PTR>(monitor)) &&
                            GetMonitorInfoW(monitor, &info) != FALSE;
    switch (rec_quick_toggle(session_.state, quick_run_ ? 1 : 0, frontmost ? 1 : 0, display_ok ? 1 : 0)) {
    case REC_QUICK_START:
        StartQuick(info.rcMonitor);
        break;
    case REC_QUICK_STOP:
        suppress_reveal_ = true;   // stopped from inside the fullscreen view: keep it in front
        StopRecording(false);
        break;
    default:
        break;
    }
}

// Records `screen` at once: no panel and no countdown (the fullscreen view keeps the keyboard),
// system audio on and the microphone off, since the point is the music. What cannot be checked
// without a dialog ends quietly; the requester takes its badge down when no state arrives.
void RecController::StartQuick(const RECT &screen)
{
    if (session_.state != REC_IDLE)
        return;
    ClosePanel();
    const int width = screen.right - screen.left, height = screen.bottom - screen.top;
    if (width < kMinSide || height < kMinSide || !EnsureFolder())
        return;
    const bool hevc = hevc_available_ && hevc_;
    RecSize fit = rec_fit_size(static_cast<uint32_t>(width), static_cast<uint32_t>(height),
                               hevc ? REC_MAX_SIDE_HEVC : REC_MAX_SIDE_H264);
    if (!EnoughSpace(rec_video_bitrate(fit.width, fit.height, fps_) + kAudioBitsPerSecond, REC_SPACE_START_SECONDS))
        return;
    run_ = RecOptions();
    run_.hevc = hevc;
    run_.x = screen.left;
    run_.y = screen.top;
    run_.width = width;
    run_.height = height;
    run_.fps = fps_;
    run_.cursor = cursor_;
    run_.system_audio = true;
    run_.microphone = false;
    target_ = Target();
    target_.valid = true;
    target_.whole_screen = true;
    target_.rect = screen;
    if (rec_session_arm_now(&session_, NowMs()) != 0) {
        target_ = Target();
        return;
    }
    quick_run_ = true;
    // Wave's link window lives as long as Wave does (Tick watches it); its foreground window
    // stands in when the link is not up.
    quick_owner_ = PeerLinkWindow("wave");
    if (!quick_owner_) {
        HWND front = GetForegroundWindow();
        quick_owner_ = front && PeerOwnsWindow("wave", front) ? front : nullptr;
    }
    quick_owner_pid_ = 0;
    if (quick_owner_)
        GetWindowThreadProcessId(quick_owner_, &quick_owner_pid_);
    BeginRecording();
    UpdateTip();
}

// Tells Wave (when it runs) that a recording started or ended, so its badge follows.
void RecController::NotifyPeers()
{
    const bool recording = session_.state == REC_RECORDING && session_.has_started;
    if (recording == announced_)
        return;
    announced_ = recording;
    // Wave does not take the state from the message below: it asks this app's link window,
    // which answers with this value.
    HubLink::SetModuleRecording(recording);
    HWND wave = PeerLinkWindow("wave");
    if (!wave)
        return;
    HubWire wire;
    hub_wire_init(&wire);
    hub_wire_set(&wire, HUB_KEY_RECORDING, recording ? "1" : "0");
    HubLink::SendTo(wave, HUB_MSG_REC_STATE, wire, HubLink::ModuleWindow());
}

void RecController::CancelCountdown()
{
    if (session_.state != REC_COUNTDOWN)
        return;
    rec_session_stop(&session_);
    SetTick(0);
    countdown_.Close();
    frame_.Hide();
    target_ = Target();
    UpdateTip();
}

void RecController::BeginRecording()
{
    time_t t = time(nullptr);
    struct tm local = {};
    localtime_s(&local, &t);
    std::string prefix = WideToUtf8(LoadStr(IDS_REC_FILE_PREFIX));
    std::string joiner = WideToUtf8(LoadStr(IDS_REC_FILE_JOINER));
    std::wstring path;
    for (unsigned n = 1; n <= 999; n++) {
        char name[160];
        if (rec_format_filename(&local, prefix.c_str(), joiner.c_str(), n, "mp4", name, sizeof(name)) != 0)
            break;
        std::wstring candidate = folder_ + L"\\" + Utf8ToWide(name);
        if (!FileExists(candidate)) {
            path = candidate;
            break;
        }
    }
    if (path.empty()) {
        FailSession(IDS_REC_ERROR_FOLDER);
        return;
    }
    if (run_.window) {   // where the window is now, not where it was when picked
        int x = 0, y = 0, width = 0, height = 0;
        if (!RecRecorder::WindowFrame(run_.window, &x, &y, &width, &height)) {
            FailSession(IDS_REC_ERROR_TARGET);
            return;
        }
        run_.x = x;
        run_.y = y;
        run_.width = width;
        run_.height = height;
    }
    run_.path = path;
    RecRecorder::Error err = recorder_.Start(run_);
    if (err != RecRecorder::kNone) {
        if (err != RecRecorder::kTimeout)   // a timed-out worker still has the file and removes it
            DeleteFileW(path.c_str());
        FailSession(err == RecRecorder::kNoEncoder ? IDS_REC_ERROR_ENCODER
                    : err == RecRecorder::kTimeout ? IDS_REC_ERROR_TIMEOUT
                                                   : IDS_REC_ERROR_FAILED);
        return;
    }
    path_ = path;
    ticks_ = 0;
    rec_session_started(&session_, NowMs());
    SetStopHotkey(true);
    if (!target_.whole_screen) {
        RECT rect = { run_.x, run_.y, run_.x + run_.width, run_.y + run_.height };
        frame_.Show(rect);
    }
    SetTick(kRecordingTickMs);
    NotifyPeers();
}

// Ends a session that never reached a running recorder and tells the user why. A quick
// recording fails quietly: Wave's fullscreen view is topmost and has the keyboard, so a
// message box would wait unseen behind it; Wave takes its badge down when no recording starts.
void RecController::FailSession(unsigned message_id)
{
    SetTick(0);   // before the modal box so the timer cannot re-enter
    countdown_.Close();
    frame_.Hide();
    target_ = Target();
    rec_session_stop(&session_);
    rec_session_finished(&session_);
    const bool quick = quick_run_;
    quick_run_ = false;
    quick_owner_ = nullptr;
    suppress_reveal_ = false;
    UpdateTip();
    NotifyPeers();
    if (!quick)
        MessageBoxW(window_, LoadStr(message_id).c_str(), TMT_APP_NAME_W, MB_OK | MB_ICONERROR);
}

// `notice_id`: why a recording that was saved stopped on its own (0: the user stopped it).
void RecController::StopRecording(bool silent, unsigned notice_id)
{
    SetTick(0);
    SetStopHotkey(false);
    frame_.Hide();
    target_ = Target();
    rec_session_stop(&session_);
    RecRecorder::Error err = recorder_.Stop();
    uint64_t frames = recorder_.Frames();
    rec_session_finished(&session_);
    const bool reveal = reveal_ && !suppress_reveal_;
    // A quick recording shows no message box: it would sit behind Wave's topmost fullscreen
    // view, unseen, and keep this app waiting. The badge in that view going out is the notice.
    const bool quick = quick_run_;
    quick_run_ = false;
    quick_owner_ = nullptr;
    suppress_reveal_ = false;
    UpdateTip();
    NotifyPeers();   // before any message box below
    const bool clean = err == RecRecorder::kNone && frames > 0;
    if (clean || recorder_.Saved()) {
        if (silent)
            return;
        // An error ended it early, but what was recorded is playable: keep it and say so.
        if (!clean)
            notice_id = IDS_REC_ERROR_PARTIAL;
        if (notice_id && !quick)
            MessageBoxW(window_, LoadStr(notice_id).c_str(), TMT_APP_NAME_W, MB_OK | MB_ICONWARNING);
        if (reveal)
            Reveal(path_);
        return;
    }
    // Nothing usable was written: do not leave a broken MP4 behind.
    if (!path_.empty())
        DeleteFileW(path_.c_str());
    if (!silent && !quick)
        MessageBoxW(window_, LoadStr(err == RecRecorder::kNoEncoder ? IDS_REC_ERROR_ENCODER : IDS_REC_ERROR_FAILED).c_str(),
                    TMT_APP_NAME_W, MB_OK | MB_ICONERROR);
}

bool RecController::EnsureFolder()
{
    if (folder_.empty())
        return false;
    DWORD attr = GetFileAttributesW(folder_.c_str());
    if (attr != INVALID_FILE_ATTRIBUTES)
        return (attr & FILE_ATTRIBUTE_DIRECTORY) != 0;
    return SHCreateDirectoryExW(nullptr, folder_.c_str(), nullptr) == ERROR_SUCCESS;
}

// True when the recording folder's volume has room for `seconds` more of recording (and when
// the free space cannot be read: that must not block recording).
bool RecController::EnoughSpace(uint32_t bits_per_second, uint32_t seconds) const
{
    ULARGE_INTEGER available = {};
    if (!GetDiskFreeSpaceExW(folder_.c_str(), &available, nullptr, nullptr))
        return true;
    return rec_space_enough(available.QuadPart, bits_per_second, 0, seconds) != 0;
}

DWORD RecController::LoadDword(const wchar_t *name, DWORD fallback) const
{
    DWORD value = 0, size = sizeof(value);
    if (RegGetValueW(HKEY_CURRENT_USER, subkey_.c_str(), name, RRF_RT_REG_DWORD, nullptr, &value, &size) != ERROR_SUCCESS)
        return fallback;
    return value;
}

void RecController::SaveDword(const wchar_t *name, DWORD value) const
{
    HKEY key = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, subkey_.c_str(), 0, nullptr, 0, KEY_SET_VALUE, nullptr, &key, nullptr) !=
        ERROR_SUCCESS)
        return;
    RegSetValueExW(key, name, 0, REG_DWORD, reinterpret_cast<const BYTE *>(&value), sizeof(value));
    RegCloseKey(key);
}

void RecController::LoadSettings()
{
    wchar_t buf[MAX_PATH * 2] = {};
    DWORD size = sizeof(buf) - sizeof(wchar_t);
    if (RegGetValueW(HKEY_CURRENT_USER, subkey_.c_str(), kFolderValue, RRF_RT_REG_SZ, nullptr, buf, &size) ==
            ERROR_SUCCESS &&
        buf[0] != L'\0')
        folder_ = buf;
    else
        folder_ = VideosFolder();
    while (folder_.size() > 3 && folder_.back() == L'\\')
        folder_.pop_back();
    hevc_ = LoadDword(kFormatValue, 0) == 1;
    DWORD mode = LoadDword(kModeValue, RecPanel::Screen);
    mode_ = mode <= RecPanel::Area ? static_cast<RecPanel::Mode>(mode) : RecPanel::Screen;
    system_audio_ = LoadDword(kSystemAudioValue, 1) != 0;
    microphone_ = LoadDword(kMicrophoneValue, 0) != 0;
    cursor_ = LoadDword(kCursorValue, 1) != 0;
    reveal_ = LoadDword(kRevealValue, 1) != 0;
    fps_ = LoadDword(kFpsValue, 30) == 60 ? 60 : 30;
    DWORD shortcut = LoadDword(kShortcutValue, 0);
    shortcut_ = shortcut <= static_cast<DWORD>(kShortcutCount) ? static_cast<int>(shortcut) : 0;
}

void RecController::SaveFolder() const
{
    HKEY key = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, subkey_.c_str(), 0, nullptr, 0, KEY_SET_VALUE, nullptr, &key, nullptr) !=
        ERROR_SUCCESS)
        return;
    RegSetValueExW(key, kFolderValue, 0, REG_SZ, reinterpret_cast<const BYTE *>(folder_.c_str()),
                   static_cast<DWORD>((folder_.size() + 1) * sizeof(wchar_t)));
    RegCloseKey(key);
}

void RecController::ChooseFolder()
{
    IFileOpenDialog *dialog = nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog)))) {
        MessageBoxW(window_, LoadStr(IDS_REC_ERROR_FOLDER).c_str(), TMT_APP_NAME_W, MB_OK | MB_ICONERROR);
        return;
    }
    DWORD options = 0;
    dialog->GetOptions(&options);
    dialog->SetOptions(options | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST);
    dialog->SetTitle(LoadStr(IDS_REC_PICK_FOLDER_TITLE).c_str());
    IShellItem *start = nullptr;
    if (SUCCEEDED(SHCreateItemFromParsingName(folder_.c_str(), nullptr, IID_PPV_ARGS(&start)))) {
        dialog->SetFolder(start);
        start->Release();
    }
    if (SUCCEEDED(dialog->Show(window_))) {
        IShellItem *item = nullptr;
        if (SUCCEEDED(dialog->GetResult(&item))) {
            PWSTR path = nullptr;
            if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)) && path && path[0]) {
                folder_ = path;
                while (folder_.size() > 3 && folder_.back() == L'\\')
                    folder_.pop_back();
                SaveFolder();
            }
            CoTaskMemFree(path);
            item->Release();
        }
    }
    dialog->Release();
}

void RecController::OpenFolder()
{
    if (!EnsureFolder()) {
        MessageBoxW(window_, LoadStr(IDS_REC_ERROR_FOLDER).c_str(), TMT_APP_NAME_W, MB_OK | MB_ICONERROR);
        return;
    }
    ShellExecuteW(window_, L"open", folder_.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

// Opens the folder in Explorer with the new file selected (a shell call, no command line).
void RecController::Reveal(const std::wstring &path) const
{
    PIDLIST_ABSOLUTE item = nullptr;
    if (SUCCEEDED(SHParseDisplayName(path.c_str(), nullptr, &item, 0, nullptr)) && item)
        SHOpenFolderAndSelectItems(item, 0, nullptr, 0);
    CoTaskMemFree(item);
}

// Rebuilds the tooltip text and the recording dot; tells the host only when they changed.
void RecController::UpdateTip()
{
    bool active = session_.state == REC_COUNTDOWN || session_.state == REC_RECORDING;
    if (active != active_) {
        active_ = active;
        if (host_)
            host_->IconChanged();
    }
    wchar_t next[96] = {};
    uint64_t now = NowMs();
    if (session_.state == REC_COUNTDOWN) {
        wchar_t left[16];
        std::swprintf(left, 16, L"%u", rec_session_countdown_left(&session_, now));
        std::swprintf(next, 96, LoadStr(IDS_REC_TOOLTIP_COUNTDOWN).c_str(), left);
    } else if (session_.state == REC_RECORDING && session_.has_started) {
        char elapsed[16] = {};
        rec_format_elapsed(rec_session_elapsed_ms(&session_, now), elapsed, sizeof(elapsed));
        std::swprintf(next, 96, LoadStr(IDS_REC_TOOLTIP_RECORDING).c_str(), Utf8ToWide(elapsed).c_str());
    }
    if (std::wcscmp(next, tip_) == 0)
        return;
    std::wcscpy(tip_, next);
    if (host_)
        host_->TooltipChanged();
}

} // namespace tmt
