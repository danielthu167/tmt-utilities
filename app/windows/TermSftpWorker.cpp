// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "TermSftpWorker.h"

#include <bcrypt.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <cwchar>

#include "Strings.h"
#include "resource.h"

extern "C" {
#include "sftp_path.h"
#include "sftp_xfer.h"
}

namespace tmt {
namespace {

constexpr size_t kPacketRoom = 25 + SFTP_MAX_HANDLE + SFTP_XFER_CHUNK + 64;
constexpr size_t kMaxEntries = 200000;   // one listing, and one folder walk
constexpr int kMaxDepth = 64;
const wchar_t kTempFormat[] = L"\\.tmt-sftp-%02x%02x%02x%02x.part";
constexpr size_t kTempNameLen = 24;   // what kTempFormat prints, with its leading '\\'

std::wstring Upper(std::wstring s)
{
    if (!s.empty())
        CharUpperBuffW(s.data(), static_cast<DWORD>(s.size()));
    return s;
}

std::wstring StatusText(uint32_t code)
{
    switch (code) {
    case SFTP_FX_NO_SUCH_FILE:      return LoadStr(IDS_SFTP_ERR_NO_FILE);
    case SFTP_FX_PERMISSION_DENIED: return LoadStr(IDS_SFTP_ERR_DENIED);
    case SFTP_FX_NO_CONNECTION:
    case SFTP_FX_CONNECTION_LOST:   return LoadStr(IDS_SFTP_ERR_LOST);
    case SFTP_FX_OP_UNSUPPORTED:    return LoadStr(IDS_SFTP_ERR_UNSUPPORTED);
    default:                        return LoadStr(IDS_SFTP_ERR_FAILURE);
    }
}

std::wstring LocalText(DWORD error)
{
    return LoadStrWithArg(IDS_SFTP_ERR_LOCAL, std::to_string(error).c_str());
}

std::string Join(const std::string &dir, const std::string &name)
{
    char out[SFTP_MAX_PATH + 1];
    int n = sftp_path_join(dir.c_str(), reinterpret_cast<const unsigned char *>(name.data()), name.size(), out,
                           sizeof out);
    return n > 0 ? std::string(out, static_cast<size_t>(n)) : std::string();
}

// True when path is a real folder (never a link to one).
bool IsRealDir(const std::wstring &path)
{
    DWORD attrs = GetFileAttributesW(path.c_str());
    return attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY) &&
           !(attrs & FILE_ATTRIBUTE_REPARSE_POINT);
}

// Creates a folder, or accepts one that is already a real folder under that very name (a name
// that only reaches another folder through its 8.3 alias is Skip: nothing is merged into it).
enum class LocalDir { Ready, Skip, Failed };
LocalDir MakeLocalDir(const std::wstring &path)
{
    if (CreateDirectoryW(path.c_str(), nullptr))
        return LocalDir::Ready;
    if (GetLastError() != ERROR_ALREADY_EXISTS || !IsRealDir(path))
        return LocalDir::Failed;
    return TermSftpLocalNameIsExact(path) ? LocalDir::Ready : LocalDir::Skip;
}

bool FolderFits(const std::wstring &path)
{
    size_t slash = path.find_last_of(L'\\');
    return slash != std::wstring::npos && TermSftpLocalPathFits(slash, path.size() - slash - 1, true);
}

// ".tmt-sftp-XXXXXXXX.part" beside the remote path; empty when it cannot be built.
std::string RemoteTempName(const std::string &remote)
{
    char parent[SFTP_MAX_PATH + 1], name[40];
    unsigned char r[4];
    if (sftp_path_parent(remote.c_str(), parent, sizeof parent) < 0 ||
        BCryptGenRandom(nullptr, r, sizeof r, BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0)
        return std::string();
    snprintf(name, sizeof name, ".tmt-sftp-%02x%02x%02x%02x.part", r[0], r[1], r[2], r[3]);
    return Join(parent, name);
}

// A new empty file ".tmt-sftp-XXXXXXXX.part" in dir (never an existing one).
HANDLE CreateTemp(const std::wstring &dir, std::wstring *path)
{
    for (int tries = 0; tries < 8; tries++) {
        unsigned char r[4];
        if (BCryptGenRandom(nullptr, r, sizeof r, BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0)
            break;
        wchar_t name[40];
        swprintf(name, 40, kTempFormat, r[0], r[1], r[2], r[3]);
        *path = dir + name;
        HANDLE f = CreateFileW(path->c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (f != INVALID_HANDLE_VALUE || GetLastError() != ERROR_FILE_EXISTS)
            return f;
    }
    SetLastError(ERROR_FILE_EXISTS);
    return INVALID_HANDLE_VALUE;
}

bool WriteAt(HANDLE f, uint64_t offset, const unsigned char *data, size_t n)
{
    LARGE_INTEGER pos;
    pos.QuadPart = static_cast<LONGLONG>(offset);
    if (!SetFilePointerEx(f, pos, nullptr, FILE_BEGIN))
        return false;
    while (n > 0) {
        DWORD put = 0;
        if (!WriteFile(f, data, static_cast<DWORD>(n), &put, nullptr) || put == 0)
            return false;
        data += put;
        n -= put;
    }
    return true;
}

// Reads up to n bytes at offset; -1 on error, fewer than n only at the end of the file.
long ReadAt(HANDLE f, uint64_t offset, unsigned char *data, uint32_t n)
{
    LARGE_INTEGER pos;
    pos.QuadPart = static_cast<LONGLONG>(offset);
    if (!SetFilePointerEx(f, pos, nullptr, FILE_BEGIN))
        return -1;
    uint32_t total = 0;
    while (total < n) {
        DWORD got = 0;
        if (!ReadFile(f, data + total, n - total, &got, nullptr))
            return -1;
        if (got == 0)
            break;
        total += got;
    }
    return static_cast<long>(total);
}

} // namespace

bool TermSftpLocalPathFits(size_t dir_len, size_t leaf_len, bool folder)
{
    size_t full = dir_len + 1 + leaf_len;
    if (leaf_len == 0)
        return false;
    if (folder)
        return full < MAX_PATH - 12;   // CreateDirectoryW keeps room for an 8.3 name inside
    return full < MAX_PATH && dir_len + kTempNameLen < MAX_PATH;
}

bool TermSftpLocalNameIsExact(const std::wstring &path)
{
    std::wstring leaf = path.substr(path.find_last_of(L'\\') + 1);
    WIN32_FIND_DATAW fd;
    HANDLE find = FindFirstFileW(path.c_str(), &fd);
    if (find == INVALID_HANDLE_VALUE)
        return false;
    FindClose(find);
    return CompareStringOrdinal(leaf.c_str(), static_cast<int>(leaf.size()), fd.cFileName, -1, TRUE) == CSTR_EQUAL;
}

bool TermSftpToWide(const std::string &utf8, std::wstring *out)
{
    out->clear();
    if (utf8.empty())
        return true;
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
    if (n <= 0)
        return false;
    out->resize(static_cast<size_t>(n));
    return MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8.data(), static_cast<int>(utf8.size()), out->data(),
                               n) == n;
}

bool TermSftpToUtf8(const std::wstring &wide, std::string *out)
{
    out->clear();
    if (wide.empty())
        return true;
    int n = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, wide.data(), static_cast<int>(wide.size()), nullptr, 0,
                                nullptr, nullptr);
    if (n <= 0)
        return false;
    out->resize(static_cast<size_t>(n));
    return WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, wide.data(), static_cast<int>(wide.size()), out->data(),
                               n, nullptr, nullptr) == n;
}

