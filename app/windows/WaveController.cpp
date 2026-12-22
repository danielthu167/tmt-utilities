// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "WaveController.h"
#include "AppPeers.h"
#include "HubLink.h"
#include "Settings.h"
#include "Strings.h"
#include "resource.h"
extern "C" {
#include "wave_capture.h"
}

#include <windows.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <cwchar>

namespace tmt {
namespace {

const UINT_PTR kTimer = 1;
const UINT kActiveMs = 40;     // meter redraw rate while sound plays
const UINT kIdleMs = 250;      // poll rate while silent
const UINT kStoppedMs = 1000;  // nothing captures: only the tooltip may change

// The link to TMT Rec (R in the fullscreen view). One timer drives every wait.
const UINT_PTR kRecTimer = 2;
const UINT kRecTimerMs = 500;
const uint64_t kRecLaunchNs = 10000000000ull;   // Rec started cold: wait for its link window
const uint64_t kRecReplyNs = 3000000000ull;     // no REC_STATE by then: nothing started
const unsigned kRecAskTicks = 4;                // while the badge is up, Rec is asked every 2 s
const char kRecId[] = "rec";
enum RecPhase { kRecNone = 0, kRecLaunching, kRecAwaitingReply, kRecWatching };
const uint64_t kTooltipNs = 500000000ull;   // the tooltip level changes at most twice a second
const uint64_t kRetryNs = 5000000000ull;    // a failed start is retried every 5 s

const int kHotkeyMeter = 1;
const int kHotkeyVisualizer = 2;

// Global shortcuts: Ctrl+Alt plus the key the macOS app uses. The last fullscreen choice is "Off".
struct Shortcut {
    UINT key;
    const wchar_t *label;   // key names, not translated
};
const Shortcut kMeterShortcut = { '8', L"Ctrl+Alt+8" };
const Shortcut kShortcuts[] = {
    { '0', L"Ctrl+Alt+0" },
    { '9', L"Ctrl+Alt+9" },
    { 'W', L"Ctrl+Alt+W" },
    { 0, nullptr },
};
const int kShortcutCount = static_cast<int>(sizeof(kShortcuts) / sizeof(kShortcuts[0]));

const wchar_t kEnabledValue[] = L"Enabled";
const wchar_t kMeterHiddenValue[] = L"MeterHidden";
const wchar_t kSparklesValue[] = L"Sparkles";
const wchar_t kHudHiddenValue[] = L"ReadoutsHidden";
const wchar_t kShortcutValue[] = L"FullscreenShortcut";
const wchar_t kMeterXValue[] = L"MeterX";
const wchar_t kMeterYValue[] = L"MeterY";

uint64_t NowNs()
{
    LARGE_INTEGER now, frequency;
    QueryPerformanceCounter(&now);
    QueryPerformanceFrequency(&frequency);
    return static_cast<uint64_t>((static_cast<long double>(now.QuadPart) * 1000000000.0L) /
                                 static_cast<long double>(frequency.QuadPart));
}

void ReplaceAll(std::wstring &text, const std::wstring &needle, const std::wstring &value)
{
    size_t at = 0;
    while ((at = text.find(needle, at)) != std::wstring::npos) {
        text.replace(at, needle.size(), value);
        at += value.size();
    }
}

const std::wstring &Subkey()
{
    static const std::wstring key = RegistrySubkey(TMT_PRODUCT_ID_W, TMT_IS_BETA != 0);
    return key;
}

bool ReadSetting(HKEY key, const wchar_t *name, DWORD *value)
{
    DWORD type = 0, size = sizeof(*value), read = 0;
    if (RegQueryValueExW(key, name, nullptr, &type, reinterpret_cast<BYTE *>(&read), &size) != ERROR_SUCCESS ||
        type != REG_DWORD)
        return false;
    *value = read;
    return true;
}

std::wstring WithShortcut(UINT id, const wchar_t *label)
{
    std::wstring text = LoadStr(id);
    if (label) {
        text += L'\t';
        text += label;
    }
    return text;
}

} // namespace

bool WaveController::Create(ModuleHost *host, HWND window)
{
    host_ = host;
    owner_ = window;
    failed_ = false;
    capturing_ = false;
    WNDCLASSW wc = {};
    wc.lpfnWndProc = WindowProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"TMTWaveController";
    RegisterClassW(&wc);
    window_ = CreateWindowExW(0, wc.lpszClassName, L"", 0, 0, 0, 0, 0,
                              HWND_MESSAGE, nullptr, wc.hInstance, this);
    if (!window_)
        return false;
    LoadSettings();
    wave_watchdog_reset(&watchdog_);
    wave_meter_init(&meter_);
    const std::wstring labels[3] = { LoadStr(IDS_WAVE_METER_LOW), LoadStr(IDS_WAVE_METER_MID),
                                     LoadStr(IDS_WAVE_METER_HIGH) };
    // Without the meter window Wave still works through the fullscreen view.
    meter_window_.Create(window_, labels, LoadStr(IDS_WAVE_METER_TITLE));
    timer_ms_ = kIdleMs;
    if (!SetTimer(window_, kTimer, timer_ms_, nullptr)) {
        meter_window_.Destroy();
        DestroyWindow(window_);
        window_ = nullptr;
        return false;
    }
    // The shortcuts live while the app runs, also with Wave off: pressing one turns it on.
    RegisterHotkeys();
    last_tick_ns_ = NowNs();
    UpdateCapture();
    RefreshTooltip(true);
    return true;
}

void WaveController::Shutdown()
{
    HideVisualizer();
    meter_window_.Destroy();
    wave_capture_stop();
    capturing_ = false;
    if (window_) {
        UnregisterHotkeys();
        KillTimer(window_, kTimer);
        KillTimer(window_, kRecTimer);
        DestroyWindow(window_);
        window_ = nullptr;
    }
    host_ = nullptr;
}

LRESULT CALLBACK WaveController::WindowProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam)
{
    auto *self = reinterpret_cast<WaveController *>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
        auto *cs = reinterpret_cast<CREATESTRUCTW *>(lparam);
        self = static_cast<WaveController *>(cs->lpCreateParams);
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    }
    if (self && self->window_ == window)
        return self->Handle(message, wparam, lparam);
    return DefWindowProcW(window, message, wparam, lparam);
}

