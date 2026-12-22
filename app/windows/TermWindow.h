// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#pragma once
#include <windows.h>

#include <memory>
#include <string>

#include "TermPlotWindow.h"
#include "TermSsh.h"
#include "TermSshAuth.h"
#include "TermView.h"

extern "C" {
#include "term_config.h"
#include "term_history.h"
#include "term_pty.h"
#include "term_rxview.h"
#include "term_serial.h"
}

namespace tmt {

// What the serial settings dialog edits; stored by TermController.
struct TermSerialOptions {
    TermSerialConfig config;
    bool echo = false;
    int eol = 0;          // 0 CR, 1 LF, 2 CR+LF
    bool dtr = true, rts = true;
    std::wstring settings_key;   // HKCU subkey of the app's settings; holds the macros
};

// One top-level terminal window: a local shell or an ssh session on a pseudo console, or a
// serial port. The window deletes itself when it is destroyed; a 16 ms timer polls the
// non-blocking reads and drains the pending writes. Serial windows add Clear and Log to File to
// the window menu, a menu bar (text / hex / mixed view, timestamps, live plot, macros) and a send
// box with an in-memory history.
class TermWindow {
public:
    // Both return false (after telling the user why) when the session could not start.
    static bool OpenShell(const std::wstring &shell_exe);
    static bool OpenSerial(const TermPortInfo &port, const TermSerialOptions &options);
    // Runs the Windows OpenSSH client for host, through jump when it is not null.
    static bool OpenSsh(const TermHost &host, const TermHost *jump);
    static void CloseAll();

private:
    TermWindow() = default;
    ~TermWindow() { vt_screen_destroy(screen_); }
    static LRESULT CALLBACK Proc(HWND, UINT, WPARAM, LPARAM);
    bool Init(const std::wstring &title);
    bool StartShell(const std::wstring &shell_exe);
    bool StartSerial(const TermPortInfo &port);
    bool StartSsh(const TermHost &host, const TermHost *jump);
    void Tick();
    void End(const std::wstring &message);
    void OnInput(const std::string &bytes);
    // Queues bytes for the session; Flush sends them a budget at a time (also from Tick).
    void Write(const std::string &bytes);
    void Flush();
    void OnGrid(int rows, int cols);
    void AddSerialMenu();
    bool OnShortcut(WPARAM vk);
    void Clear();
    void ToggleLog();
    void StopLog();
    void UpdateLogMenu();
    void AddSerialUi();
    void Layout(int width, int height);
    void FeedSerial(const unsigned char *data, size_t n);
    void SetRxMode(TermRxMode mode);
    void OnSerialCommand(UINT id);
    void UpdateSerialMenu(HMENU menu);
    // Sends the send box (or `macro` when not null): text plus the line ending, or hex bytes.
    void SendBox(const std::wstring *macro);
    std::wstring Macro(int index) const;
    void SaveMacro(int index);
    static LRESULT CALLBACK SendEditProc(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);

    HWND hwnd_ = nullptr;
    TermView view_;
    VtScreen *screen_ = nullptr;
    TermPty pty_ = {-1, -1, 0};
    int serial_ = -1;
    bool is_serial_ = false, is_ssh_ = false, dead_ = false, creating_ = false;
    TermSerialOptions options_;
    std::string out_;           // bytes not yet accepted by the port / pipe, from out_pos_
    size_t out_pos_ = 0;
    std::unique_ptr<TermSshAuth> auth_;   // ssh sessions: the askpass side
    HANDLE log_ = INVALID_HANDLE_VALUE;   // serial receive log, raw bytes
    unsigned char buf_[8192];
    // Serial extras.
    TermRxView rx_ = {TERM_RXVIEW_TEXT, 0, 0};
    bool timestamps_ = false;
    HWND send_edit_ = nullptr, send_hex_ = nullptr, send_button_ = nullptr;
    HFONT ui_font_ = nullptr;
    TermHistory history_ = {};   // lines sent from the send box, this window only, never stored
    TermPlotWindow plot_;
};

} // namespace tmt
