// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#pragma once
#include <string>
#include <utility>
#include <vector>

#include "ModuleController.h"
#include "TermSsh.h"
#include "TermWindow.h"

namespace tmt {

// Term: a local shell, SSH sessions to saved hosts (the Windows OpenSSH client on ConPTY) and
// serial ports, each in its own top-level window.
class TermController : public ModuleController {
public:
    explicit TermController(std::wstring product_id) : product_id_(std::move(product_id)) {}
    ~TermController() override { Shutdown(); }

    bool Create(ModuleHost *host, HWND window) override;
    void Shutdown() override;
    bool Tooltip(wchar_t *out, size_t capacity) override;
    std::vector<MenuEntry> MenuEntries() override;
    void OnCommand(UINT id) override;

private:
    static LRESULT CALLBACK MsgProc(HWND, UINT, WPARAM, LPARAM);
    static void OnPortsChanged(void *ctx);
    void RefreshPorts();
    void LoadSettings();
    void SaveSettings() const;
    void OpenHost(const TermHost &host, bool sftp);
    void ManageHosts();

    static constexpr int kMaxPorts = 16;
    std::wstring product_id_;
    HWND msg_ = nullptr;
    void *watch_ = nullptr;
    TermPortInfo ports_[kMaxPorts] = {};
    int port_count_ = 0;
    TermSerialOptions options_;
    int shell_ = 0;   // 0 Command Prompt, 1 PowerShell
    TermHostStore hosts_;
    bool hosts_ok_ = true;   // false: hosts.bin exists but could not be read
};

} // namespace tmt