LRESULT WaveController::Handle(UINT message, WPARAM wparam, LPARAM lparam)
{
    switch (message) {
    case WM_TIMER:
        if (wparam == kTimer)
            Tick();
        else if (wparam == kRecTimer)
            RecTick();
        return 0;
    case WM_HOTKEY:
        if (wparam == kHotkeyMeter)
            ToggleMeter();
        else if (wparam == kHotkeyVisualizer)
            ToggleVisualizer();
        return 0;
    case WaveVisualizer::kMsgFrame:
        visualizer_.FrameDelivered();
        if (visualizer_.visible())
            Tick();
        return 0;
    case WaveVisualizer::kMsgClose:
        if (visualizer_.visible())
            CloseVisualizer();
        return 0;
    case WaveVisualizer::kMsgRecordKey:
        OnRecordKey();
        return 0;
    case WaveVisualizer::kMsgHudToggled:
        hud_hidden_ = wparam != 0;
        SaveSetting(kHudHiddenValue, hud_hidden_ ? 1 : 0);
        return 0;
    case WaveMeterWindow::kMsgDoubleClick:
        ToggleVisualizer();
        return 0;
    case WaveMeterWindow::kMsgMoved:
        meter_origin_ = meter_window_.origin();
        has_meter_origin_ = true;
        SaveSetting(kMeterXValue, static_cast<DWORD>(meter_origin_.x));
        SaveSetting(kMeterYValue, static_cast<DWORD>(meter_origin_.y));
        return 0;
    default:
        break;
    }
    return DefWindowProcW(window_, message, wparam, lparam);
}

// --- Settings ---------------------------------------------------------------------------

