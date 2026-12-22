// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "TermAskpass.h"

#include <bcrypt.h>
#include <sddl.h>
#include <shellapi.h>

#include <cstring>
#include <cwchar>
#include <vector>

#include "Strings.h"
#include "TermSsh.h"

extern "C" {
#include "askpass_wire.h"
}

namespace tmt {
namespace {

const wchar_t kPipePrefix[] = L"\\\\.\\pipe\\tmt-term-askpass-";
constexpr DWORD kRequestMs = 5000;      // whole request: token line + frame
constexpr size_t kMaxTokenLine = 128;

// The image file of a process as the kernel names it (\Device\HarddiskVolume3\…): the same
// string for one file whatever path it was started through (a `subst` or mapped drive, a short
// name, a junction). Empty on failure.
std::wstring ImagePath(HANDLE process)
{
    wchar_t path[2048];
    DWORD n = 2048;
    return QueryFullProcessImageNameW(process, PROCESS_NAME_NATIVE, path, &n) && n > 0 ? std::wstring(path, n)
                                                                                      : std::wstring();
}

// Both sides are asked the same way; GetModuleFileNameW would give the path as launched.
bool SameImage(DWORD pid)
{
    std::wstring self = ImagePath(GetCurrentProcess());
    HANDLE proc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (self.empty() || !proc) {
        if (proc)
            CloseHandle(proc);
        return false;
    }
    std::wstring other = ImagePath(proc);
    CloseHandle(proc);
    return !other.empty() && CompareStringOrdinal(self.c_str(), static_cast<int>(self.size()), other.c_str(),
                                                  static_cast<int>(other.size()), TRUE) == CSTR_EQUAL;
}

std::string RandomHex(size_t bytes)
{
    std::vector<unsigned char> raw(bytes);
    if (BCryptGenRandom(nullptr, raw.data(), static_cast<ULONG>(raw.size()), BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0)
        return std::string();
    static const char kHex[] = "0123456789abcdef";
    std::string out;
    for (unsigned char b : raw) {
        out += kHex[b >> 4];
        out += kHex[b & 15];
    }
    SecureZeroMemory(raw.data(), raw.size());
    return out;
}

PSECURITY_DESCRIPTOR CurrentUserOnly()
{
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token))
        return nullptr;
    unsigned char buf[sizeof(TOKEN_USER) + SECURITY_MAX_SID_SIZE];
    DWORD len = 0;
    PSECURITY_DESCRIPTOR sd = nullptr;
    LPWSTR sid = nullptr;
    if (GetTokenInformation(token, TokenUser, buf, sizeof buf, &len) &&
        ConvertSidToStringSidW(reinterpret_cast<TOKEN_USER *>(buf)->User.Sid, &sid)) {
        std::wstring sddl = std::wstring(L"D:P(A;;GA;;;") + sid + L")";
        ConvertStringSecurityDescriptorToSecurityDescriptorW(sddl.c_str(), SDDL_REVISION_1, &sd, nullptr);
        LocalFree(sid);
    }
    CloseHandle(token);
    return sd;
}

// Overlapped read or write of exactly n bytes, ended early by `stop` or the deadline.
bool Transfer(HANDLE pipe, bool write, void *buf, DWORD n, HANDLE stop, DWORD deadline_tick)
{
    unsigned char *p = static_cast<unsigned char *>(buf);
    OVERLAPPED ov = {};
    ov.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!ov.hEvent)
        return false;
    bool ok = true;
    while (ok && n > 0) {
        DWORD done = 0;
        ResetEvent(ov.hEvent);
        BOOL r = write ? WriteFile(pipe, p, n, &done, &ov) : ReadFile(pipe, p, n, &done, &ov);
        if (!r && GetLastError() == ERROR_IO_PENDING) {
            DWORD now = GetTickCount();
            DWORD left = static_cast<LONG>(deadline_tick - now) > 0 ? deadline_tick - now : 0;
            HANDLE wait[2] = {ov.hEvent, stop};
            if (WaitForMultipleObjects(2, wait, FALSE, left) != WAIT_OBJECT_0) {
                CancelIoEx(pipe, &ov);
                GetOverlappedResult(pipe, &ov, &done, TRUE);
                ok = false;
                break;
            }
            r = GetOverlappedResult(pipe, &ov, &done, FALSE);
        }
        if (!r || done == 0)
            ok = false;
        p += done;
        n -= done;
    }
    CloseHandle(ov.hEvent);
    return ok;
}

