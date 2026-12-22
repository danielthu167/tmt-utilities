// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#ifndef TMT_TERM_PROC_H
#define TMT_TERM_PROC_H

#include <stddef.h>

/* term_proc.h — platform-neutral child process on three pipes. No OS headers here.
 *   in_fd / out_fd / err_fd  parent ends of the child's stdin / stdout / stderr (-1 = closed)
 *   pid     child id, -1 when not spawned or already reaped
 *   status  last status from term_proc_wait (exit code, 128+signal, -1 = unknown) */
typedef struct TermProc {
    int in_fd, out_fd, err_fd;
    int pid;
    int status;
} TermProc;

/* Spawns path with argv/envp (NULL-terminated, built by the caller) in a new session (no
 * controlling terminal), every other fd closed, empty signal mask, default handlers. The parent
 * ends are O_NONBLOCK + FD_CLOEXEC; a write to a closed stdin returns -EPIPE (no SIGPIPE).
 * Returns 0, or -errno with fds and pid left at -1. */
int  term_proc_spawn(TermProc *p, const char *path, char *const argv[], char *const envp[]);
/* Non-blocking read: >0 bytes, 0 = would block, -EIO = the pipe ended, other -errno. */
long term_proc_read(int fd, unsigned char *buf, size_t n);
/* Non-blocking write: bytes written (0 = would block), -EPIPE when the reader is gone, -errno. */
long term_proc_write(int fd, const unsigned char *buf, size_t n);
/* Closes the child's stdin: the child reads EOF. */
void term_proc_close_input(TermProc *p);
/* Same contract as term_pty_wait: 1 + *status once exited, 0 while running, -errno. */
int  term_proc_wait(TermProc *p, int *status);
/* SIGTERM to the child's process group, closes the fds. Does not reap. */
void term_proc_kill(TermProc *p);

#endif