void WaveController::LoadSettings()
{
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, Subkey().c_str(), 0, KEY_READ, &key) != ERROR_SUCCESS)
        return;   // first run: the defaults
    DWORD value = 0, x = 0, y = 0;
    if (ReadSetting(key, kEnabledValue, &value))
        enabled_ = value != 0;
    if (ReadSetting(key, kMeterHiddenValue, &value))
        meter_hidden_ = value != 0;
    if (ReadSetting(key, kSparklesValue, &value))
        sparkles_ = value != 0;
    if (ReadSetting(key, kHudHiddenValue, &value))
        hud_hidden_ = value != 0;
    if (ReadSetting(key, kShortcutValue, &value) && value < static_cast<DWORD>(kShortcutCount))
        shortcut_ = static_cast<int>(value);
    if (ReadSetting(key, kMeterXValue, &x) && ReadSetting(key, kMeterYValue, &y)) {
        has_meter_origin_ = true;
        meter_origin_ = POINT{ static_cast<LONG>(x), static_cast<LONG>(y) };
    }
    RegCloseKey(key);
}

void WaveController::SaveSetting(const wchar_t *name, DWORD value)
{
    HKEY key = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, Subkey().c_str(), 0, nullptr, 0, KEY_SET_VALUE, nullptr, &key, nullptr) !=
        ERROR_SUCCESS)
        return;
    RegSetValueExW(key, name, 0, REG_DWORD, reinterpret_cast<const BYTE *>(&value), sizeof(value));
    RegCloseKey(key);
}

// --- Shortcuts --------------------------------------------------------------------------

// A shortcut another program already owns cannot be registered: Wave keeps working from the
// tray, and the menu and the tooltip say which shortcut is unavailable.
void WaveController::RegisterHotkeys()
{
    const UINT modifiers = MOD_CONTROL | MOD_ALT | MOD_NOREPEAT;
    if (!meter_hotkey_) {
        meter_hotkey_ = RegisterHotKey(window_, kHotkeyMeter, modifiers, kMeterShortcut.key) != 0;
        meter_hotkey_failed_ = !meter_hotkey_;
    }
    if (visualizer_hotkey_)
        UnregisterHotKey(window_, kHotkeyVisualizer);
    visualizer_hotkey_ = false;
    visualizer_hotkey_failed_ = false;
    const Shortcut &choice = kShortcuts[shortcut_];
    if (!choice.label)
        return;   // Off
    visualizer_hotkey_ = RegisterHotKey(window_, kHotkeyVisualizer, modifiers, choice.key) != 0;
    visualizer_hotkey_failed_ = !visualizer_hotkey_;
}

void WaveController::UnregisterHotkeys()
{
    if (meter_hotkey_)
        UnregisterHotKey(window_, kHotkeyMeter);
    if (visualizer_hotkey_)
        UnregisterHotKey(window_, kHotkeyVisualizer);
    meter_hotkey_ = visualizer_hotkey_ = false;
}

// --- Capture ----------------------------------------------------------------------------

// Capture runs only while Wave is on and something shows it: the mini meter or fullscreen.
bool WaveController::WantsCapture() const
{
    return enabled_ && !failed_ && (!meter_hidden_ || visualizer_.visible());
}

void WaveController::UpdateCapture()
{
    if (WantsCapture())
        StartCapture();
    else
        StopCapture();
    RefreshTooltip(true);
}

void WaveController::StartCapture()
{
    if (capturing_) {
        ShowMeterIfAllowed();
        return;
    }
    if (wave_capture_start() != 0) {
        // Not fatal (at login there may be no audio yet): shown as "unavailable", Tick() retries.
        start_failed_ = true;
        retry_ns_ = NowNs();
        wave_capture_stop();
        SetTimerInterval(kStoppedMs);
        return;
    }
    start_failed_ = false;
    capturing_ = true;
    wave_watchdog_reset(&watchdog_);
    wave_meter_init(&meter_);
    tooltip_peak_ = 0.0f;
    last_tick_ns_ = NowNs();
    ShowMeterIfAllowed();
    SetTimerInterval(kIdleMs);
}

void WaveController::StopCapture()
{
    meter_window_.Hide();
    HideVisualizer();
    start_failed_ = false;
    if (!capturing_)
        return;
    wave_capture_stop();
    capturing_ = false;
    SetTimerInterval(kStoppedMs);
}

// The watchdog gave up: take everything off the screen and keep
// Wave on, so the menu and the shortcuts retry it.
void WaveController::Fail()
{
    failed_ = true;
    StopCapture();
    wave_capture_stop();
    RefreshTooltip(true);
}

