// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/* proc_macos.c — term_proc backend on posix_spawn (libSystem). */
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

#include "term_proc.h"

static void close_fd(int *fd) {
    if (*fd >= 0) close(*fd);
    *fd = -1;
}

static void reset(TermProc *p) {
    p->in_fd = -1;
    p->out_fd = -1;
    p->err_fd = -1;
    p->pid = -1;
    p->status = 0;
}

/* pipe() with FD_CLOEXEC on both ends: posix_spawn's CLOEXEC_DEFAULT closes them in the
 * child except the dup2 targets, and a concurrent spawn elsewhere never inherits them. */
static int make_pipe(int fds[2]) {
    if (pipe(fds) < 0) return -errno;
    fcntl(fds[0], F_SETFD, FD_CLOEXEC);
    fcntl(fds[1], F_SETFD, FD_CLOEXEC);
    return 0;
}

static void set_nonblock(int fd) {
    int fl = fcntl(fd, F_GETFL);
    if (fl >= 0) fcntl(fd, F_SETFL, fl | O_NONBLOCK);
}

int term_proc_spawn(TermProc *p, const char *path, char *const argv[], char *const envp[]) {
    reset(p);
    if (!path || !argv) return -EINVAL;

    int in[2] = {-1, -1}, out[2] = {-1, -1}, err[2] = {-1, -1};
    int rc = make_pipe(in);
    if (rc == 0) rc = make_pipe(out);
    if (rc == 0) rc = make_pipe(err);
    if (rc != 0) {
        close_fd(&in[0]); close_fd(&in[1]);
        close_fd(&out[0]); close_fd(&out[1]);
        close_fd(&err[0]); close_fd(&err[1]);
        return rc;
    }

    posix_spawn_file_actions_t fa;
    posix_spawnattr_t attr;
    posix_spawn_file_actions_init(&fa);
    posix_spawnattr_init(&attr);
    posix_spawn_file_actions_adddup2(&fa, in[0], 0);
    posix_spawn_file_actions_adddup2(&fa, out[1], 1);
    posix_spawn_file_actions_adddup2(&fa, err[1], 2);
    sigset_t empty, all;
    sigemptyset(&empty);
    sigfillset(&all);
    posix_spawnattr_setsigmask(&attr, &empty);
    posix_spawnattr_setsigdefault(&attr, &all);
    posix_spawnattr_setflags(&attr, POSIX_SPAWN_SETSID | POSIX_SPAWN_CLOEXEC_DEFAULT |
                                        POSIX_SPAWN_SETSIGMASK | POSIX_SPAWN_SETSIGDEF);
    pid_t pid = -1;
    rc = posix_spawn(&pid, path, &fa, &attr, argv, envp);
    posix_spawn_file_actions_destroy(&fa);
    posix_spawnattr_destroy(&attr);

    close_fd(&in[0]);
    close_fd(&out[1]);
    close_fd(&err[1]);
    if (rc != 0) {
        close_fd(&in[1]);
        close_fd(&out[0]);
        close_fd(&err[0]);
        return -rc;
    }
    set_nonblock(in[1]);
    set_nonblock(out[0]);
    set_nonblock(err[0]);
    fcntl(in[1], F_SETNOSIGPIPE, 1);
    p->in_fd = in[1];
    p->out_fd = out[0];
    p->err_fd = err[0];
    p->pid = (int)pid;
    return 0;
}

long term_proc_read(int fd, unsigned char *buf, size_t n) {
    if (fd < 0) return -EBADF;
    if (n == 0) return 0;
    for (;;) {
        ssize_t r = read(fd, buf, n);
        if (r > 0) return (long)r;
        if (r == 0) return -EIO; /* writer closed */
        if (errno == EINTR) continue;
        if (errno == EAGAIN || errno == EWOULDBLOCK) return 0;
        return -errno;
    }
}

long term_proc_write(int fd, const unsigned char *buf, size_t n) {
    if (fd < 0) return -EBADF;
    for (;;) {
        ssize_t w = write(fd, buf, n);
        if (w >= 0) return (long)w;
        if (errno == EINTR) continue;
        if (errno == EAGAIN || errno == EWOULDBLOCK) return 0;
        return -errno;
    }
}

void term_proc_close_input(TermProc *p) {
    close_fd(&p->in_fd);
}

int term_proc_wait(TermProc *p, int *status) {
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

void term_proc_kill(TermProc *p) {
    if (p->pid > 0) {
        if (kill(-(pid_t)p->pid, SIGTERM) < 0 && errno == ESRCH)
            kill((pid_t)p->pid, SIGTERM);
    }
    close_fd(&p->in_fd);
    close_fd(&p->out_fd);
    close_fd(&p->err_fd);
}
