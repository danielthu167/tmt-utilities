// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#pragma once
#include <string>
#include <vector>

#include <windows.h>

#include "ModuleController.h"
#include "RecPanel.h"
#include "RecRecorder.h"
#include "RecWindows.h"
#include "SnapOverlay.h"
#include "TrayIcons.h"

extern "C" {
#include "rec_session.h"
}

namespace tmt {

// Rec: records a screen, a window or a dragged area to an MP4 in a chosen folder, with system
// audio and an optional microphone. The start shortcut (or the tray) opens a small panel to
// choose what to record; Window and Area are picked with Snap's overlay. Record runs a 3 s
// countdown, then the recorder; a frame marks the recorded area and Ctrl+Alt+E stops. The
// session (countdown, elapsed) is the shared rec_session state machine; a timer on the host
// window drives the countdown, the tooltip, the frame of a followed window and the worker /
// disk-space checks on the UI thread. The tray icon carries a red dot from the countdown to
// the end of the recording. Wave's fullscreen view can also start a quick recording of the
// screen it is on (no panel, no countdown): see OnPeerMessage.
class RecController : public ModuleController {
public:
    explicit RecController(const std::wstring &product_id);
    ~RecController() override { Shutdown(); }

    bool Create(ModuleHost *host, HWND window) override;
    void Shutdown() override;
    bool Tooltip(wchar_t *out, size_t capacity) override;
    std::vector<MenuEntry> MenuEntries() override;
    void OnCommand(UINT id) override;
    bool OnTrayClick() override;
    HICON TrayIcon() override;
    void OnIconReset() override { badge_.Reset(); }
    void OnPeerMessage(int message, const HubWire *wire, HWND sender) override;

private:
    // What the next recording captures.
    struct Target {
        bool valid = false;
        bool whole_screen = false;   // a monitor: no frame around it
        RECT rect = {};
        HWND window = nullptr;       // set when the rectangle follows a window
    };

    static VOID CALLBACK TimerProc(HWND hwnd, UINT msg, UINT_PTR id, DWORD time);
    static LRESULT CALLBACK MessageProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam);
    void Tick();
    void SetTick(UINT interval_ms);
    void Toggle();
    void OpenPanel();
    void ClosePanel();
    void ApplyMode(RecPanel::Mode mode);
    void OnPicked();
    void Record();
    void CancelCountdown();
    void BeginRecording();
    void StopRecording(bool silent, unsigned notice_id = 0);
    void FailSession(unsigned message_id);
    void StartQuick(const RECT &screen);
    bool QuickOwnerGone() const;
    void NotifyPeers();
    void RegisterStartHotkey();
    void UnregisterStartHotkey();
    void SetStopHotkey(bool on);
    void ChooseFolder();
    void OpenFolder();
    void Reveal(const std::wstring &path) const;
    bool EnsureFolder();
    bool EnoughSpace(uint32_t bits_per_second, uint32_t seconds) const;
    void LoadSettings();
    DWORD LoadDword(const wchar_t *name, DWORD fallback) const;
    void SaveDword(const wchar_t *name, DWORD value) const;
    void SaveFolder() const;
    void UpdateTip();
    HWND DialogOwner() const;

    std::wstring subkey_;
    std::wstring folder_;
    std::wstring path_;   // file being recorded
    ModuleHost *host_ = nullptr;
    HWND window_ = nullptr;
    HWND message_window_ = nullptr;   // message-only: hotkeys and deferred picker / countdown events
    int shortcut_ = 0;               // index into the start shortcuts, or their count for "off"
    bool hotkey_ = false;            // the start shortcut is registered
    bool stop_hotkey_ = false;
    bool hevc_available_ = false;
    bool hevc_ = false;              // RecFormat: HEVC chosen (used only when available)
    RecPanel::Mode mode_ = RecPanel::Screen;
    bool system_audio_ = true;
    bool microphone_ = false;
    bool cursor_ = true;
    bool reveal_ = true;
    unsigned fps_ = 30;
    bool active_ = false;            // the tray icon shows the recording dot
    bool quick_run_ = false;         // the recording was started by Wave's fullscreen view
    HWND quick_owner_ = nullptr;     // Wave's window while quick_run_: gone means stop and save
    DWORD quick_owner_pid_ = 0;      // the process that owned it then (handles are reused)
    bool suppress_reveal_ = false;   // the next stop leaves Explorer closed (stopped from that view)
    bool announced_ = false;         // the recording state Wave was last told
    BadgeIcon badge_;
    bool com_inited_ = false;
    bool timer_on_ = false;
    unsigned ticks_ = 0;             // recording ticks, for the slower disk-space check
    RecSession session_ = {};
    RecRecorder recorder_;
    RecOptions run_;                 // options of the armed / running recording
    Target target_;
    SnapPick picked_ = {};           // the overlay's result, handled after it has closed
    RecPanel panel_;
    SnapOverlay overlay_;
    RecFrame frame_;
    RecCountdown countdown_;
    wchar_t tip_[96] = {};
};

} // namespace tmt