void WaveController::ClearFailure()
{
    if (!failed_ && !start_failed_)
        return;
    failed_ = false;
    start_failed_ = false;
    wave_watchdog_reset(&watchdog_);
}

// A shortcut or a menu row while Wave is off turns it on.
void WaveController::Arm()
{
    if (enabled_)
        return;
    enabled_ = true;
    SaveSetting(kEnabledValue, 1);
}

void WaveController::SetEnabled(bool enabled)
{
    enabled_ = enabled;
    SaveSetting(kEnabledValue, enabled ? 1 : 0);
    ClearFailure();
    UpdateCapture();
}

// --- Mini meter and fullscreen ----------------------------------------------------------

// The floating mini meter, unless it was switched off or fullscreen is up.
void WaveController::ShowMeterIfAllowed()
{
    const bool show = capturing_ && !meter_hidden_ && !visualizer_.visible();
    if (show && !meter_window_.visible())
        meter_window_.Show(has_meter_origin_, meter_origin_);
    else if (!show && meter_window_.visible())
        meter_window_.Hide();
}

void WaveController::ToggleMeter()
{
    const bool was_on = enabled_;
    Arm();
    if (!was_on || failed_) {
        // Turned on by this press, or nothing shows while failed: the press means "show it".
        ClearFailure();
        meter_hidden_ = false;
    } else {
        meter_hidden_ = !meter_hidden_;
    }
    SaveSetting(kMeterHiddenValue, meter_hidden_ ? 1 : 0);
    UpdateCapture();
}

// The fullscreen shortcut, its menu row or a double-click on the meter. Opens on the monitor
// under the cursor; a second press closes it.
void WaveController::ToggleVisualizer()
{
    if (visualizer_.visible()) {
        CloseVisualizer();
        return;
    }
    Arm();
    ClearFailure();
    // Paused (meter hidden): start capture for fullscreen. The start is asynchronous, so the
    // first frames show the idle grid until audio arrives.
    StartCapture();
    if (!capturing_) {
        RefreshTooltip(true);   // "unavailable": nothing to show yet
        return;
    }

    POINT cursor = {};
    GetCursorPos(&cursor);
    MONITORINFO info = {};
    info.cbSize = sizeof(info);
    WaveVisualizer::Labels labels;
    labels.peak = LoadStr(IDS_WAVE_HUD_PEAK);
    labels.rms = LoadStr(IDS_WAVE_HUD_RMS);
    labels.dbfs = LoadStr(IDS_WAVE_HUD_DBFS);
    labels.clip = LoadStr(IDS_WAVE_HUD_CLIP);
    labels.bpm = LoadStr(IDS_WAVE_HUD_BPM);
    // "R to record" is offered only when TMT Rec is installed: without it R does nothing.
    labels.hint = LoadStr(PeerPath(kRecId).empty() ? IDS_WAVE_HUD_HINT : IDS_WAVE_HUD_HINT_REC);
    labels.recording = LoadStr(IDS_WAVE_HUD_RECORDING);
    if (!GetMonitorInfoW(MonitorFromPoint(cursor, MONITOR_DEFAULTTONEAREST), &info) ||
        !visualizer_.Show(window_, info.rcMonitor, labels, sparkles_, hud_hidden_)) {
        UpdateCapture();   // back to what the meter alone needs
        MessageBoxW(owner_, LoadStr(IDS_WAVE_ERR_VISUALIZER).c_str(), TMT_APP_NAME_W, MB_OK | MB_ICONWARNING);
        return;
    }
    last_tick_ns_ = NowNs();
    visualizer_.SetRecording(rec_recording_);   // a recording that is already running
    meter_window_.Hide();   // the mini meter would sit on top of the fullscreen view
    RefreshTooltip(true);
}

