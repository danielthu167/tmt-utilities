// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
// The askpass pipe end to end: this test starts itself as the askpass helper (the server only
// accepts its own exe) and checks the answer, a wrong token, a rejected prompt, a prompt nobody
// answers in time, and a helper started through another path to the same exe.
#include <windows.h>

#include <cstdio>
#include <string>

#include "TermAskpass.h"

namespace {

int g_failures = 0;
#define CHECK(cond) \
    do { \
        if (!(cond)) { \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
            g_failures++; \
        } \
    } while (0)

constexpr UINT kPromptMessage = WM_APP + 1, kExpiredMessage = WM_APP + 2;

struct Run {
    DWORD exit_code = 999;
    std::string out;          // the helper's stdout
    std::string prompt;       // what the server received
    int prompts = 0;
    int expired = 0;          // "nobody answered" notices
    bool taken = false;       // what Reply returned
    bool second_taken = true; // what a second Reply for the same request returned
    WPARAM number = 0;
};

// Starts this exe as the helper with `token`, pumps messages until it exits, answers a prompt
// with `answer` (null rejects). `late`: the prompt is answered only after the server gave up.
// `exe_path`: another path to this same exe.
Run RunHelper(tmt::TermAskpassServer &server, HWND window, const std::wstring &token, const std::string *answer,
              bool late = false, const wchar_t *exe_path = nullptr)
{
    Run run;
    SECURITY_ATTRIBUTES sa = {sizeof sa, nullptr, TRUE};
    HANDLE out_r = nullptr, out_w = nullptr;
    CreatePipe(&out_r, &out_w, &sa, 0);
    SetHandleInformation(out_r, HANDLE_FLAG_INHERIT, 0);
    wchar_t exe[1024];
    GetModuleFileNameW(nullptr, exe, 1024);
    std::wstring cmd = std::wstring(L"\"") + (exe_path ? exe_path : exe) + L"\" \"user@host's password: \"";
    SetEnvironmentVariableW(L"TMT_ASKPASS_PIPE", server.pipe_name().c_str());
    SetEnvironmentVariableW(L"TMT_ASKPASS_TOKEN", token.c_str());
    STARTUPINFOW si = {};
    si.cb = sizeof si;
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdOutput = out_w;
    si.hStdError = GetStdHandle(STD_ERROR_HANDLE);
    PROCESS_INFORMATION pi = {};
    BOOL started = CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, TRUE, 0, nullptr, nullptr, &si, &pi);
    SetEnvironmentVariableW(L"TMT_ASKPASS_PIPE", nullptr);
    SetEnvironmentVariableW(L"TMT_ASKPASS_TOKEN", nullptr);
    CloseHandle(out_w);
    CHECK(started);
    if (!started) {
        CloseHandle(out_r);
        return run;
    }
    DWORD deadline = GetTickCount() + 20000;
    for (;;) {
        DWORD w = MsgWaitForMultipleObjects(1, &pi.hProcess, FALSE, 100, QS_ALLINPUT);
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            if (msg.hwnd == window && msg.message == kPromptMessage) {
                run.prompts++;
                run.number = msg.wParam;
                CHECK(server.TakePrompt(msg.wParam, &run.prompt));
                if (!late) {
                    run.taken = server.Reply(msg.wParam, answer);
                    run.second_taken = server.Reply(msg.wParam, answer);   // a second reply is ignored
                }
            } else if (msg.hwnd == window && msg.message == kExpiredMessage) {
                run.expired++;
                CHECK(msg.wParam == run.number);
                // Too late: the reply is refused, so the caller knows ssh never got it.
                run.taken = server.Reply(msg.wParam, answer);
                run.second_taken = false;
            } else {
                DispatchMessageW(&msg);
            }
        }
        if (w == WAIT_OBJECT_0)
            break;
        if (static_cast<LONG>(GetTickCount() - deadline) > 0) {
            TerminateProcess(pi.hProcess, 998);
            break;
        }
    }
    WaitForSingleObject(pi.hProcess, 5000);
    GetExitCodeProcess(pi.hProcess, &run.exit_code);
    char buf[256];
    DWORD got = 0;
    while (ReadFile(out_r, buf, sizeof buf, &got, nullptr) && got > 0)
        run.out.append(buf, got);
    CloseHandle(out_r);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return run;
}

} // namespace