bool WriteAll(HANDLE h, const void *data, DWORD n)
{
    const unsigned char *p = static_cast<const unsigned char *>(data);
    while (n > 0) {
        DWORD put = 0;
        if (!WriteFile(h, p, n, &put, nullptr) || put == 0)
            return false;
        p += put;
        n -= put;
    }
    return true;
}

bool ReadAll(HANDLE h, void *data, DWORD n)
{
    unsigned char *p = static_cast<unsigned char *>(data);
    while (n > 0) {
        DWORD got = 0;
        if (!ReadFile(h, p, n, &got, nullptr) || got == 0)
            return false;
        p += got;
        n -= got;
    }
    return true;
}

int ClientRun(const std::wstring &pipe_name, const std::string &token, const std::string &prompt)
{
    if (pipe_name.compare(0, wcslen(kPipePrefix), kPipePrefix) != 0)
        return 1;
    HANDLE pipe = INVALID_HANDLE_VALUE;
    for (int tries = 0; tries < 50 && pipe == INVALID_HANDLE_VALUE; tries++) {
        // SECURITY_IDENTIFICATION: the server may learn who we are, never act as us.
        pipe = CreateFileW(pipe_name.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
                           SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION, nullptr);
        if (pipe == INVALID_HANDLE_VALUE) {
            if (GetLastError() != ERROR_PIPE_BUSY)
                return 1;
            WaitNamedPipeW(pipe_name.c_str(), 200);
        }
    }
    if (pipe == INVALID_HANDLE_VALUE)
        return 1;
    // The other end must be this same program: the token goes to nobody else.
    ULONG server_pid = 0;
    if (!GetNamedPipeServerProcessId(pipe, &server_pid) || !SameImage(server_pid)) {
        CloseHandle(pipe);
        return 1;
    }
    int rc = 1;
    unsigned char hdr[ASKPASS_WIRE_REPLY_HDR];
    static char answer[ASKPASS_WIRE_MAX + 1];
    DWORD prompt_len = static_cast<DWORD>(prompt.size() > ASKPASS_WIRE_MAX ? ASKPASS_WIRE_MAX : prompt.size());
    askpass_wire_put_u32le(hdr, prompt_len);
    if (WriteAll(pipe, token.data(), static_cast<DWORD>(token.size())) && WriteAll(pipe, "\n", 1) &&
        WriteAll(pipe, hdr, 4) && WriteAll(pipe, prompt.data(), prompt_len) && ReadAll(pipe, hdr, sizeof hdr)) {
        uint32_t len = askpass_wire_get_u32le(hdr + 1);
        if (hdr[0] == 1 && askpass_wire_len_ok(len) && (len == 0 || ReadAll(pipe, answer, len))) {
            answer[len] = '\n';
            HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
            if (out && out != INVALID_HANDLE_VALUE && WriteAll(out, answer, len + 1))
                rc = 0;
        }
    }
    SecureZeroMemory(answer, sizeof answer);
    CloseHandle(pipe);
    return rc;
}

} // namespace

PSECURITY_DESCRIPTOR TermCurrentUserOnlySd()
{
    return CurrentUserOnly();
}

