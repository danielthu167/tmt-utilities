// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#ifndef TMT_TERM_PTY_H
#define TMT_TERM_PTY_H

#include <stddef.h>

/* term_pty.h — platform-neutral pseudo-terminal spawn + I/O. No OS headers here.
 *
 * TermPty holds the master fd, the child pid and the child's last exit status:
 *   fd     master side of the pty, -1 when closed
 *   pid    child process id, -1 when not spawned or already reaped
 *   status last status from term_pty_wait (exit code, or 128+signal;
 *          -1 = exit status unknown, the child was reaped elsewhere) */
typedef struct TermPty {
    int fd;
    int pid;
    int status;
} TermPty;

/* Spawns path with argv/envp on a new pty of rows x cols (1..65535). argv/envp are
 * NULL-terminated and built by the caller before the call (no allocation
 * happens after fork). Returns 0, or -errno (p->fd/p->pid stay -1). */
int term_pty_spawn(TermPty *p, const char *path, char *const argv[], char *const envp[],
                   int rows, int cols);

/* Sets the pty window size. Returns 0, or -errno (-EINVAL for rows/cols <= 0 or > 65535). */
int term_pty_resize(const TermPty *p, int rows, int cols);

/* Non-blocking read. Returns bytes read (>0), 0 if it would block, or -errno;
 * -EIO means the child side closed. */
long term_pty_read(const TermPty *p, unsigned char *buf, size_t n);

/* Non-blocking write. Returns bytes written, 0 if it would block, or -errno. */
long term_pty_write(const TermPty *p, const unsigned char *buf, size_t n);

/* Non-blocking reap. Returns 1 and sets *status (exit code, or 128+signal;
 * -1 if the child was reaped elsewhere) once the child has exited, 0 while it
 * runs, or -errno on error (-ENOSYS where ptys are unsupported). After the
 * reap pid is -1 and later calls return 1 with the kept status. */
int term_pty_wait(TermPty *p, int *status);

/* Sends SIGHUP to the child and closes the master fd. Does not reap.
 * A no-op where ptys are unsupported. */
void term_pty_kill(TermPty *p);

#endif
