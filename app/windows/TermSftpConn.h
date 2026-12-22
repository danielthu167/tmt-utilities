// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#pragma once
#include <windows.h>

#include <cstdint>
#include <string>
#include <vector>

extern "C" {
#include "sftp_codec.h"
#include "term_win_ssh.h"
}

namespace tmt {

// One `ssh.exe -T -s … sftp` child on three pipes with overlapped I/O, and the SFTP packet
// stream on top of it. The bytes from ssh are only ever framed and decoded as binary SFTP v3
// packets (sftp_codec); ssh's stderr is kept verbatim to show the user why a connection failed.
// Spawn on any thread; everything else on one worker thread. `stop` (a manual-reset event owned
// by the caller) ends every wait.
class TermSftpConn {
public:
    TermSftpConn() = default;
    ~TermSftpConn() { Close(); }
    TermSftpConn(const TermSftpConn &) = delete;
    TermSftpConn &operator=(const TermSftpConn &) = delete;

    // Starts ssh (argv[0] is its full path) with env. 0, or a Win32 error code.
    DWORD Spawn(const TermWinSshArgv &command, const std::vector<std::string> &env, HANDLE stop);
    // Kills the child (its whole job) and closes the pipes.
    void Close();
    // Sends n bytes; false when the pipe is gone or `stop` was set.
    bool Send(const unsigned char *data, size_t n);
    // The next packet, parsed; its pointers stay valid until the next call. False when the
    // stream ended, was malformed, or `stop` was set.
    bool Next(SftpReply *reply);
    uint32_t NewId() { return ++last_id_ ? last_id_ : ++last_id_; }
    // The framed bytes of the packet the last Next returned (valid until the next call).
    const unsigned char *packet() const { return data_.data(); }
    size_t packet_size() const { return used_; }
    // What ssh wrote to stderr so far (at most 4 KB, UTF-8 as ssh printed it).
    const std::string &errors() const { return errors_; }
    // The exit code once the child has ended (waits up to 2 s); 255 when unknown.
    int ExitCode();

private:
    struct Reader {
        HANDLE pipe = INVALID_HANDLE_VALUE;
        OVERLAPPED ov = {};
        bool pending = false, closed = false;
        std::vector<unsigned char> buf;
    };
    bool StartRead(Reader *r);
    // Finishes a completed read of r; the bytes are in r->buf[0..n).
    bool FinishRead(Reader *r, DWORD *n);
    // Waits until `until` is signalled (true) — or, when it is null, until stdout delivered
    // bytes — absorbing stdout and stderr meanwhile. False on stop or a closed stdout.
    bool Service(HANDLE until);

    HANDLE in_ = INVALID_HANDLE_VALUE, process_ = nullptr, job_ = nullptr, stop_ = nullptr, write_event_ = nullptr;
    Reader out_, err_;
    std::vector<unsigned char> data_;   // unparsed stdout bytes
    size_t used_ = 0;                   // bytes of data_ handed out by the last Next
    std::string errors_;
    uint32_t last_id_ = 0;
};

} // namespace tmt