struct TermSftpWorker::Job {
    uint64_t bytes_done = 0, bytes_total = 0;
    int files_done = 0, files_total = 0, skipped = 0;
    bool failed = false, cancelled = false;
    bool partial = false;               // an unfinished upload stays on the server
    std::wstring error;
    int replace_all = -1;               // -1 = not asked yet, 0 = skip, 1 = replace
    std::set<std::wstring> written;     // local paths this transfer wrote, upper-cased
    DWORD last_tick = 0;

    bool Fail(const std::wstring &why)
    {
        if (!failed && !cancelled) {
            failed = true;
            error = why;
        }
        return false;
    }
};

DWORD TermSftpWorker::Start(const TermWinSshArgv &command, const std::vector<std::string> &env, HWND window,
                            UINT event_message, UINT ask_message)
{
    window_ = window;
    event_message_ = event_message;
    ask_message_ = ask_message;
    stop_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    wake_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    answered_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (!stop_ || !wake_ || !answered_)
        return ERROR_NOT_ENOUGH_MEMORY;
    InitializeCriticalSection(&lock_);
    lock_ready_ = true;
    packet_.resize(kPacketRoom);
    DWORD error = conn_.Spawn(command, env, stop_);
    if (error)
        return error;
    thread_ = CreateThread(nullptr, 0, ThreadMain, this, 0, nullptr);
    return thread_ ? 0 : GetLastError();
}

void TermSftpWorker::Stop()
{
    if (stop_)
        SetEvent(stop_);
    if (thread_) {
        WaitForSingleObject(thread_, INFINITE);   // every wait of the worker ends on stop_
        CloseHandle(thread_);
        thread_ = nullptr;
    }
    conn_.Close();
    if (stop_)
        CloseHandle(stop_);
    if (wake_)
        CloseHandle(wake_);
    if (answered_)
        CloseHandle(answered_);
    stop_ = wake_ = answered_ = nullptr;
    if (lock_ready_)
        DeleteCriticalSection(&lock_);
    lock_ready_ = false;
    queue_.clear();
}

void TermSftpWorker::Push(Command &&command)
{
    if (!lock_ready_)
        return;
    EnterCriticalSection(&lock_);
    queue_.push_back(std::move(command));
    LeaveCriticalSection(&lock_);
    SetEvent(wake_);
}

void TermSftpWorker::List(const std::string &remote_dir)
{
    Command c;
    c.type = Command::ListDir;
    c.remote_dir = remote_dir;
    Push(std::move(c));
}

void TermSftpWorker::Download(const std::string &remote_dir, std::vector<TermSftpEntry> entries,
                              const std::wstring &local_dir)
{
    Command c;
    c.type = Command::Down;
    c.serial = ++issued_ ? issued_ : ++issued_;
    c.remote_dir = remote_dir;
    c.local_dir = local_dir;
    c.remote = std::move(entries);
    Push(std::move(c));
}

void TermSftpWorker::Upload(const std::wstring &local_dir, std::vector<TermLocalEntry> entries,
                            const std::string &remote_dir)
{
    Command c;
    c.type = Command::Up;
    c.serial = ++issued_ ? issued_ : ++issued_;
    c.remote_dir = remote_dir;
    c.local_dir = local_dir;
    c.local = std::move(entries);
    Push(std::move(c));
}

void TermSftpWorker::CancelTransfer()
{
    InterlockedExchange(&cancel_for_, issued_);   // the transfer queued last, and no other command
}

std::wstring TermSftpWorker::Question()
{
    std::wstring name;
    if (lock_ready_) {
        EnterCriticalSection(&lock_);
        name = question_;
        LeaveCriticalSection(&lock_);
    }
    return name;
}

void TermSftpWorker::Answer(TermSftpAnswer answer)
{
    if (!lock_ready_)
        return;
    EnterCriticalSection(&lock_);
    answer_ = answer;
    LeaveCriticalSection(&lock_);
    SetEvent(answered_);
}

TermSftpProgress TermSftpWorker::Progress()
{
    TermSftpProgress p;
    if (lock_ready_) {
        EnterCriticalSection(&lock_);
        p = progress_;
        LeaveCriticalSection(&lock_);
    }
    return p;
}

