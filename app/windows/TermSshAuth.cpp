// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "TermSshAuth.h"

#include <algorithm>

#include "Strings.h"
#include "TermDialogs.h"
#include "TermVault.h"

extern "C" {
#include "ssh_prompt.h"
}

namespace tmt {
namespace {

const wchar_t kClass[] = L"TmtTermSshAuth";
constexpr UINT WM_ASKPASS_PROMPT = WM_APP + 60;
constexpr UINT WM_ASKPASS_EXPIRED = WM_APP + 61;
constexpr UINT_PTR kSaveTimer = 1;
// A terminal session has no "authenticated" signal: a refused secret brings the prompt back (or
// ends ssh with 255) within the server's delay, so a session that is still alive and asked nothing
// more for this long accepted it.
constexpr UINT kQuietMs = 20000;

std::string LocalUser()
{
    wchar_t user[257];
    DWORD n = 257;
    return GetUserNameW(user, &n) ? WideToUtf8(user) : std::string();
}

TermSecretKind VaultKind(SshSecretKind kind)
{
    return kind == SSH_SECRET_PASSPHRASE ? TermSecretKind::Passphrase : TermSecretKind::Password;
}

} // namespace

TermSshAuth::TermSshAuth(const TermHost &host, const TermHost *jump, Accept accept) : host_(host), accept_(accept)
{
    std::string user = LocalUser();
    vault_ok_ = !(jump && ssh_secret_jump_ambiguous(&host, jump, user.c_str()));
    static bool registered = false;
    if (!registered) {
        WNDCLASSW wc = {};
        wc.lpfnWndProc = Proc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpszClassName = kClass;
        registered = RegisterClassW(&wc) != 0;
    }
    msg_ = CreateWindowExW(0, kClass, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, GetModuleHandleW(nullptr), this);
}

TermSshAuth::~TermSshAuth()
{
    *alive_ = false;
    Invalidate();
    if (msg_)
        DestroyWindow(msg_);
}

bool TermSshAuth::Prepare(std::vector<std::string> *env)
{
    wchar_t exe[1024];
    DWORD n = GetModuleFileNameW(nullptr, exe, 1024);
    if (!msg_ || n == 0 || n >= 1024 || ended_ || !server_.Start(msg_, WM_ASKPASS_PROMPT, WM_ASKPASS_EXPIRED))
        return false;
    env->push_back("SSH_ASKPASS=" + WideToUtf8(exe));
    env->push_back("SSH_ASKPASS_REQUIRE=force");
    env->push_back("DISPLAY=:0");   // only for OpenSSH before 8.4, which ignores SSH_ASKPASS without it
    env->push_back("TMT_ASKPASS_PIPE=" + WideToUtf8(server_.pipe_name()));
    env->push_back("TMT_ASKPASS_TOKEN=" + server_.token());
    TermSortEnvironment(env);
    return true;
}

LRESULT CALLBACK TermSshAuth::Proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_NCCREATE)
        SetWindowLongPtrW(hwnd, GWLP_USERDATA,
                          reinterpret_cast<LONG_PTR>(reinterpret_cast<CREATESTRUCTW *>(lp)->lpCreateParams));
    TermSshAuth *self = reinterpret_cast<TermSshAuth *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (self && msg == WM_ASKPASS_PROMPT) {
        self->OnPrompt(wp);
        return 0;
    }
    if (self && msg == WM_ASKPASS_EXPIRED) {
        self->OnExpired(wp);
        return 0;
    }
    if (self && msg == WM_TIMER && wp == kSaveTimer) {
        KillTimer(hwnd, kSaveTimer);
        if (self->open_prompts_ > 0)
            self->ArmQuietTimer();   // ssh is still asking: not authenticated yet
        else
            self->Commit();
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

SshSecretKind TermSshAuth::KindFor(const std::string &prompt) const
{
    if (!vault_ok_)
        return SSH_SECRET_NONE;
    // Windows OpenSSH may print the account name in lower case when the host has no user.
    std::string user = LocalUser(), lower = user;
    std::transform(lower.begin(), lower.end(), lower.begin(),
                   [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; });
    SshSecretKind kind = ssh_secret_kind_for_prompt(prompt.data(), prompt.size(), &host_, user.c_str(), nullptr,
                                                    SSH_SECRET_WINDOWS_PATHS);
    if (kind == SSH_SECRET_NONE && lower != user)
        kind = ssh_secret_kind_for_prompt(prompt.data(), prompt.size(), &host_, lower.c_str(), nullptr,
                                          SSH_SECRET_WINDOWS_PATHS);
    return kind;
}

void TermSshAuth::OnPrompt(WPARAM number)
{
    std::string prompt;
    if (!server_.TakePrompt(number, &prompt))
        return;
    if (ended_) {
        server_.Reply(number, nullptr);
        return;
    }
    SshPromptKind what = ssh_prompt_classify(prompt.data(), prompt.size());
    // Only ssh's own prompts for this host map to a saved secret.
    SshSecretKind kind = what == SSH_PROMPT_SECRET ? KindFor(prompt) : SSH_SECRET_NONE;
    if (pending_kind_ != SSH_SECRET_NONE && pending_kind_ != kind)
        ArmQuietTimer();   // another question: authentication is still going on
    if (kind != SSH_SECRET_NONE) {
        if (pending_kind_ == kind)
            Drop();   // asked again: the secret to save was wrong
        if (supplied_[kind] || committed_[kind]) {
            // The same prompt again after the vault answered it, or after this session saved it:
            // the stored secret is wrong, whoever saved it. It is not replayed on the next connect.
            supplied_[kind] = committed_[kind] = false;
            TermVault::Delete(host_.id, VaultKind(kind));
        }
        bool first = !tried_[kind];
        tried_[kind] = true;   // the vault answers once; after that the user is asked
        std::string stored;
        if (first && TermVault::Read(host_.id, VaultKind(kind), &stored)) {
            supplied_[kind] = server_.Reply(number, &stored);
            TermWipe(stored);
            if (supplied_[kind])
                return;
            if (!server_.TakePrompt(number, &prompt))
                return;   // the request is gone: nothing to ask
        }
    }
    TermPromptKind ui = what == SSH_PROMPT_HOST_KEY ? TermPromptKind::HostKey
                        : what == SSH_PROMPT_SECRET ? TermPromptKind::Secret : TermPromptKind::Other;
    std::shared_ptr<bool> alive = alive_;
    // Prompt windows can nest (a second request while one is open): the innermost is tracked, the
    // outer one is restored when it closes.
    WPARAM outer_number = shown_number_;
    HWND outer_dialog = shown_dialog_;
    shown_number_ = number;
    shown_dialog_ = nullptr;
    open_prompts_++;
    TermPromptResult result = TermShowPrompt(owner_, Utf8ToWide(prompt.c_str()), ui, kind != SSH_SECRET_NONE,
                                             &shown_dialog_);
    if (!*alive) {   // the session went away while the prompt was open
        TermWipe(result.answer);
        return;
    }
    open_prompts_--;
    shown_number_ = outer_number;
    shown_dialog_ = outer_dialog;
    if (!result.accepted || ended_) {
        TermWipe(result.answer);
        server_.Reply(number, nullptr);
        return;
    }
    if (ui == TermPromptKind::HostKey)
        result.answer = "yes";   // the literal ssh expects, whatever the window returned
    // Held for saving only when ssh really got it: a reply that came too late was dropped.
    bool taken = server_.Reply(number, &result.answer);
    if (taken && result.save && kind != SSH_SECRET_NONE && !result.answer.empty())
        Hold(result.answer, kind);
    else
        ArmQuietTimer();   // a secret held earlier waits its full time after this answer too
    TermWipe(result.answer);
}

void TermSshAuth::OnExpired(WPARAM number)
{
    // Nobody answered in time and ssh was told so: the window must not stay open for an answer
    // that can no longer be delivered.
    if (number != 0 && number == shown_number_ && shown_dialog_)
        TermCancelPrompt(shown_dialog_);
}

void TermSshAuth::ArmQuietTimer()
{
    if (msg_ && accept_ == Accept::Quiet && pending_kind_ != SSH_SECRET_NONE)
        SetTimer(msg_, kSaveTimer, kQuietMs, nullptr);
}

void TermSshAuth::Hold(const std::string &secret, SshSecretKind kind)
{
    Drop();
    if (ended_)
        return;
    pending_ = secret;
    pending_kind_ = kind;
    ArmQuietTimer();
}

void TermSshAuth::Commit()
{
    if (ended_)
        return;
    if (!pending_.empty() && pending_kind_ != SSH_SECRET_NONE &&
        TermVault::Write(host_, VaultKind(pending_kind_), pending_))
        committed_[pending_kind_] = true;
    Drop();
}

void TermSshAuth::Drop()
{
    TermWipe(pending_);
    pending_kind_ = SSH_SECRET_NONE;
    if (msg_)
        KillTimer(msg_, kSaveTimer);
}

void TermSshAuth::SshExited(int status)
{
    if (ended_)
        return;
    if (status != 255)
        Commit();
    Invalidate();
}

void TermSshAuth::Invalidate()
{
    ended_ = true;
    Drop();
    server_.Stop();
}

} // namespace tmt