// Takes the fullscreen view off the screen. Every path that hides it comes through here
// (closed by the user, Wave turned off, the watchdog giving up, the app quitting), because a
// quick recording belongs to the view: hiding the view ends it. Rec ignores REC_STOP unless
// such a recording runs. A toggle still waiting for Rec to start is dropped.
void WaveController::HideVisualizer()
{
    if (!visualizer_.visible())
        return;
    visualizer_.Hide();
    if (rec_phase_ == kRecLaunching)
        SetRecPhase(kRecNone, 0);
    if (HWND rec = PeerLinkWindow(kRecId)) {
        HubWire wire;
        hub_wire_init(&wire);
        HubLink::SendTo(rec, HUB_MSG_REC_STOP, wire, HubLink::ModuleWindow());
    }
}

// Fullscreen closed while Wave keeps running: bring the mini meter back, and stop listening
// when nothing shows Wave any more.
void WaveController::CloseVisualizer()
{
    HideVisualizer();
    UpdateCapture();
}

// --- Rec link ---------------------------------------------------------------------------

// R in the fullscreen view: ask TMT Rec to start, or stop, a recording of the screen the view
// is on. The message names that monitor and the badge window and nothing else. Rec is started
// first when it is installed but not running. The badge goes up at once and comes down again
// when Rec does not confirm.
void WaveController::OnRecordKey()
{
    if (!visualizer_.visible() || PeerPath(kRecId).empty())
        return;
    HMONITOR monitor = MonitorFromWindow(visualizer_.window(), MONITOR_DEFAULTTONULL);
    if (!monitor)
        return;
    rec_display_ = std::to_string(static_cast<unsigned long long>(reinterpret_cast<UINT_PTR>(monitor)));
    rec_exclude_.clear();
    if (!rec_recording_) {
        visualizer_.SetRecording(true);
        if (HWND badge = visualizer_.badge())
            rec_exclude_ = std::to_string(static_cast<unsigned long long>(reinterpret_cast<UINT_PTR>(badge)));
    }
    if (HWND rec = PeerLinkWindow(kRecId)) {
        SendRecToggle(rec);
    } else if (PeerLaunch(kRecId)) {
        SetRecPhase(kRecLaunching, kRecLaunchNs);
    } else {
        visualizer_.SetRecording(rec_recording_);
    }
}

void WaveController::SendRecToggle(HWND rec)
{
    HubWire wire;
    hub_wire_init(&wire);
    hub_wire_set(&wire, HUB_KEY_DISPLAY, rec_display_.c_str());
    hub_wire_set(&wire, HUB_KEY_EXCLUDE, rec_exclude_.c_str());
    // Rec takes the request only from the foreground app, and answers with REC_STATE.
    HubLink::SendTo(rec, HUB_MSG_REC_TOGGLE, wire, HubLink::ModuleWindow());
    rec_state_unread_ = false;   // what Rec says after this request is what counts
    SetRecPhase(kRecAwaitingReply, kRecReplyNs);
}

void WaveController::SetRecPhase(int phase, uint64_t timeout_ns)
{
    rec_phase_ = phase;
    rec_deadline_ns_ = NowNs() + timeout_ns;
    if (!window_)
        return;
    if (phase == kRecNone)
        KillTimer(window_, kRecTimer);
    else
        SetTimer(window_, kRecTimer, kRecTimerMs, nullptr);
}

void WaveController::RecTick()
{
    const uint64_t now = NowNs();
    switch (rec_phase_) {
    case kRecLaunching:
        if (!visualizer_.visible()) {
            SetRecPhase(kRecNone, 0);
        } else if (HWND rec = PeerLinkWindow(kRecId)) {
            SendRecToggle(rec);
        } else if (now >= rec_deadline_ns_) {
            SetRecPhase(kRecNone, 0);
            visualizer_.SetRecording(rec_recording_);   // Rec never came up: take the badge down
        }
        break;
    case kRecAwaitingReply:
        if (rec_state_unread_ && ReadRecState()) {
            SetRecPhase(rec_recording_ ? kRecWatching : kRecNone, 0);   // the answer, a little late
        } else if (now >= rec_deadline_ns_) {
            // Refused, or nothing to do: show what Rec last reported. A later REC_STATE still wins.
            rec_state_unread_ = false;
            visualizer_.SetRecording(rec_recording_ && visualizer_.visible());
            SetRecPhase(rec_recording_ ? kRecWatching : kRecNone, 0);
        }
        break;
    case kRecWatching:
        // Rec quit or crashed mid-recording: no REC_STATE will come, so clear the badge here.
        // While it runs it is asked now and then, in case a REC_STATE was lost; a busy Rec
        // (no answer) is simply asked again.
        if (!PeerLinkWindow(kRecId) || ++rec_watch_ticks_ % kRecAskTicks == 0) {
            if (ReadRecState() && !rec_recording_)
                SetRecPhase(kRecNone, 0);
        }
        break;
    default:
        SetRecPhase(kRecNone, 0);
        break;
    }
}

