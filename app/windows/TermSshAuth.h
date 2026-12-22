// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#pragma once
#include <windows.h>

#include <memory>
#include <string>
#include <vector>

#include "TermAskpass.h"
#include "TermSsh.h"

extern "C" {
#include "ssh_secret.h"
}

namespace tmt {

// The askpass side of one ssh process (terminal or SFTP): owns the named pipe the app's askpass
// mode talks to, answers ssh's own password / passphrase prompt for this host from Credential
// Manager once, asks the user otherwise, and stores a secret the user asked to save only after
// ssh accepted it: Commit() (the SFTP server answered), an exit status other than 255, or — for a
// terminal session, which has no such signal — no further prompt while the session stayed alive
// for 20 s. A secret is held for saving only when its reply reached ssh. When the same prompt
// comes again after the vault answered it, or after this session saved it, the stored secret was
// wrong: it is deleted and the user is asked. A prompt nobody answered in time is closed.
// A jump host's prompt and server-worded text are never filled in and never saved; when the jump
// host would print the same prompt as the target, nothing is filled in or saved at all.
// UI thread only.
class TermSshAuth {
public:
    // What tells that ssh accepted a typed secret: Commit() alone (Signal), or also the session
    // staying alive without another prompt (Quiet).
    enum class Accept { Signal, Quiet };
    TermSshAuth(const TermHost &host, const TermHost *jump, Accept accept);
    ~TermSshAuth();
    TermSshAuth(const TermSshAuth &) = delete;
    TermSshAuth &operator=(const TermSshAuth &) = delete;

    // Opens the pipe and adds SSH_ASKPASS, SSH_ASKPASS_REQUIRE=force, DISPLAY, TMT_ASKPASS_PIPE and
    // TMT_ASKPASS_TOKEN to env (kept sorted). False when the pipe could not be opened.
    bool Prepare(std::vector<std::string> *env);
    void SetOwner(HWND owner) { owner_ = owner; }   // owner of the prompt windows
    void Commit();                 // ssh has authenticated
    void SshExited(int status);    // != 255 commits, 255 drops; ends the auth
    void Invalidate();             // drops a held secret, closes the pipe

private:
    static LRESULT CALLBACK Proc(HWND, UINT, WPARAM, LPARAM);
    void OnPrompt(WPARAM number);
    void OnExpired(WPARAM number);
    SshSecretKind KindFor(const std::string &prompt) const;
    void Hold(const std::string &secret, SshSecretKind kind);
    void Drop();
    void ArmQuietTimer();

    TermHost host_;
    Accept accept_;
    bool vault_ok_ = true;
    HWND msg_ = nullptr, owner_ = nullptr;
    TermAskpassServer server_;
    bool ended_ = false;
    bool tried_[3] = {};        // indexed by SshSecretKind: the vault answers only once each
    bool supplied_[3] = {};     // kinds the vault answered in this session
    bool committed_[3] = {};    // kinds saved by this auth
    int open_prompts_ = 0;      // prompt windows on screen (they can nest)
    WPARAM shown_number_ = 0;   // the request the innermost prompt window is for
    HWND shown_dialog_ = nullptr;
    std::string pending_;       // a secret to save, held until ssh accepts it
    SshSecretKind pending_kind_ = SSH_SECRET_NONE;
    std::shared_ptr<bool> alive_ = std::make_shared<bool>(true);
};

} // namespace tmt