void TermSftpWorker::SetProgress(const Job &job, const std::wstring &current)
{
    EnterCriticalSection(&lock_);
    progress_.active = true;
    progress_.bytes_done = job.bytes_done;
    progress_.bytes_total = job.bytes_total;
    progress_.files_done = job.files_done;
    progress_.files_total = job.files_total;
    if (!current.empty())
        progress_.current = current;
    LeaveCriticalSection(&lock_);
}

void TermSftpWorker::Post(TermSftpEvent *event)
{
    if (!PostMessageW(window_, event_message_, 0, reinterpret_cast<LPARAM>(event)))
        delete event;
}

DWORD WINAPI TermSftpWorker::ThreadMain(void *self)
{
    static_cast<TermSftpWorker *>(self)->Run();
    return 0;
}

bool TermSftpWorker::Call(const SftpBuf &request, uint32_t id, SftpReply *reply)
{
    if (request.len == 0 || !conn_.Send(request.p, request.len))
        return false;
    // One request at a time outside a transfer: the next packet is its reply.
    return conn_.Next(reply) && reply->id == id;
}

bool TermSftpWorker::Status(const SftpBuf &request, uint32_t id, uint32_t *code)
{
    SftpReply r;
    if (!Call(request, id, &r) || r.type != SFTP_FXP_STATUS)
        return false;
    *code = r.status;
    return true;
}

bool TermSftpWorker::Handshake(std::string *home)
{
    SftpBuf b;
    SftpReply r;
    sftp_buf_init(&b, packet_.data(), packet_.size());
    // ssh answers only after it has authenticated: this wait is as long as the user's prompts.
    if (!sftp_enc_init(&b) || !conn_.Send(b.p, b.len) || !conn_.Next(&r) || r.type != SFTP_FXP_VERSION)
        return false;
    posix_rename_ = sftp_version_has_extension(conn_.packet(), conn_.packet_size(), SFTP_EXT_POSIX_RENAME) != 0;
    uint32_t id = conn_.NewId();
    sftp_buf_init(&b, packet_.data(), packet_.size());
    if (!sftp_enc_path(&b, SFTP_FXP_REALPATH, id, ".") || !Call(b, id, &r))
        return false;
    *home = "/";
    if (r.type == SFTP_FXP_NAME) {
        SftpNameIter it;
        SftpName name;
        sftp_name_begin(&it, &r);
        if (sftp_name_next(&it, &name) && name.name_len > 0 && name.name_len <= SFTP_MAX_PATH && name.name[0] == '/' &&
            !std::memchr(name.name, 0, name.name_len))
            home->assign(reinterpret_cast<const char *>(name.name), name.name_len);
    }
    return true;
}

bool TermSftpWorker::CloseHandleRemote(const std::string &handle)
{
    SftpBuf b;
    uint32_t id = conn_.NewId(), code = 0;
    sftp_buf_init(&b, packet_.data(), packet_.size());
    return sftp_enc_handle(&b, SFTP_FXP_CLOSE, id, reinterpret_cast<const unsigned char *>(handle.data()),
                           handle.size()) &&
           Status(b, id, &code) && code == SFTP_FX_OK;
}

// 1 = the server said OK, 0 = it refused (*code), -1 = no usable reply: the link is gone or the
// stream is out of step.
int TermSftpWorker::Ask(const SftpBuf &request, uint32_t id, uint32_t *code)
{
    *code = SFTP_FX_FAILURE;
    if (!Status(request, id, code))
        return -1;
    return *code == SFTP_FX_OK ? 1 : 0;
}

int TermSftpWorker::RemoveRemote(const std::string &path, uint32_t *code)
{
    SftpBuf b;
    uint32_t id = conn_.NewId();
    sftp_buf_init(&b, packet_.data(), packet_.size());
    return sftp_enc_remove(&b, id, path.c_str()) ? Ask(b, id, code) : -1;
}

// Gives the finished temporary file its final name. With posix-rename the server swaps it in in
// one step; plain SFTP v3 RENAME fails on an existing target, so that one is removed first.
int TermSftpWorker::MoveRemote(const std::string &from, const std::string &to, bool replace, uint32_t *code,
                               bool *old_removed)
{
    SftpBuf b;
    *old_removed = false;
    if (!posix_rename_ && replace) {
        int removed = RemoveRemote(to, code);
        if (removed <= 0)
            return removed;
        *old_removed = true;
    }
    uint32_t id = conn_.NewId();
    sftp_buf_init(&b, packet_.data(), packet_.size());
    return sftp_enc_rename(&b, id, from.c_str(), to.c_str(), posix_rename_ ? 1 : 0) ? Ask(b, id, code) : -1;
}

// A folder that could not be read inside a transfer: cancelled is told apart from a lost link.
bool TermSftpWorker::FailListing(Job &job, Listing result, uint32_t status)
{
    if (result == Listing::Cancelled || Cancelled()) {
        job.cancelled = true;
        return false;
    }
    return job.Fail(result == Listing::Lost ? LoadStr(IDS_SFTP_ERR_LOST) : StatusText(status));
}

