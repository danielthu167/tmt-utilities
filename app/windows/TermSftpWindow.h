// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#pragma once
#include <windows.h>

#include <memory>
#include <string>
#include <vector>

#include "TermSftpWorker.h"
#include "TermSsh.h"
#include "TermSshAuth.h"

namespace tmt {

// The file browser of one saved host: this PC on the left, the server on the right, copy in both
// directions. One `ssh.exe -T -s … sftp` child per window; the window deletes itself when it is
// destroyed.
class TermSftpWindow {
public:
    // False (after telling the user why) when ssh could not be started.
    static bool Open(const TermHost &host, const TermHost *jump);
    static void CloseAll();

private:
    TermSftpWindow() = default;
    static LRESULT CALLBACK Proc(HWND, UINT, WPARAM, LPARAM);
    bool Start(const TermHost &host, const TermHost *jump);
    void CreateControls();
    void ApplyFont();
    void Layout();
    void UpdateButtons();
    void SetStatus(const std::wstring &text);
    void LoadLocal(const std::wstring &dir);
    void LocalUp();
    void RemoteUp();
    void RequestRemote(const std::string &dir);
    void Activate(bool remote, int index);
    void Upload();
    void Download();
    void OnEvent(TermSftpEvent *event);
    void OnTimer();
    LRESULT OnNotify(NMHDR *header);

    HWND hwnd_ = nullptr;
    HWND local_up_ = nullptr, local_path_ = nullptr, local_list_ = nullptr;
    HWND remote_up_ = nullptr, remote_path_ = nullptr, remote_list_ = nullptr;
    HWND upload_ = nullptr, download_ = nullptr, refresh_ = nullptr, cancel_ = nullptr;
    HWND progress_ = nullptr, status_ = nullptr;
    HFONT font_ = nullptr;
    int icon_folder_ = 0, icon_file_ = 0;
    bool creating_ = false;
    bool ready_ = false, closed_ = false, busy_ = false, listing_ = false;
    std::wstring local_dir_;                  // no trailing backslash; empty = the list of drives
    std::vector<TermLocalEntry> local_;
    std::string remote_dir_;                  // the server's bytes
    std::vector<TermSftpEntry> remote_;
    std::wstring cell_;                       // text handed to the list for one cell
    std::unique_ptr<TermSshAuth> auth_;
    TermSftpWorker worker_;
};

} // namespace tmt