bool TermAskpassClientMain(int *exit_code)
{
    wchar_t pipe_name[256], token[256];
    DWORD pn = GetEnvironmentVariableW(L"TMT_ASKPASS_PIPE", pipe_name, 256);
    DWORD tn = GetEnvironmentVariableW(L"TMT_ASKPASS_TOKEN", token, 256);
    if (pn == 0 || pn >= 256 || tn == 0 || tn >= 256)
        return false;
    *exit_code = 1;
    int argc = 0;
    LPWSTR *argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (argv && argc >= 2) {
        std::string prompt = WideToUtf8(argv[1]);
        std::string tok = WideToUtf8(token);
        *exit_code = ClientRun(pipe_name, tok, prompt);
        TermWipe(tok);
    }
    if (argv)
        LocalFree(argv);
    SecureZeroMemory(token, sizeof token);
    return true;
}

bool TermAskpassServer::Start(HWND notify, UINT message, UINT expired_message)
{
    Stop();
    notify_ = notify;
    message_ = message;
    expired_message_ = expired_message;
    token_ = RandomHex(32);
    std::string suffix = RandomHex(16);
    if (token_.empty() || suffix.empty())
        return false;
    name_ = kPipePrefix + std::to_wstring(GetCurrentProcessId()) + L"-" + Utf8ToWide(suffix.c_str());
    PSECURITY_DESCRIPTOR sd = CurrentUserOnly();
    if (!sd)
        return false;
    SECURITY_ATTRIBUTES sa = {sizeof sa, sd, FALSE};
    pipe_ = CreateNamedPipeW(name_.c_str(), PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED | FILE_FLAG_FIRST_PIPE_INSTANCE,
                             PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS, 1,
                             ASKPASS_WIRE_MAX + 64, ASKPASS_WIRE_MAX + 256, 0, &sa);
    LocalFree(sd);
    if (pipe_ == INVALID_HANDLE_VALUE)
        return false;
    InitializeCriticalSection(&lock_);
    lock_ready_ = true;
    stop_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    replied_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    thread_ = stop_ && replied_ ? CreateThread(nullptr, 0, ThreadMain, this, 0, nullptr) : nullptr;
    if (!thread_) {
        Stop();
        return false;
    }
    return true;
}

void TermAskpassServer::Stop()
{
    if (stop_)
        SetEvent(stop_);
    if (thread_) {
        WaitForSingleObject(thread_, INFINITE);
        CloseHandle(thread_);
        thread_ = nullptr;
    }
    if (pipe_ != INVALID_HANDLE_VALUE)
        CloseHandle(pipe_);
    pipe_ = INVALID_HANDLE_VALUE;
    if (stop_)
        CloseHandle(stop_);
    if (replied_)
        CloseHandle(replied_);
    stop_ = replied_ = nullptr;
    if (lock_ready_)
        DeleteCriticalSection(&lock_);
    lock_ready_ = false;
    number_ = 0;
    TermWipe(prompt_);
    TermWipe(answer_);
    TermWipe(token_);
    name_.clear();
}

bool TermAskpassServer::TakePrompt(WPARAM number, std::string *prompt)
{
    if (!lock_ready_)
        return false;
    EnterCriticalSection(&lock_);
    bool ok = number != 0 && number == number_;
    if (ok)
        *prompt = prompt_;
    LeaveCriticalSection(&lock_);
    return ok;
}

bool TermAskpassServer::Reply(WPARAM number, const std::string *answer)
{
    if (!lock_ready_)
        return false;
    EnterCriticalSection(&lock_);
    bool taken = number != 0 && number == number_ && !has_answer_;
    if (taken) {
        has_answer_ = answer != nullptr && answer->size() <= ASKPASS_WIRE_MAX;
        TermWipe(answer_);
        if (has_answer_)
            answer_ = *answer;
        number_ = 0;   // answered: a second Reply for this request is ignored
        SetEvent(replied_);
        // An answer too long for the wire was not sent: it counts as not taken.
        taken = has_answer_ || answer == nullptr;
    }
    LeaveCriticalSection(&lock_);
    return taken;
}

DWORD WINAPI TermAskpassServer::ThreadMain(void *self)
{
    static_cast<TermAskpassServer *>(self)->Run();
    return 0;
}

bool TermAskpassServer::ClientIsThisExe(HANDLE pipe) const
{
    ULONG pid = 0;
    return GetNamedPipeClientProcessId(pipe, &pid) && SameImage(pid);
}