// Refused: *status is the server's answer. Lost: the connection or the protocol failed.
// Cancelled: the running transfer was cancelled while the folder was read (the handle is closed,
// the session stays usable).
TermSftpWorker::Listing TermSftpWorker::ListDir(const std::string &dir, std::vector<TermSftpEntry> *out,
                                                uint32_t *status)
{
    SftpBuf b;
    SftpReply r;
    *status = SFTP_FX_FAILURE;
    out->clear();
    uint32_t id = conn_.NewId();
    sftp_buf_init(&b, packet_.data(), packet_.size());
    if (!sftp_enc_path(&b, SFTP_FXP_OPENDIR, id, dir.c_str()) || !Call(b, id, &r))
        return Listing::Lost;
    if (r.type == SFTP_FXP_STATUS) {
        *status = r.status == SFTP_FX_OK ? static_cast<uint32_t>(SFTP_FX_FAILURE) : r.status;
        return Listing::Refused;
    }
    if (r.type != SFTP_FXP_HANDLE)
        return Listing::Lost;
    std::string handle(reinterpret_cast<const char *>(r.handle), r.handle_len);
    Listing result = Listing::Refused;
    for (;;) {
        id = conn_.NewId();
        sftp_buf_init(&b, packet_.data(), packet_.size());
        if (!sftp_enc_handle(&b, SFTP_FXP_READDIR, id, reinterpret_cast<const unsigned char *>(handle.data()),
                             handle.size()) ||
            !Call(b, id, &r))
            return Listing::Lost;
        if (r.type == SFTP_FXP_STATUS) {
            if (r.status == SFTP_FX_EOF)
                result = Listing::Ok;
            else
                *status = r.status == SFTP_FX_OK ? static_cast<uint32_t>(SFTP_FX_FAILURE) : r.status;
            break;
        }
        if (r.type != SFTP_FXP_NAME)
            return Listing::Lost;
        SftpNameIter it;
        SftpName name;
        sftp_name_begin(&it, &r);
        while (sftp_name_next(&it, &name)) {
            // "." and "..", and anything that cannot be one path component, never become a row.
            if (!sftp_name_safe(name.name, name.name_len))
                continue;
            if (out->size() >= kMaxEntries)
                return Listing::Lost;
            TermSftpEntry e;
            e.name.assign(reinterpret_cast<const char *>(name.name), name.name_len);
            e.kind = sftp_attrs_kind(&name.attrs);
            e.has_size = (name.attrs.flags & SFTP_ATTR_SIZE) != 0;
            e.size = e.has_size ? name.attrs.size : 0;
            e.mtime = (name.attrs.flags & SFTP_ATTR_ACMODTIME) ? name.attrs.mtime : 0;
            out->push_back(std::move(e));
        }
        if (Cancelled()) {
            result = Listing::Cancelled;
            break;
        }
    }
    if (!CloseHandleRemote(handle) && result != Listing::Refused)
        return Listing::Lost;
    return result;
}

bool TermSftpWorker::AskReplace(Job &job, const std::wstring &name, bool *replace)
{
    if (job.replace_all < 0) {
        EnterCriticalSection(&lock_);
        question_ = name;
        answer_ = TermSftpAnswer::Cancel;
        LeaveCriticalSection(&lock_);
        ResetEvent(answered_);
        HANDLE wait[2] = {stop_, answered_};
        bool asked = PostMessageW(window_, ask_message_, 0, 0) &&
                     WaitForMultipleObjects(2, wait, FALSE, INFINITE) == WAIT_OBJECT_0 + 1;
        EnterCriticalSection(&lock_);
        TermSftpAnswer answer = asked ? answer_ : TermSftpAnswer::Cancel;
        LeaveCriticalSection(&lock_);
        if (answer == TermSftpAnswer::Cancel) {
            job.cancelled = true;
            return false;
        }
        job.replace_all = answer == TermSftpAnswer::Replace ? 1 : 0;   // kept for this transfer
    }
    *replace = job.replace_all == 1;
    return true;
}