// Reads whether TMT Rec records from Rec's own link window (found here and checked by its
// image path) and shows it on the badge. Not running counts as "not recording". False when
// Rec runs but gave no answer (busy, or built before it could be asked): nothing changes.
bool WaveController::ReadRecState()
{
    HWND rec = PeerLinkWindow(kRecId);
    HubLinkStatus status;
    if (rec && !HubLink::Query(rec, &status))
        return false;
    rec_state_unread_ = false;
    rec_recording_ = rec && status.recording;
    visualizer_.SetRecording(rec_recording_ && visualizer_.visible());
    return true;
}

// REC_STATE: a recording started or ended. Anyone running as the user can send this and
// choose what it says and whom it names as the sender, so the message is only a cue to ask
// Rec (ReadRecState); neither its payload nor its sender is used.
void WaveController::OnPeerMessage(int message, const HubWire *, HWND)
{
    if (message != HUB_MSG_REC_STATE)
        return;
    if (ReadRecState()) {
        if (rec_phase_ != kRecLaunching)
            SetRecPhase(rec_recording_ ? kRecWatching : kRecNone, 0);
    } else {
        // Rec was busy: ask again from the timer until it answers or the wait runs out.
        rec_state_unread_ = true;
        if (rec_phase_ == kRecNone || rec_phase_ == kRecWatching)
            SetRecPhase(kRecAwaitingReply, kRecReplyNs);
    }
}

// --- Tick -------------------------------------------------------------------------------

void WaveController::SetTimerInterval(UINT ms)
{
    if (!window_ || ms == timer_ms_)
        return;
    if (SetTimer(window_, kTimer, ms, nullptr))
        timer_ms_ = ms;
}

// Runs from the timer and, while fullscreen is up, once per composed frame.
void WaveController::Tick()
{
    const uint64_t now = NowNs();
    uint64_t delta_ns = now - last_tick_ns_;
    unsigned elapsed_ms = static_cast<unsigned>(delta_ns / 1000000ull);
    if (elapsed_ms > 1000) {
        elapsed_ms = 1000;   // the machine slept or the loop stalled: do not replay it
        last_tick_ns_ = now;
    } else {
        last_tick_ns_ += static_cast<uint64_t>(elapsed_ms) * 1000000ull;   // keep the sub-millisecond rest
    }
    if (!capturing_ && start_failed_ && WantsCapture() && now - retry_ns_ >= kRetryNs) {
        StartCapture();
        RefreshTooltip(true);
    }
    if (!capturing_) {
        SetTimerInterval(kStoppedMs);
        RefreshTooltip(false);
        return;
    }

    const bool fullscreen = visualizer_.visible();
    const size_t capacity = sizeof(bins_) / sizeof(bins_[0]);
    // The fullscreen view reads the raw samples itself; otherwise they are discarded here.
    WaveWindowsLevels levels = wave_windows_drain_into(
        wave_capture_read, fullscreen ? nullptr : wave_capture_read_samples, bins_, capacity);
    wave_meter_tick(&meter_, bins_, std::min(levels.bins, capacity), elapsed_ms);
    tooltip_peak_ = std::max(tooltip_peak_, levels.peak);
    const bool silent = wave_meter_is_silent(&meter_) != 0;

    WaveWatchdogInput input = { 1, wave_capture_io_count(), levels.bins, silent ? 1 : 0,
                                wave_capture_output_running(), now };
    WaveWatchdogAction action = wave_windows_watchdog_tick(&watchdog_, &input);
    if (action == WAVE_WD_RESTART) {
        wave_capture_restart();
        wave_meter_init(&meter_);
    } else if (action == WAVE_WD_GIVE_UP) {
        Fail();
        return;
    }

    if (fullscreen && !visualizer_.Frame(elapsed_ms)) {
        CloseVisualizer();   // the graphics device went away
        return;
    }
    if (meter_window_.visible()) {
        unsigned char heights[WAVE_BANDS];
        wave_meter_heights(&meter_, meter_window_.MaxBarHeight(), heights);
        meter_window_.SetLevels(heights, silent);   // redraws only when something changed
    }
    // Fullscreen frames come from the visualizer's pacing; the timer then only backs it up.
    SetTimerInterval(silent || fullscreen ? kIdleMs : kActiveMs);
    RefreshTooltip(false);
}

