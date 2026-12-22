// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#pragma once
#include <windows.h>

#include <string>
#include <vector>

extern "C" {
#include "term_host.h"
#include "term_win_ssh.h"
}

namespace tmt {

// %LOCALAPPDATA%\<app name of this channel>, created on first use. Empty when it cannot be made.
std::wstring TermDataDir();
// <data dir>\known_hosts: the only host key file ssh is given (never %USERPROFILE%\.ssh).
std::wstring TermKnownHostsPath();
// %SystemRoot%\System32\OpenSSH\ssh.exe when the Windows OpenSSH client is installed, else empty.
std::wstring TermSshExePath();
// "NAME=value" (UTF-8) for ssh: an allow-list of this process's variables plus TERM, sorted.
// SHELL is never passed, so a ProxyCommand always runs through cmd.exe.
std::vector<std::string> TermSshEnvironment();
// Sorts "NAME=value" entries the way a Windows environment block is ordered.
void TermSortEnvironment(std::vector<std::string> *env);
// A random version 4 UUID (36 characters). Empty when the system generator fails.
std::string TermNewHostId();
// Overwrites the characters before the string is released.
void TermWipe(std::string &s);
void TermWipe(std::wstring &s);

enum class TermSshCommandError { None, NoOpenSsh, DataDir, Host, Jump };

// The ssh.exe argv for host (through jump when not null). `sftp` builds the SFTP subsystem argv.
TermSshCommandError TermBuildSshCommand(const TermHost &host, const TermHost *jump, bool sftp,
                                        TermWinSshArgv *out);
// The message for a TermSshCommandError (from the string table).
std::wstring TermSshErrorText(TermSshCommandError error);

// The saved SSH hosts: <data dir>\hosts.bin, the core host codec's bytes protected with DPAPI
// for the current user. Passwords are never in this file.
class TermHostStore {
public:
    static constexpr int kMaxHosts = 200;
    // False when the file exists but cannot be read (the list stays empty; nothing is overwritten
    // until the user saves a host).
    bool Load();
    bool Save() const;
    std::vector<TermHost> &hosts() { return hosts_; }
    const std::vector<TermHost> &hosts() const { return hosts_; }
    const TermHost *Find(const char *id) const;
    // The jump host of `host` (null when it has none or the record is gone).
    const TermHost *JumpOf(const TermHost &host) const;
    // "label" or "user@host" for menus and titles.
    static std::wstring DisplayName(const TermHost &host);

private:
    std::vector<TermHost> hosts_;
};

} // namespace tmt
