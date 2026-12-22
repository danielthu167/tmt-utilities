// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "TermSftpConn.h"

#include <memory>

#include "TermAskpass.h"

extern "C" {
#include "term_win_spawn.h"
}

namespace tmt {
namespace {

constexpr DWORD kPipeBuffer = 1 << 16;
constexpr size_t kMaxErrors = 4096;
constexpr size_t kMaxBuffered = 2 * (SFTP_MAX_PACKET + 4) + kPipeBuffer;

// A pipe whose parent end is overlapped and private to this user, and whose child end is a plain
// inheritable handle. to_child: the parent writes.
bool MakePipe(bool to_child, PSECURITY_DESCRIPTOR sd, HANDLE *parent, HANDLE *child)
{
    static LONG serial = 0;
    wchar_t name[96];
    swprintf(name, 96, L"\\\\.\\pipe\\tmt-term-sftp-%lu-%ld-%lu", GetCurrentProcessId(), InterlockedIncrement(&serial),
             GetTickCount());
    SECURITY_ATTRIBUTES own = {sizeof own, sd, FALSE}, inherit = {sizeof inherit, nullptr, TRUE};
    *parent = CreateNamedPipeW(name,
                               (to_child ? PIPE_ACCESS_OUTBOUND : PIPE_ACCESS_INBOUND) | FILE_FLAG_OVERLAPPED |
                                   FILE_FLAG_FIRST_PIPE_INSTANCE,
                               PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS, 1,
                               kPipeBuffer, kPipeBuffer, 0, &own);
    if (*parent == INVALID_HANDLE_VALUE)
        return false;
    *child = CreateFileW(name, to_child ? GENERIC_READ : GENERIC_WRITE, 0, &inherit, OPEN_EXISTING, 0, nullptr);
    if (*child == INVALID_HANDLE_VALUE) {
        CloseHandle(*parent);
        *parent = INVALID_HANDLE_VALUE;
        return false;
    }
    return true;
}

void CloseIf(HANDLE *h)
{
    if (*h && *h != INVALID_HANDLE_VALUE)
        CloseHandle(*h);
    *h = INVALID_HANDLE_VALUE;
}

} // namespace

DWORD TermSftpConn::Spawn(const TermWinSshArgv &command, const std::vector<std::string> &env, HANDLE stop)
{
    Close();
    stop_ = stop;
    out_.closed = err_.closed = false;
    errors_.clear();
    last_id_ = 0;
    std::vector<char *> envp;
    for (const std::string &e : env)
        envp.push_back(const_cast<char *>(e.c_str()));
    envp.push_back(nullptr);
    auto cmd = std::make_unique<TwCommand>();
    if (tw_build(cmd.get(), command.argv[0], command.argv, envp.data()) < 0)
        return ERROR_INVALID_PARAMETER;

    PSECURITY_DESCRIPTOR sd = TermCurrentUserOnlySd();
    HANDLE child[3] = {INVALID_HANDLE_VALUE, INVALID_HANDLE_VALUE, INVALID_HANDLE_VALUE};
    DWORD error = 0;
    if (!sd || !MakePipe(true, sd, &in_, &child[0]) || !MakePipe(false, sd, &out_.pipe, &child[1]) ||
        !MakePipe(false, sd, &err_.pipe, &child[2]))
        error = GetLastError() ? GetLastError() : ERROR_ACCESS_DENIED;
    if (sd)
        LocalFree(sd);

    // The child inherits exactly its three pipe ends, nothing else this process has open.
    SIZE_T size = 0;
    STARTUPINFOEXW si = {};
    std::vector<unsigned char> attrs;
    if (!error) {
        InitializeProcThreadAttributeList(nullptr, 1, 0, &size);
        attrs.resize(size);
        si.lpAttributeList = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(attrs.data());
        if (!InitializeProcThreadAttributeList(si.lpAttributeList, 1, 0, &size)) {
            error = GetLastError();
            si.lpAttributeList = nullptr;
        } else if (!UpdateProcThreadAttribute(si.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, child,
                                              sizeof child, nullptr, nullptr)) {
            error = GetLastError();
        }
    }
    PROCESS_INFORMATION pi = {};
    if (!error) {
        si.StartupInfo.cb = sizeof si;
        si.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
        si.StartupInfo.hStdInput = child[0];
        si.StartupInfo.hStdOutput = child[1];
        si.StartupInfo.hStdError = child[2];
        if (!CreateProcessW(nullptr, cmd->cmd, nullptr, nullptr, TRUE,
                            CREATE_NO_WINDOW | CREATE_SUSPENDED | CREATE_UNICODE_ENVIRONMENT | EXTENDED_STARTUPINFO_PRESENT,
                            cmd->has_env ? cmd->env : nullptr, nullptr, &si.StartupInfo, &pi))
            error = GetLastError();
    }
    tw_wipe(cmd.get());   // it held the askpass token
    if (si.lpAttributeList)
        DeleteProcThreadAttributeList(si.lpAttributeList);
    for (HANDLE &h : child)
        CloseIf(&h);
    if (error) {
        Close();
        return error;
    }
    // A job takes the whole child tree (a ProxyCommand's ssh too) when this end closes.
    job_ = CreateJobObjectW(nullptr, nullptr);
    if (job_) {
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION li = {};
        li.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        if (!SetInformationJobObject(job_, JobObjectExtendedLimitInformation, &li, sizeof li) ||
            !AssignProcessToJobObject(job_, pi.hProcess)) {
            CloseHandle(job_);
            job_ = nullptr;
        }
    }
    ResumeThread(pi.hThread);
    CloseHandle(pi.hThread);
    process_ = pi.hProcess;
    out_.ov.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    err_.ov.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    write_event_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    out_.buf.resize(kPipeBuffer);
    err_.buf.resize(1024);
    if (!out_.ov.hEvent || !err_.ov.hEvent || !write_event_) {
        Close();
        return ERROR_NOT_ENOUGH_MEMORY;
    }
    return 0;
}

void TermSftpConn::Close()
{
    if (job_)
        TerminateJobObject(job_, 1);
    else if (process_)
        TerminateProcess(process_, 1);
    for (Reader *r : {&out_, &err_}) {
        if (r->pending && r->pipe != INVALID_HANDLE_VALUE) {
            DWORD ignored = 0;
            CancelIoEx(r->pipe, &r->ov);
            GetOverlappedResult(r->pipe, &r->ov, &ignored, TRUE);
        }
        r->pending = false;
        r->closed = true;
        CloseIf(&r->pipe);
        if (r->ov.hEvent)
            CloseHandle(r->ov.hEvent);
        r->ov = {};
    }
    CloseIf(&in_);
    if (write_event_)
        CloseHandle(write_event_);
    if (job_)
        CloseHandle(job_);
    if (process_)
        CloseHandle(process_);
    write_event_ = job_ = process_ = nullptr;
    data_.clear();
    used_ = 0;
}

int TermSftpConn::ExitCode()
{
    DWORD code = 255;
    if (!process_ || WaitForSingleObject(process_, 2000) != WAIT_OBJECT_0 || !GetExitCodeProcess(process_, &code))
        return 255;
    return static_cast<int>(code);
}

bool TermSftpConn::StartRead(Reader *r)
{
    if (r->pending || r->closed)
        return !r->closed;
    ResetEvent(r->ov.hEvent);
    if (!ReadFile(r->pipe, r->buf.data(), static_cast<DWORD>(r->buf.size()), nullptr, &r->ov) &&
        GetLastError() != ERROR_IO_PENDING) {
        r->closed = true;
        return false;
    }
    r->pending = true;   // a read that finished at once still signals the event
    return true;
}

bool TermSftpConn::FinishRead(Reader *r, DWORD *n)
{
    r->pending = false;
    if (!GetOverlappedResult(r->pipe, &r->ov, n, FALSE) || *n == 0) {
        r->closed = true;
        return false;
    }
    return true;
}

bool TermSftpConn::Service(HANDLE until)
{
    for (;;) {
        if (out_.pipe == INVALID_HANDLE_VALUE)
            return false;
        bool out_ok = StartRead(&out_);
        bool err_ok = StartRead(&err_);
        HANDLE wait[4];
        DWORD count = 0, i_until = 99, i_out = 99, i_err = 99;
        wait[count++] = stop_;
        if (until) {
            i_until = count;
            wait[count++] = until;
        }
        if (out_ok) {
            i_out = count;
            wait[count++] = out_.ov.hEvent;
        }
        if (err_ok) {
            i_err = count;
            wait[count++] = err_.ov.hEvent;
        }
        if (!out_ok && !until)
            return false;
        DWORD w = WaitForMultipleObjects(count, wait, FALSE, INFINITE);
        if (w == WAIT_OBJECT_0 || w >= WAIT_OBJECT_0 + count)
            return false;
        DWORD which = w - WAIT_OBJECT_0, n = 0;
        if (which == i_until)
            return true;
        if (which == i_err) {
            if (FinishRead(&err_, &n) && errors_.size() < kMaxErrors)
                errors_.append(reinterpret_cast<char *>(err_.buf.data()), std::min<size_t>(n, kMaxErrors - errors_.size()));
            continue;
        }
        if (which == i_out) {
            if (!FinishRead(&out_, &n)) {
                if (!until)
                    return false;
                continue;
            }
            if (data_.size() + n > kMaxBuffered)
                return false;
            data_.insert(data_.end(), out_.buf.begin(), out_.buf.begin() + n);
            if (!until)
                return true;
        }
    }
}

bool TermSftpConn::Send(const unsigned char *data, size_t n)
{
    while (n > 0) {
        if (in_ == INVALID_HANDLE_VALUE)
            return false;
        OVERLAPPED ov = {};
        ov.hEvent = write_event_;
        ResetEvent(write_event_);
        DWORD chunk = static_cast<DWORD>(std::min<size_t>(n, kPipeBuffer)), put = 0;
        if (!WriteFile(in_, data, chunk, nullptr, &ov) && GetLastError() != ERROR_IO_PENDING)
            return false;
        // Replies keep being read while a large write waits, so neither side can stall the other.
        if (!Service(write_event_)) {
            CancelIoEx(in_, &ov);
            GetOverlappedResult(in_, &ov, &put, TRUE);
            return false;
        }
        if (!GetOverlappedResult(in_, &ov, &put, FALSE) || put == 0)
            return false;
        data += put;
        n -= put;
    }
    return true;
}

bool TermSftpConn::Next(SftpReply *reply)
{
    if (used_ > 0) {
        data_.erase(data_.begin(), data_.begin() + static_cast<std::ptrdiff_t>(used_));
        used_ = 0;
    }
    for (;;) {
        size_t len = 0;
        int framed = sftp_frame(data_.data(), data_.size(), &len);
        if (framed < 0)
            return false;
        if (framed == 1) {
            used_ = len;
            return sftp_parse(data_.data(), len, reply) == 0;
        }
        if (!Service(nullptr))
            return false;
    }
}

} // namespace tmt
