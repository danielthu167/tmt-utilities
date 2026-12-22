// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/* pty_macos.c — term_pty backend on forkpty (libSystem). */
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <termios.h>
#include <unistd.h>
#include <util.h>

#include "term_pty.h"

/* Runs in the child between fork and exec: async-signal-safe calls only. */
static void child_exec(const char *path, char *const argv[], char *const envp[]) {
    sigset_t empty;
    sigemptyset(&empty);
    sigprocmask(SIG_SETMASK, &empty, NULL);
    for (int sig = 1; sig < NSIG; sig++) {
        if (sig == SIGKILL || sig == SIGSTOP) continue;
        signal(sig, SIG_DFL);
    }
    /* getdtablesize() follows RLIMIT_NOFILE; the app does not raise it, so
     * this loop stays short. */
    int maxfd = getdtablesize();
    for (int fd = 3; fd < maxfd; fd++) close(fd);
    execve(path, argv, envp);
    _exit(127);
}

int term_pty_spawn(TermPty *p, const char *path, char *const argv[], char *const envp[],
                   int rows, int cols) {
    p->fd = -1;
    p->pid = -1;
    p->status = 0;
    if (!path || !argv || rows <= 0 || cols <= 0 || rows > 65535 || cols > 65535)
        return -EINVAL;

    struct winsize ws = {0};
    ws.ws_row = (unsigned short)rows;
    ws.ws_col = (unsigned short)cols;

    int master = -1;
    pid_t pid = forkpty(&master, NULL, NULL, &ws);
    if (pid < 0) return -errno;
    if (pid == 0) child_exec(path, argv, envp); /* never returns */

    /* forkpty cannot open fds with O_CLOEXEC, so a concurrent fork in another
     * thread could inherit the master before this point. Accepted: TMT Term
     * spawns nothing else. */
    int fl = fcntl(master, F_GETFL);
    if (fl >= 0) fcntl(master, F_SETFL, fl | O_NONBLOCK);
    fcntl(master, F_SETFD, FD_CLOEXEC);
    p->fd = master;
    p->pid = (int)pid;
    return 0;
}

int term_pty_resize(const TermPty *p, int rows, int cols) {
    if (rows <= 0 || cols <= 0 || rows > 65535 || cols > 65535) return -EINVAL;
    if (p->fd < 0) return -EBADF;
    struct winsize ws = {0};
    ws.ws_row = (unsigned short)rows;
    ws.ws_col = (unsigned short)cols;
    if (ioctl(p->fd, TIOCSWINSZ, &ws) < 0) return -errno;
    return 0;
}

long term_pty_read(const TermPty *p, unsigned char *buf, size_t n) {
    if (p->fd < 0) return -EBADF;
    if (n == 0) return 0;
    for (;;) {
        ssize_t r = read(p->fd, buf, n);
        if (r > 0) return (long)r;
        if (r == 0) return -EIO; /* slave side closed */
        if (errno == EINTR) continue;
        if (errno == EAGAIN || errno == EWOULDBLOCK) return 0;
        return -errno;
    }
}

long term_pty_write(const TermPty *p, const unsigned char *buf, size_t n) {
    if (p->fd < 0) return -EBADF;
    for (;;) {
        ssize_t w = write(p->fd, buf, n);
        if (w >= 0) return (long)w;
        if (errno == EINTR) continue;
        if (errno == EAGAIN || errno == EWOULDBLOCK) return 0;
        return -errno;
    }
}

int term_pty_wait(TermPty *p, int *status) {
    if (p->pid <= 0) {
        if (status) *status = p->status;
        return 1;
    }
    int st = 0;
    pid_t r;
    do {
        r = waitpid((pid_t)p->pid, &st, WNOHANG);
    } while (r < 0 && errno == EINTR);
    if (r == 0) return 0;
    if (r < 0) {
        if (errno != ECHILD) return -errno;
        /* Reaped elsewhere: gone, exit status unknown. */
        p->status = -1;
        p->pid = -1;
        if (status) *status = p->status;
        return 1;
    }
    if (WIFEXITED(st)) p->status = WEXITSTATUS(st);
    else if (WIFSIGNALED(st)) p->status = 128 + WTERMSIG(st);
    else return 0; /* stopped/continued: still alive */
    p->pid = -1;
    if (status) *status = p->status;
    return 1;
}

void term_pty_kill(TermPty *p) {
    if (p->pid > 0) kill((pid_t)p->pid, SIGHUP);
    if (p->fd >= 0) close(p->fd);
    p->fd = -1;
}