void WaveController::RefreshTooltip(bool force)
{
    const uint64_t now = NowNs();
    if (!force && now - tooltip_ns_ < kTooltipNs)
        return;
    tooltip_ns_ = now;

    std::wstring next;
    const WaveCaptureState state = capturing_ ? wave_capture_state() : WAVE_CAPTURE_STOPPED;
    if (failed_ || start_failed_ || state == WAVE_CAPTURE_FAILED || state == WAVE_CAPTURE_UNSUPPORTED) {
        next = LoadStr(IDS_WAVE_TOOLTIP_UNAVAILABLE);
    } else if (capturing_ && state == WAVE_CAPTURE_RUNNING) {
        char name[128] = {};
        wave_capture_output_name(name, sizeof(name));
        next = LoadStr(IDS_WAVE_TOOLTIP_CAPTURING);
        ReplaceAll(next, L"%%", L"%");
        ReplaceAll(next, L"%1$ls", Utf8ToWide(name));
        ReplaceAll(next, L"%2$d", std::to_wstring(static_cast<int>(std::min(100.0f, tooltip_peak_ * 100.0f))));
    } else if (enabled_ && !capturing_) {
        next = LoadStr(IDS_WAVE_TOOLTIP_PAUSED);
    } else {
        next = LoadStr(IDS_WAVE_TOOLTIP_STOPPED);
    }
    tooltip_peak_ = 0.0f;
    const wchar_t *taken = meter_hotkey_failed_ ? kMeterShortcut.label
                         : visualizer_hotkey_failed_ ? kShortcuts[shortcut_].label : nullptr;
    if (taken) {
        std::wstring note = LoadStr(IDS_WAVE_HOTKEY_TAKEN);
        ReplaceAll(note, L"%ls", taken);
        next += L'\n';
        next += note;
    }
    if (next != tooltip_) {
        tooltip_ = std::move(next);
        AcquireSRWLockExclusive(&tip_lock_);
        wcsncpy_s(tip_, tooltip_.c_str(), _TRUNCATE);
        ReleaseSRWLockExclusive(&tip_lock_);
        if (host_)   // outside the lock: the host may call Tooltip() right away
            host_->TooltipChanged();
    }
}

// Read-only over the text RefreshTooltip() built (the host may ask from another thread).
bool WaveController::Tooltip(wchar_t *out, size_t capacity)
{
    if (!out || capacity == 0)
        return false;
    AcquireSRWLockShared(&tip_lock_);
    bool has_text = tip_[0] != L'\0';
    if (has_text)
        wcsncpy_s(out, capacity, tip_, _TRUNCATE);
    ReleaseSRWLockShared(&tip_lock_);
    return has_text;   // no text yet: the host keeps the app name
}

// --- Menu -------------------------------------------------------------------------------