bool TermAskpassServer::ReadRequest(HANDLE pipe, std::string *prompt)
{
    DWORD deadline = GetTickCount() + kRequestMs;
    char line[kMaxTokenLine];
    size_t len = 0;
    for (;;) {
        char c;
        if (!Transfer(pipe, false, &c, 1, stop_, deadline))
            return false;
        if (c == '\n')
            break;
        if (len == sizeof line)
            return false;
        line[len++] = c;
    }
    int match = askpass_wire_token_equal(token_.c_str(), line, len);
    SecureZeroMemory(line, sizeof line);
    if (!match)
        return false;
    unsigned char hdr[4];
    if (!Transfer(pipe, false, hdr, 4, stop_, deadline))
        return false;
    uint32_t n = askpass_wire_get_u32le(hdr);
    if (!askpass_wire_len_ok(n))
        return false;
    prompt->assign(n, '\0');
    return n == 0 || Transfer(pipe, false, prompt->data(), n, stop_, deadline);
}

void TermAskpassServer::Run()
{
    unsigned long next = 0;
    HANDLE connected = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!connected)
        return;
    while (WaitForSingleObject(stop_, 0) != WAIT_OBJECT_0) {
        OVERLAPPED ov = {};
        ov.hEvent = connected;
        ResetEvent(connected);
        if (!ConnectNamedPipe(pipe_, &ov)) {
            DWORD e = GetLastError();
            if (e == ERROR_IO_PENDING) {
                HANDLE wait[2] = {connected, stop_};
                if (WaitForMultipleObjects(2, wait, FALSE, INFINITE) != WAIT_OBJECT_0) {
                    DWORD ignored = 0;
                    CancelIoEx(pipe_, &ov);
                    GetOverlappedResult(pipe_, &ov, &ignored, TRUE);
                    break;
                }
            } else if (e != ERROR_PIPE_CONNECTED) {
                break;
            }
        }
        std::string prompt;
        bool answered = false;
        if (ClientIsThisExe(pipe_) && ReadRequest(pipe_, &prompt)) {
            EnterCriticalSection(&lock_);
            if (++next == 0)
                next = 1;
            number_ = next;
            prompt_ = prompt;
            has_answer_ = false;
            ResetEvent(replied_);
            LeaveCriticalSection(&lock_);
            PostMessageW(notify_, message_, static_cast<WPARAM>(next), 0);
            HANDLE wait[2] = {replied_, stop_};
            DWORD w = WaitForMultipleObjects(2, wait, FALSE, reply_ms_);
            unsigned char out[ASKPASS_WIRE_REPLY_HDR + ASKPASS_WIRE_MAX];
            DWORD n = 0;
            EnterCriticalSection(&lock_);
            // Nobody replied (Reply clears number_): from here on a late Reply is refused.
            bool expired = number_ != 0 && w != WAIT_OBJECT_0 + 1;
            number_ = 0;
            askpass_wire_reply_header(out, 0, 0);
            // A Reply that was taken is always sent, also when it raced with the timeout.
            if (has_answer_ && w != WAIT_OBJECT_0 + 1) {
                n = static_cast<DWORD>(answer_.size());
                std::memcpy(out + ASKPASS_WIRE_REPLY_HDR, answer_.data(), n);
                askpass_wire_reply_header(out, 1, n);
            }
            TermWipe(answer_);
            TermWipe(prompt_);
            has_answer_ = false;
            LeaveCriticalSection(&lock_);
            if (expired && expired_message_)
                PostMessageW(notify_, expired_message_, static_cast<WPARAM>(next), 0);
            answered = Transfer(pipe_, true, out, ASKPASS_WIRE_REPLY_HDR + n, stop_, GetTickCount() + kRequestMs);
            SecureZeroMemory(out, sizeof out);
        }
        if (answered)
            FlushFileBuffers(pipe_);   // the helper has read the reply before the pipe is cut
        DisconnectNamedPipe(pipe_);
    }
    CloseHandle(connected);
}

} // namespace tmt
