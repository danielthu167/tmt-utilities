// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#pragma once
#include <windows.h>

#include <string>

namespace tmt {

// Askpass mode of the app's own exe. ssh starts the program named by SSH_ASKPASS with the prompt
// as its only argument; when TMT_ASKPASS_PIPE and TMT_ASKPASS_TOKEN are set this relays the prompt
// to the running app over that named pipe and prints the answer on stdout. It shows no window,
// logs nothing and prints nothing but the answer. Returns false when this start is not an askpass
// run (the app then starts normally); otherwise *exit_code is the process exit code.
bool TermAskpassClientMain(int *exit_code);

// A security descriptor whose DACL grants access to the current user only (LocalFree it).
// Null on failure.
PSECURITY_DESCRIPTOR TermCurrentUserOnlySd();

// The app's end: one named pipe per ssh process. Only the current user may open the pipe (its
// DACL names that user alone, remote clients are refused), the client must be this same exe, and
// every request must carry the random per-session token. Framing: askpass_wire.h.
// Start / Stop / TakePrompt / Reply: UI thread.
class TermAskpassServer {
public:
    TermAskpassServer() = default;
    ~TermAskpassServer() { Stop(); }
    TermAskpassServer(const TermAskpassServer &) = delete;
    TermAskpassServer &operator=(const TermAskpassServer &) = delete;

    // Opens the pipe and starts the worker. `message` is posted to `notify` (wParam = request
    // number) for every authenticated prompt. `expired_message` (0 = none) is posted with the
    // same number when that request ended without a reply: nobody answered in time.
    bool Start(HWND notify, UINT message, UINT expired_message = 0);
    // How long a prompt waits for Reply (110 s by default, just under ssh's own patience).
    // Before Start.
    void SetReplyTimeout(DWORD ms) { reply_ms_ = ms; }
    // Rejects a pending prompt, closes the pipe and joins the worker.
    void Stop();
    const std::wstring &pipe_name() const { return name_; }
    const std::string &token() const { return token_; }
    // The prompt of request `number` (UTF-8). False when that request is no longer waiting.
    bool TakePrompt(WPARAM number, std::string *prompt);
    // Answers request `number`; a null answer rejects. The answer is wiped once it is sent.
    // True when the reply was taken for that request; false when the request is no longer
    // waiting (it timed out, was answered already, or the server stopped): nothing was sent.
    bool Reply(WPARAM number, const std::string *answer);

private:
    static DWORD WINAPI ThreadMain(void *self);
    void Run();
    bool ReadRequest(HANDLE pipe, std::string *prompt);
    bool ClientIsThisExe(HANDLE pipe) const;

    std::wstring name_;
    std::string token_;
    HWND notify_ = nullptr;
    UINT message_ = 0, expired_message_ = 0;
    DWORD reply_ms_ = 110000;
    HANDLE pipe_ = INVALID_HANDLE_VALUE, thread_ = nullptr, stop_ = nullptr, replied_ = nullptr;
    CRITICAL_SECTION lock_ = {};
    bool lock_ready_ = false;
    // Guarded by lock_.
    unsigned long number_ = 0;      // current request; 0 = none waiting
    std::string prompt_, answer_;
    bool has_answer_ = false;
};

} // namespace tmt