bool TermSftpWorker::DownloadFile(Job &job, const std::string &remote, const std::wstring &local)
{
    size_t slash = local.find_last_of(L'\\');
    std::wstring dir = local.substr(0, slash), leaf = local.substr(slash + 1), key = Upper(local);
    if (slash == std::wstring::npos || !TermSftpLocalPathFits(dir.size(), leaf.size(), false) ||
        job.written.count(key)) {
        // Too long for Windows (the file or the temporary name it is written under), or the same
        // name (ignoring case) was just written.
        job.skipped++;
        return true;
    }
    bool replace = false;
    DWORD attrs = GetFileAttributesW(local.c_str());
    if (attrs != INVALID_FILE_ATTRIBUTES) {
        if (attrs & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT))
            return job.Fail(LoadStr(IDS_SFTP_ERR_EXISTS));
        if (!TermSftpLocalNameIsExact(local)) {
            job.skipped++;   // the name only reaches another file through its 8.3 alias
            return true;
        }
        if (!AskReplace(job, leaf, &replace))
            return false;
        if (!replace) {
            job.skipped++;
            return true;
        }
    }
    SetProgress(job, leaf);
    std::wstring temp;
    HANDLE file = CreateTemp(dir, &temp);   // first: nothing is opened on the server if this fails
    if (file == INVALID_HANDLE_VALUE)
        return job.Fail(LocalText(GetLastError()));

    SftpBuf b;
    SftpReply r;
    std::string handle;
    bool ok = false, lost = true;
    uint64_t base = job.bytes_done;
    do {
        uint32_t id = conn_.NewId();
        sftp_buf_init(&b, packet_.data(), packet_.size());
        if (!sftp_enc_open(&b, id, remote.c_str(), SFTP_FXF_READ, nullptr) || !Call(b, id, &r))
            break;
        if (r.type != SFTP_FXP_HANDLE) {
            lost = false;
            job.Fail(StatusText(r.type == SFTP_FXP_STATUS ? r.status : static_cast<uint32_t>(SFTP_FX_FAILURE)));
            break;
        }
        handle.assign(reinterpret_cast<const char *>(r.handle), r.handle_len);
        const unsigned char *h = reinterpret_cast<const unsigned char *>(handle.data());
        // The size of the open file, never the listing's: read that many bytes, or to EOF.
        id = conn_.NewId();
        sftp_buf_init(&b, packet_.data(), packet_.size());
        if (!sftp_enc_handle(&b, SFTP_FXP_FSTAT, id, h, handle.size()) || !Call(b, id, &r))
            break;
        bool sized = r.type == SFTP_FXP_ATTRS && (r.attrs.flags & SFTP_ATTR_SIZE);
        SftpXfer x;
        sftp_xfer_init(&x, 0, sized ? r.attrs.size : SFTP_XFER_SIZE_UNKNOWN, SFTP_XFER_CHUNK, SFTP_XFER_DEPTH);
        DWORD write_error = 0;
        bool stream_ok = true;
        while (!sftp_xfer_finished(&x)) {
            uint64_t offset = 0;
            uint32_t len = 0;
            sftp_buf_init(&b, packet_.data(), packet_.size());
            while (sftp_xfer_next(&x, &offset, &len)) {
                id = conn_.NewId();
                if (!sftp_enc_read(&b, id, h, handle.size(), offset, len))
                    break;
                sftp_xfer_sent(&x, id, offset, len);
            }
            if (b.len > 0 && !conn_.Send(b.p, b.len)) {
                stream_ok = false;
                break;
            }
            if (sftp_xfer_finished(&x))
                break;
            if (!conn_.Next(&r) || !sftp_xfer_owns(&x, r.id)) {
                stream_ok = false;
                break;
            }
            if (r.type == SFTP_FXP_DATA) {
                size_t write_len = 0;
                if (sftp_xfer_data(&x, r.id, r.data_len, &offset, &write_len) &&
                    !WriteAt(file, offset, r.data, write_len)) {
                    write_error = GetLastError() ? GetLastError() : ERROR_WRITE_FAULT;
                    sftp_xfer_cancel(&x);
                }
            } else if (r.type == SFTP_FXP_STATUS) {
                sftp_xfer_status(&x, r.id, r.status);
            } else {
                stream_ok = false;
                break;
            }
            if (Cancelled() && !x.cancelled) {
                job.cancelled = true;
                sftp_xfer_cancel(&x);
            }
            job.bytes_done = base + x.done;
            DWORD now = GetTickCount();
            if (now - job.last_tick >= 100) {
                job.last_tick = now;
                SetProgress(job, std::wstring());
            }
        }
        if (!stream_ok)
            break;
        lost = false;
        if (write_error)
            job.Fail(LocalText(write_error));
        else if (x.error)
            job.Fail(x.error == SFTP_XFER_EPROTO ? LoadStr(IDS_SFTP_ERR_PROTOCOL)
                                                 : StatusText(static_cast<uint32_t>(x.error)));
        ok = sftp_xfer_ok(&x) != 0;
        if (!CloseHandleRemote(handle) && ok) {
            ok = false;
            job.Fail(LoadStr(IDS_SFTP_ERR_FAILURE));
        }
        handle.clear();
    } while (false);

    if (ok && !FlushFileBuffers(file)) {
        ok = false;
        job.Fail(LocalText(GetLastError()));
    }
    CloseHandle(file);
    // Without "replace" the rename never takes the place of a file that appeared meanwhile.
    if (ok && !MoveFileExW(temp.c_str(), local.c_str(), replace ? MOVEFILE_REPLACE_EXISTING : 0)) {
        DWORD e = GetLastError();
        ok = false;
        job.Fail(e == ERROR_ALREADY_EXISTS || e == ERROR_FILE_EXISTS ? LoadStr(IDS_SFTP_ERR_EXISTS) : LocalText(e));
    }
    if (!ok)
        DeleteFileW(temp.c_str());
    if (lost)
        return job.Fail(LoadStr(IDS_SFTP_ERR_LOST));
    if (!ok)
        return false;
    job.written.insert(key);
    job.files_done++;
    SetProgress(job, std::wstring());
    return true;
}

bool TermSftpWorker::DownloadFolder(Job &job, const std::string &remote, const std::wstring &local)
{
    struct Dir { std::string remote; std::wstring local; int depth; };
    struct File { std::string remote; std::wstring local; uint64_t size; };
    LocalDir made = FolderFits(local) ? MakeLocalDir(local) : LocalDir::Skip;
    if (made == LocalDir::Skip) {
        job.skipped++;
        return true;
    }
    if (made == LocalDir::Failed)
        return job.Fail(LoadStr(IDS_SFTP_ERR_EXISTS));
    std::deque<Dir> pending;
    std::vector<File> files;
    std::set<std::wstring> seen;   // names of this walk, upper-cased: Windows would merge them
    pending.push_back({remote, local, 0});
    size_t walked = 0;
    while (!pending.empty()) {
        Dir dir = pending.front();
        pending.pop_front();
        std::vector<TermSftpEntry> entries;
        uint32_t status = 0;
        Listing listed = ListDir(dir.remote, &entries, &status);
        if (listed != Listing::Ok || Cancelled())
            return FailListing(job, listed, status);
        walked += entries.size();
        if (walked > kMaxEntries)
            return job.Fail(LoadStr(IDS_SFTP_ERR_TOO_MANY));
        for (const TermSftpEntry &e : entries) {
            std::wstring name;
            std::string r = Join(dir.remote, e.name);
            // Links and special files are never followed or copied; a name Windows cannot hold
            // as it is is never renamed.
            if (r.empty() || (e.kind != SFTP_KIND_FILE && e.kind != SFTP_KIND_DIR) ||
                !term_win_name_safe(reinterpret_cast<const unsigned char *>(e.name.data()), e.name.size()) ||
                !TermSftpToWide(e.name, &name)) {
                job.skipped++;
                continue;
            }
            std::wstring l = dir.local + L"\\" + name;
            // A path Windows cannot take is that one item skipped, never the whole transfer.
            if (!TermSftpLocalPathFits(dir.local.size(), name.size(), e.kind == SFTP_KIND_DIR) ||
                !seen.insert(Upper(l)).second) {
                job.skipped++;
                continue;
            }
            if (e.kind == SFTP_KIND_DIR) {
                if (dir.depth + 1 > kMaxDepth) {
                    job.skipped++;
                    continue;
                }
                LocalDir sub = MakeLocalDir(l);
                if (sub == LocalDir::Skip) {
                    job.skipped++;
                    continue;
                }
                if (sub == LocalDir::Failed)
                    return job.Fail(LoadStr(IDS_SFTP_ERR_EXISTS));
                pending.push_back({r, l, dir.depth + 1});
            } else {
                files.push_back({r, l, e.size});
            }
        }
    }
    job.files_total += static_cast<int>(files.size());
    for (const File &f : files)
        job.bytes_total += f.size;
    for (const File &f : files)
        if (!DownloadFile(job, f.remote, f.local))
            return false;
    return true;
}