int wmain()
{
    int code = 0;
    if (tmt::TermAskpassClientMain(&code))
        return code;   // this process is the helper

    HWND window = CreateWindowExW(0, L"STATIC", L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, nullptr, nullptr);
    CHECK(window != nullptr);
    tmt::TermAskpassServer server;
    server.SetReplyTimeout(1500);
    CHECK(server.Start(window, kPromptMessage, kExpiredMessage));
    CHECK(!server.Reply(1, nullptr));   // nothing is waiting
    CHECK(server.token().size() == 64);
    CHECK(server.pipe_name().rfind(L"\\\\.\\pipe\\tmt-term-askpass-", 0) == 0);
    std::wstring token(server.token().begin(), server.token().end());

    // A second instance of the pipe name cannot be opened by anyone (max instances 1).
    HANDLE squat = CreateNamedPipeW(server.pipe_name().c_str(), PIPE_ACCESS_DUPLEX, PIPE_TYPE_BYTE, 1, 64, 64, 0, nullptr);
    CHECK(squat == INVALID_HANDLE_VALUE);

    std::string secret = "s3cret pa\xC3\x9Fword";
    Run ok = RunHelper(server, window, token, &secret);
    CHECK(ok.exit_code == 0);
    CHECK(ok.prompts == 1);
    CHECK(ok.prompt == "user@host's password: ");
    CHECK(ok.out == secret + "\n");
    CHECK(ok.taken && !ok.second_taken && ok.expired == 0);

    // The pipe serves the next helper after the first one.
    std::string empty;
    Run again = RunHelper(server, window, token, &empty);
    CHECK(again.exit_code == 0 && again.prompts == 1 && again.out == "\n");

    // A wrong token never reaches the UI and gets no answer.
    Run bad = RunHelper(server, window, token + L"0", &secret);
    CHECK(bad.exit_code == 1);
    CHECK(bad.prompts == 0);
    CHECK(bad.out.empty());

    // A rejected prompt: the helper fails and prints nothing.
    Run no = RunHelper(server, window, token, nullptr);
    CHECK(no.exit_code == 1 && no.prompts == 1 && no.out.empty());
    CHECK(no.taken && !no.second_taken);

    // Nobody answers in time: the helper fails, the UI is told once, and an answer that comes
    // afterwards is refused (so it is never taken for a secret ssh accepted).
    Run slow = RunHelper(server, window, token, &secret, true);
    CHECK(slow.exit_code == 1 && slow.prompts == 1 && slow.out.empty());
    CHECK(slow.expired == 1 && !slow.taken);
    // The pipe still serves the next prompt.
    Run after = RunHelper(server, window, token, &secret);
    CHECK(after.exit_code == 0 && after.taken && after.out == secret + "\n");

    // The same exe started through another path (a `subst` drive): still accepted, because both
    // ends name the image the same way.
    {
        wchar_t exe[1024];
        GetModuleFileNameW(nullptr, exe, 1024);
        std::wstring full = exe;
        size_t slash = full.find_last_of(L'\\');
        DWORD used = GetLogicalDrives();
        wchar_t drive[3] = {0, L':', 0};
        for (wchar_t letter = L'Z'; letter >= L'G' && !drive[0]; letter--)
            if (!(used & (1u << (letter - L'A'))))
                drive[0] = letter;
        if (drive[0] && slash != std::wstring::npos && slash > 2 &&
            DefineDosDeviceW(0, drive, full.substr(0, slash).c_str())) {
            std::wstring alias = std::wstring(drive) + full.substr(slash);
            Run mapped = RunHelper(server, window, token, &secret, false, alias.c_str());
            CHECK(DefineDosDeviceW(DDD_REMOVE_DEFINITION | DDD_EXACT_MATCH_ON_REMOVE, drive, full.substr(0, slash).c_str()));
            CHECK(mapped.exit_code == 0 && mapped.prompts == 1 && mapped.out == secret + "\n");
        } else {
            std::fprintf(stderr, "note: no drive letter to map, alias path not tested\n");
        }
    }

    server.Stop();
    CHECK(server.token().empty());
    DestroyWindow(window);
    return g_failures == 0 ? 0 : 1;
}
