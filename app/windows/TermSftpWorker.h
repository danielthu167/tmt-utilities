// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#pragma once
#include <windows.h>

#include <cstdint>
#include <deque>
#include <set>
#include <string>
#include <vector>

#include "TermSftpConn.h"

namespace tmt {

// One row of a server folder. `name` holds the server's bytes exactly as sent.
struct TermSftpEntry {
    std::string name;
    SftpKind kind = SFTP_KIND_UNKNOWN;
    bool has_size = false;
    uint64_t size = 0;
    uint32_t mtime = 0;
};

struct TermLocalEntry {
    std::wstring name;
    bool dir = false;
    uint64_t size = 0;
    FILETIME mtime = {};
};

// Posted to the window (lParam = a heap TermSftpEvent the receiver deletes).
struct TermSftpEvent {
    enum Type { Ready, Listed, ListFailed, TransferDone, Closed };
    Type type = Closed;
    std::string remote_dir;                 // Ready: the start folder; Listed / ListFailed: the folder
    std::vector<TermSftpEntry> entries;     // Listed
    std::wstring text;                      // ListFailed / TransferDone: why it failed; Closed: ssh's stderr
    bool ok = false, cancelled = false;     // TransferDone
    bool partial = false;                   // TransferDone: an unfinished upload is left on the server
    int files = 0, skipped = 0;             // TransferDone
    int exit_code = 255;                    // Closed
};

// The answer to "this name already exists"; it applies to the rest of the transfer.
enum class TermSftpAnswer { Replace, Skip, Cancel };

struct TermSftpProgress {
    bool active = false;
    uint64_t bytes_done = 0, bytes_total = 0;
    int files_done = 0, files_total = 0;
    std::wstring current;
};

// The SFTP session of one window: a worker thread that owns the connection and runs one command
// at a time (list a folder, upload, download). Server names are used byte for byte; a name that
// cannot be a Windows file name as it is, a link or a special file is skipped, never renamed or
// followed. Downloads and uploads are written to a temporary name in the target folder and renamed
// when complete — a download never over a file this same transfer wrote — so a cancelled or
// broken transfer leaves the file that was there as it was.
class TermSftpWorker {
public:
    TermSftpWorker() = default;
    ~TermSftpWorker() { Stop(); }

    // Starts ssh and the worker. Events are posted to `window` as `event_message`. A posted
    // `ask_message` means the worker waits for Answer() about the name Question() returns.
    // 0, or a Win32 error code.
    DWORD Start(const TermWinSshArgv &command, const std::vector<std::string> &env, HWND window, UINT event_message,
                UINT ask_message);
    // Ends the session and waits for the worker (it never waits for the UI thread).
    void Stop();
    void List(const std::string &remote_dir);
    void Download(const std::string &remote_dir, std::vector<TermSftpEntry> entries, const std::wstring &local_dir);
    void Upload(const std::wstring &local_dir, std::vector<TermLocalEntry> entries, const std::string &remote_dir);
    void CancelTransfer();
    std::wstring Question();
    void Answer(TermSftpAnswer answer);
    TermSftpProgress Progress();

private:
    enum class Listing { Ok, Refused, Lost, Cancelled };
    struct Command {
        enum Type { ListDir, Down, Up } type = ListDir;
        LONG serial = 0;   // transfers: what CancelTransfer names
        std::string remote_dir;
        std::wstring local_dir;
        std::vector<TermSftpEntry> remote;
        std::vector<TermLocalEntry> local;
    };
    struct Job;
    static DWORD WINAPI ThreadMain(void *self);
    void Run();
    void Push(Command &&command);
    void Post(TermSftpEvent *event);
    bool Call(const SftpBuf &request, uint32_t id, SftpReply *reply);
    bool Status(const SftpBuf &request, uint32_t id, uint32_t *code);
    bool Handshake(std::string *home);
    Listing ListDir(const std::string &dir, std::vector<TermSftpEntry> *out, uint32_t *status);
    bool CloseHandleRemote(const std::string &handle);
    int Ask(const SftpBuf &request, uint32_t id, uint32_t *code);
    int RemoveRemote(const std::string &path, uint32_t *code);
    int MoveRemote(const std::string &from, const std::string &to, bool replace, uint32_t *code, bool *old_removed);
    bool FailListing(Job &job, Listing result, uint32_t status);
    void RunDownload(Command &c);
    void RunUpload(Command &c);
    bool DownloadFile(Job &job, const std::string &remote, const std::wstring &local);
    bool UploadFile(Job &job, const std::wstring &local, const std::string &remote);
    bool DownloadFolder(Job &job, const std::string &remote, const std::wstring &local);
    bool UploadFolder(Job &job, const std::wstring &local, const std::string &remote);
    bool AskReplace(Job &job, const std::wstring &name, bool *replace);
    void Finish(Job &job);
    void SetProgress(const Job &job, const std::wstring &current);
    // Only the transfer CancelTransfer was called for: a Cancel that comes after its transfer
    // ended, or while a folder is only being listed, cancels nothing.
    bool Cancelled() const
    {
        return (running_ != 0 && cancel_for_ == running_) || WaitForSingleObject(stop_, 0) == WAIT_OBJECT_0;
    }

    TermSftpConn conn_;
    HWND window_ = nullptr;
    UINT event_message_ = 0, ask_message_ = 0;
    HANDLE thread_ = nullptr, stop_ = nullptr, wake_ = nullptr, answered_ = nullptr;
    CRITICAL_SECTION lock_ = {};
    bool lock_ready_ = false;
    std::deque<Command> queue_;        // guarded by lock_
    TermSftpProgress progress_;        // guarded by lock_
    std::wstring question_;            // guarded by lock_
    TermSftpAnswer answer_ = TermSftpAnswer::Cancel;   // guarded by lock_
    LONG issued_ = 0;                  // serial of the last transfer queued, UI thread
    volatile LONG cancel_for_ = 0;     // serial of the transfer to cancel
    volatile LONG running_ = 0;        // serial of the transfer the worker runs; 0 = none
    bool posix_rename_ = false;        // the server lists posix-rename@openssh.com, worker only
    std::vector<unsigned char> packet_;   // request scratch, worker only
};

// True when a download can be written as dir\leaf: the full path is one Windows takes (shorter
// than MAX_PATH; a folder shorter than MAX_PATH - 12) and, for a file, so is the temporary name
// it is first written under in dir. Lengths in UTF-16 units, dir without a trailing '\\'.
bool TermSftpLocalPathFits(size_t dir_len, size_t leaf_len, bool folder);
// True when path exists and its last component is the real name of that file or folder (compared
// without case), not an alias such as an 8.3 short name of something else.
bool TermSftpLocalNameIsExact(const std::wstring &path);

// UTF-8 <-> UTF-16 without normalisation; false when the input is not valid in its encoding.
bool TermSftpToWide(const std::string &utf8, std::wstring *out);
bool TermSftpToUtf8(const std::wstring &wide, std::string *out);

} // namespace tmt