void TermSftpWorker::RunDownload(Command &c)
{
    Job job;
    for (const TermSftpEntry &e : c.remote)
        if (e.kind == SFTP_KIND_FILE) {
            job.files_total++;
            job.bytes_total += e.size;
        }
    SetProgress(job, std::wstring());
    std::set<std::wstring> seen;
    for (const TermSftpEntry &e : c.remote) {
        std::wstring name;
        std::string remote = Join(c.remote_dir, e.name);
        if (remote.empty() || (e.kind != SFTP_KIND_FILE && e.kind != SFTP_KIND_DIR) ||
            !term_win_name_safe(reinterpret_cast<const unsigned char *>(e.name.data()), e.name.size()) ||
            !TermSftpToWide(e.name, &name) || !seen.insert(Upper(name)).second) {
            job.skipped++;
            if (e.kind == SFTP_KIND_FILE)
                job.files_total--;
            continue;
        }
        std::wstring local = c.local_dir + L"\\" + name;
        bool ok = e.kind == SFTP_KIND_DIR ? DownloadFolder(job, remote, local) : DownloadFile(job, remote, local);
        if (!ok)
            break;
    }
    Finish(job);
}

bool TermSftpWorker::UploadFile(Job &job, const std::wstring &local, const std::string &remote)
{
    std::wstring leaf = local.substr(local.find_last_of(L'\\') + 1);
    // The file itself, never what a link points to.
    HANDLE file = CreateFileW(local.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                              FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        return job.Fail(LocalText(GetLastError()));
    BY_HANDLE_FILE_INFORMATION info = {};
    if (!GetFileInformationByHandle(file, &info) ||
        (info.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT))) {
        CloseHandle(file);
        job.skipped++;
        return true;
    }
    uint64_t size = (static_cast<uint64_t>(info.nFileSizeHigh) << 32) | info.nFileSizeLow;
    SetProgress(job, leaf);

    SftpBuf b;
    SftpReply r;
    bool ok = false, lost = true, skipped = false;
    bool exists = false;      // a file with this name is on the server and will be replaced
    bool in_place = false;    // written under its own name (TRUNC), not through a temporary name
    bool opened = false;      // `target` was created or cut on the server
    bool keep_temp = false;   // the temporary file is all that is left of the file
    std::string target;       // the name being written
    uint32_t mode = 0644;
    uint64_t base = job.bytes_done;
    std::vector<unsigned char> chunk(SFTP_XFER_CHUNK);
    do {
        // Something with this name on the server: ask before it is replaced.
        uint32_t id = conn_.NewId();
        sftp_buf_init(&b, packet_.data(), packet_.size());
        if (!sftp_enc_path(&b, SFTP_FXP_LSTAT, id, remote.c_str()) || !Call(b, id, &r))
            break;
        if (r.type == SFTP_FXP_ATTRS) {
            lost = false;
            SftpKind kind = sftp_attrs_kind(&r.attrs);
            if (kind == SFTP_KIND_DIR) {
                job.Fail(LoadStr(IDS_SFTP_ERR_EXISTS));
                break;
            }
            bool replace = false;
            if (!AskReplace(job, leaf, &replace))
                break;
            if (!replace) {
                skipped = true;
                break;
            }
            exists = true;
            if (kind == SFTP_KIND_FILE)
                mode = r.attrs.permissions & 0777;   // the new file keeps the old one's permissions
            else
                in_place = true;   // a link or a special file is written through, never replaced
            lost = true;
        }
        // The data goes to a temporary name beside the target, which takes its place only when
        // all of it arrived: a cancel or a dropped link leaves the old file as it was.
        std::string handle;
        SftpAttrs attrs = {};
        attrs.flags = SFTP_ATTR_PERMISSIONS;
        attrs.permissions = mode;
        if (!in_place) {
            target = RemoteTempName(remote);
            id = conn_.NewId();
            sftp_buf_init(&b, packet_.data(), packet_.size());
            if (target.empty()) {
                in_place = true;
            } else if (!sftp_enc_open(&b, id, target.c_str(), SFTP_FXF_WRITE | SFTP_FXF_CREAT | SFTP_FXF_EXCL,
                                      &attrs) ||
                       !Call(b, id, &r)) {
                break;
            } else if (r.type == SFTP_FXP_HANDLE) {
                handle.assign(reinterpret_cast<const char *>(r.handle), r.handle_len);
            } else if (exists && r.type == SFTP_FXP_STATUS && r.status == SFTP_FX_PERMISSION_DENIED) {
                in_place = true;   // the folder takes no new file; the file itself may still be writable
            } else {
                lost = false;
                job.Fail(StatusText(r.type == SFTP_FXP_STATUS ? r.status : static_cast<uint32_t>(SFTP_FX_FAILURE)));
                break;
            }
        }
        if (in_place) {
            target = remote;
            attrs.permissions = 0644;
            id = conn_.NewId();
            sftp_buf_init(&b, packet_.data(), packet_.size());
            if (!sftp_enc_open(&b, id, remote.c_str(), SFTP_FXF_WRITE | SFTP_FXF_CREAT | SFTP_FXF_TRUNC, &attrs) ||
                !Call(b, id, &r))
                break;
            if (r.type != SFTP_FXP_HANDLE) {
                lost = false;
                job.Fail(StatusText(r.type == SFTP_FXP_STATUS ? r.status : static_cast<uint32_t>(SFTP_FX_FAILURE)));
                break;
            }
            handle.assign(reinterpret_cast<const char *>(r.handle), r.handle_len);
        }
        opened = true;
        const unsigned char *h = reinterpret_cast<const unsigned char *>(handle.data());
        SftpXfer x;
        sftp_xfer_init(&x, 1, size, SFTP_XFER_CHUNK, SFTP_XFER_DEPTH);
        DWORD read_error = 0;
        bool stream_ok = true;
        while (stream_ok && !sftp_xfer_finished(&x)) {
            uint64_t offset = 0;
            uint32_t len = 0;
            while (stream_ok && sftp_xfer_next(&x, &offset, &len)) {
                long n = ReadAt(file, offset, chunk.data(), std::min<uint32_t>(len, SFTP_XFER_CHUNK));
                if (n < 0) {
                    read_error = GetLastError() ? GetLastError() : ERROR_READ_FAULT;
                    sftp_xfer_cancel(&x);
                    break;
                }
                if (n == 0) {
                    sftp_xfer_end_at(&x, offset);   // the file got shorter
                    continue;
                }
                id = conn_.NewId();
                sftp_buf_init(&b, packet_.data(), packet_.size());
                if (!sftp_enc_write(&b, id, h, handle.size(), offset, chunk.data(), static_cast<uint32_t>(n)) ||
                    !conn_.Send(b.p, b.len)) {
                    stream_ok = false;
                    break;
                }
                sftp_xfer_sent(&x, id, offset, static_cast<uint32_t>(n));
            }
            if (!stream_ok || sftp_xfer_finished(&x))
                break;
            if (!conn_.Next(&r) || !sftp_xfer_owns(&x, r.id) || r.type != SFTP_FXP_STATUS) {
                stream_ok = false;
                break;
            }
            sftp_xfer_status(&x, r.id, r.status);
            if (Cancelled() && !x.cancelled) {
                job.cancelled = true;
                sftp_xfer_cancel(&x);
            }
            job.bytes_done = base + x.done;
            DWORD now = GetTickCount();
            if (now - job.last_tick >= 100) {
                job.last_tick = now;
                SetProgress(job, std::wstring());
            }
        }
        if (!stream_ok)
            break;
        lost = false;
        if (read_error)
            job.Fail(LocalText(read_error));
        else if (x.error)
            job.Fail(x.error == SFTP_XFER_EPROTO ? LoadStr(IDS_SFTP_ERR_PROTOCOL)
                                                 : StatusText(static_cast<uint32_t>(x.error)));
        ok = sftp_xfer_ok(&x) != 0;
        if (!CloseHandleRemote(handle) && ok) {
            ok = false;
            job.Fail(LoadStr(IDS_SFTP_ERR_FAILURE));
        }
        if (ok && Cancelled()) {
            ok = false;   // cancelled before the old file was touched: it stays
            job.cancelled = true;
        }
        if (ok && !in_place) {
            uint32_t code = 0;
            int moved = MoveRemote(target, remote, exists, &code, &keep_temp);
            if (moved < 0) {
                ok = false;
                lost = true;
                break;
            }
            if (moved == 0) {
                ok = false;
                job.Fail(StatusText(code));
            }
        }
    } while (false);
    CloseHandle(file);
    if (opened && !ok) {
        // What is left on the server: nothing when the temporary file could be removed; otherwise
        // an unfinished file the user is told about (under the temporary name the old file is
        // still whole — except when it was already removed for a rename that then failed).
        uint32_t code = 0;
        if (in_place || keep_temp || lost || RemoveRemote(target, &code) != 1)
            job.partial = true;
    }
    if (skipped) {
        job.skipped++;
        return true;
    }
    if (job.cancelled)
        return false;
    if (lost && !job.failed)
        return job.Fail(LoadStr(IDS_SFTP_ERR_LOST));
    if (!ok)
        return false;
    job.files_done++;
    SetProgress(job, std::wstring());
    return true;
}