std::vector<MenuEntry> WaveController::MenuEntries()
{
    std::vector<MenuEntry> entries;
    entries.push_back(MenuEntry::MakeItem(IDM_WAVE_TOGGLE_CAPTURE, LoadStr(IDS_WAVE_MENU_CAPTURE),
                                          enabled_ && !failed_));
    entries.push_back(MenuEntry::MakeItem(IDM_WAVE_METER, WithShortcut(IDS_WAVE_MENU_METER, kMeterShortcut.label),
                                          enabled_ && !failed_ && !meter_hidden_));
    entries.push_back(MenuEntry::MakeItem(
        IDM_WAVE_VISUALIZER, WithShortcut(IDS_WAVE_MENU_VISUALIZER, kShortcuts[shortcut_].label),
        visualizer_.visible()));
    entries.push_back(MenuEntry::MakeSeparator());

    std::vector<MenuEntry> shortcuts;
    for (int i = 0; i < kShortcutCount; i++)
        shortcuts.push_back(MenuEntry::MakeItem(
            IDM_WAVE_SHORTCUT_BASE + static_cast<UINT>(i),
            kShortcuts[i].label ? std::wstring(kShortcuts[i].label) : LoadStr(IDS_WAVE_MENU_SHORTCUT_OFF),
            i == shortcut_));
    entries.push_back(MenuEntry::MakeSubmenu(LoadStr(IDS_WAVE_MENU_SHORTCUT), std::move(shortcuts)));
    entries.push_back(MenuEntry::MakeItem(IDM_WAVE_SPARKLES, LoadStr(IDS_WAVE_MENU_SPARKLES), sparkles_));
    entries.push_back(MenuEntry::MakeItem(IDM_WAVE_READOUTS, LoadStr(IDS_WAVE_MENU_READOUTS), !hud_hidden_));
    entries.push_back(MenuEntry::MakeItem(IDM_WAVE_RESET_METER, LoadStr(IDS_WAVE_MENU_RESET_METER), false,
                                          !has_meter_origin_));
    // A shortcut another program owns: say so here (greyed rows), never with a blocking dialog.
    for (const wchar_t *taken : { meter_hotkey_failed_ ? kMeterShortcut.label : nullptr,
                                  visualizer_hotkey_failed_ ? kShortcuts[shortcut_].label : nullptr }) {
        if (!taken)
            continue;
        std::wstring note = LoadStr(IDS_WAVE_HOTKEY_TAKEN);
        ReplaceAll(note, L"%ls", taken);
        entries.push_back(MenuEntry::MakeItem(0, std::move(note), false, true));
    }
    return entries;
}

void WaveController::OnCommand(UINT id)
{
    if (id >= IDM_WAVE_SHORTCUT_BASE && id < IDM_WAVE_SHORTCUT_BASE + static_cast<UINT>(kShortcutCount)) {
        shortcut_ = static_cast<int>(id - IDM_WAVE_SHORTCUT_BASE);
        SaveSetting(kShortcutValue, static_cast<DWORD>(shortcut_));
        RegisterHotkeys();
        RefreshTooltip(true);
        return;
    }
    switch (id) {
    case IDM_WAVE_TOGGLE_CAPTURE:
        // While failed the row is unchecked and a click retries.
        SetEnabled(failed_ || !enabled_);
        break;
    case IDM_WAVE_METER:
        ToggleMeter();
        break;
    case IDM_WAVE_VISUALIZER:
        ToggleVisualizer();
        break;
    case IDM_WAVE_SPARKLES:
        sparkles_ = !sparkles_;
        SaveSetting(kSparklesValue, sparkles_ ? 1 : 0);
        visualizer_.SetSparkles(sparkles_);   // applies live if fullscreen is open
        break;
    case IDM_WAVE_READOUTS:
        hud_hidden_ = !hud_hidden_;
        SaveSetting(kHudHiddenValue, hud_hidden_ ? 1 : 0);
        visualizer_.SetHudHidden(hud_hidden_);
        break;
    case IDM_WAVE_RESET_METER: {
        has_meter_origin_ = false;
        HKEY key = nullptr;
        if (RegOpenKeyExW(HKEY_CURRENT_USER, Subkey().c_str(), 0, KEY_SET_VALUE, &key) == ERROR_SUCCESS) {
            RegDeleteValueW(key, kMeterXValue);
            RegDeleteValueW(key, kMeterYValue);
            RegCloseKey(key);
        }
        if (meter_window_.visible())
            meter_window_.Show(false, POINT{});
        break;
    }
    default:
        break;
    }
}

void WaveController::OnResume()
{
    // A capture that ran across the sleep can come back delivering nothing: full reset.
    if (capturing_) {
        wave_watchdog_reset(&watchdog_);
        wave_capture_restart();
        wave_meter_init(&meter_);
    } else if ((failed_ || start_failed_) && enabled_) {
        ClearFailure();
        UpdateCapture();
    }
}
}