bool TermSftpWorker::UploadFolder(Job &job, const std::wstring &local, const std::string &remote)
{
    struct Dir { std::wstring local; std::string remote; int depth; };
    struct File { std::wstring local; std::string remote; uint64_t size; };
    std::deque<Dir> pending;
    std::vector<File> files;
    pending.push_back({local, remote, 0});
    size_t walked = 0;
    while (!pending.empty()) {
        Dir dir = pending.front();
        pending.pop_front();
        // MKDIR, parents first. A refusal on an existing folder merges into it; anything else
        // with that name fails the transfer.
        SftpBuf b;
        SftpReply r;
        SftpAttrs attrs = {};
        attrs.flags = SFTP_ATTR_PERMISSIONS;
        attrs.permissions = 0755;
        uint32_t id = conn_.NewId(), code = 0;
        sftp_buf_init(&b, packet_.data(), packet_.size());
        if (!sftp_enc_mkdir(&b, id, dir.remote.c_str(), &attrs) || !Status(b, id, &code))
            return job.Fail(LoadStr(IDS_SFTP_ERR_LOST));
        if (code != SFTP_FX_OK) {
            id = conn_.NewId();
            sftp_buf_init(&b, packet_.data(), packet_.size());
            if (!sftp_enc_path(&b, SFTP_FXP_LSTAT, id, dir.remote.c_str()) || !Call(b, id, &r))
                return job.Fail(LoadStr(IDS_SFTP_ERR_LOST));
            if (r.type != SFTP_FXP_ATTRS)
                return job.Fail(StatusText(code));
            if (sftp_attrs_kind(&r.attrs) != SFTP_KIND_DIR)
                return job.Fail(LoadStr(IDS_SFTP_ERR_EXISTS));
        }
        WIN32_FIND_DATAW fd;
        HANDLE find = FindFirstFileW((dir.local + L"\\*").c_str(), &fd);
        if (find == INVALID_HANDLE_VALUE) {
            DWORD e = GetLastError();
            if (e == ERROR_FILE_NOT_FOUND)
                continue;
            return job.Fail(LocalText(e));
        }
        do {
            if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L".."))
                continue;
            std::string name;
            std::string rpath = TermSftpToUtf8(fd.cFileName, &name) ? Join(dir.remote, name) : std::string();
            // Links (and every other reparse point) are skipped, never followed.
            if (rpath.empty() || (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) || ++walked > kMaxEntries) {
                job.skipped++;
                continue;
            }
            std::wstring lpath = dir.local + L"\\" + fd.cFileName;
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                if (dir.depth + 1 > kMaxDepth)
                    job.skipped++;
                else
                    pending.push_back({lpath, rpath, dir.depth + 1});
            } else {
                files.push_back({lpath, rpath, (static_cast<uint64_t>(fd.nFileSizeHigh) << 32) | fd.nFileSizeLow});
            }
        } while (FindNextFileW(find, &fd));
        FindClose(find);
        if (Cancelled()) {
            job.cancelled = true;
            return false;
        }
    }
    job.files_total += static_cast<int>(files.size());
    for (const File &f : files)
        job.bytes_total += f.size;
    for (const File &f : files)
        if (!UploadFile(job, f.local, f.remote))
            return false;
    return true;
}

void TermSftpWorker::RunUpload(Command &c)
{
    Job job;
    for (const TermLocalEntry &e : c.local)
        if (!e.dir) {
            job.files_total++;
            job.bytes_total += e.size;
        }
    SetProgress(job, std::wstring());
    for (const TermLocalEntry &e : c.local) {
        std::string name;
        std::string remote = TermSftpToUtf8(e.name, &name) ? Join(c.remote_dir, name) : std::string();
        std::wstring local = c.local_dir + L"\\" + e.name;
        DWORD attrs = GetFileAttributesW(local.c_str());
        if (remote.empty() || attrs == INVALID_FILE_ATTRIBUTES || (attrs & FILE_ATTRIBUTE_REPARSE_POINT)) {
            job.skipped++;
            if (!e.dir)
                job.files_total--;
            continue;
        }
        bool ok = (attrs & FILE_ATTRIBUTE_DIRECTORY) ? UploadFolder(job, local, remote) : UploadFile(job, local, remote);
        if (!ok)
            break;
    }
    Finish(job);
}

void TermSftpWorker::Finish(Job &job)
{
    if (Cancelled() && !job.failed)
        job.cancelled = true;
    EnterCriticalSection(&lock_);
    progress_ = TermSftpProgress();
    LeaveCriticalSection(&lock_);
    TermSftpEvent *e = new TermSftpEvent();
    e->type = TermSftpEvent::TransferDone;
    e->ok = !job.failed && !job.cancelled;
    e->cancelled = job.cancelled;
    e->partial = job.partial;
    e->text = job.error;
    e->files = job.files_done;
    e->skipped = job.skipped;
    Post(e);
}

void TermSftpWorker::Run()
{
    InitUiLanguage();   // the UI language is per thread
    std::string home;
    bool alive = Handshake(&home);
    if (alive) {
        TermSftpEvent *e = new TermSftpEvent();
        e->type = TermSftpEvent::Ready;
        e->remote_dir = home;
        Post(e);
    }
    while (alive) {
        HANDLE wait[2] = {stop_, wake_};
        if (WaitForMultipleObjects(2, wait, FALSE, INFINITE) != WAIT_OBJECT_0 + 1)
            break;
        for (;;) {
            Command c;
            EnterCriticalSection(&lock_);
            bool any = !queue_.empty();
            if (any) {
                c = std::move(queue_.front());
                queue_.pop_front();
            }
            LeaveCriticalSection(&lock_);
            if (!any)
                break;
            if (c.type == Command::ListDir) {
                TermSftpEvent *e = new TermSftpEvent();
                uint32_t status = 0;
                e->remote_dir = c.remote_dir;
                // No transfer runs (running_ is 0): a Cancel meant for an earlier one ends nothing.
                Listing listed = ListDir(c.remote_dir, &e->entries, &status);
                if (listed == Listing::Ok) {
                    e->type = TermSftpEvent::Listed;
                } else {
                    e->type = TermSftpEvent::ListFailed;
                    e->text = listed == Listing::Refused ? StatusText(status) : LoadStr(IDS_SFTP_ERR_LOST);
                    alive = listed == Listing::Refused;
                }
                Post(e);
            } else {
                InterlockedExchange(&running_, c.serial);   // a new command: only its own Cancel counts
                if (c.type == Command::Down)
                    RunDownload(c);
                else
                    RunUpload(c);
                InterlockedExchange(&running_, 0);
                // A request that got no reply leaves the stream out of step: end the session.
                SftpBuf b;
                SftpReply r;
                uint32_t id = conn_.NewId();
                sftp_buf_init(&b, packet_.data(), packet_.size());
                alive = sftp_enc_path(&b, SFTP_FXP_REALPATH, id, ".") && Call(b, id, &r);
            }
            if (!alive || WaitForSingleObject(stop_, 0) == WAIT_OBJECT_0) {
                alive = false;
                break;
            }
        }
    }
    TermSftpEvent *e = new TermSftpEvent();
    e->type = TermSftpEvent::Closed;
    std::wstring text;
    if (!TermSftpToWide(conn_.errors(), &text))
        text = Utf8ToWide(conn_.errors().c_str());
    e->text = text;
    e->exit_code = WaitForSingleObject(stop_, 0) == WAIT_OBJECT_0 ? 255 : conn_.ExitCode();
    Post(e);
}

} // namespace tmt
