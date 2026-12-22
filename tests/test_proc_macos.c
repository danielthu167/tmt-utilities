// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "term_proc.h"
#include "test_util.h"

static char *const k_env[] = {"PATH=/usr/bin:/bin", NULL};

static long now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

/* Reads fd into acc until needle appears or the pipe ends (5 s cap). Returns 1 if found;
 * *end_seen is set when a read reported -EIO. */
static int read_until(int fd, char *acc, size_t cap, const char *needle, int *end_seen) {
    size_t len = strlen(acc);
    long end = now_ms() + 5000;
    while (now_ms() < end) {
        if (needle && strstr(acc, needle)) return 1;
        struct pollfd pfd = {fd, POLLIN, 0};
        int left = (int)(end - now_ms());
        if (left < 0) left = 0;
        if (poll(&pfd, 1, left) <= 0) continue;
        long r = term_proc_read(fd, (unsigned char *)acc + len, cap - 1 - len);
        if (r < 0) {
            if (end_seen) *end_seen = (r == -EIO);
            break;
        }
        len += (size_t)r;
        acc[len] = '\0';
        if (len + 1 >= cap) break;
    }
    return needle ? strstr(acc, needle) != NULL : 0;
}

static int wait_status(TermProc *p, int *st) {
    for (int i = 0; i < 500; i++) {
        if (term_proc_wait(p, st) == 1) return 1;
        struct timespec ts = {0, 10 * 1000000L};
        nanosleep(&ts, NULL);
    }
    return 0;
}

static void test_cat(void) {
    TermProc p;
    char *argv[] = {"/bin/cat", NULL};
    CHECK(term_proc_spawn(&p, "/bin/cat", argv, k_env) == 0);
    CHECK(p.in_fd >= 0 && p.out_fd >= 0 && p.err_fd >= 0 && p.pid > 0);
    int fds[3] = {p.in_fd, p.out_fd, p.err_fd};
    for (int i = 0; i < 3; i++) {
        CHECK((fcntl(fds[i], F_GETFL) & O_NONBLOCK) != 0);
        CHECK((fcntl(fds[i], F_GETFD) & FD_CLOEXEC) != 0);
    }
    CHECK(getsid(p.pid) == p.pid);
    CHECK(term_proc_write(p.in_fd, (const unsigned char *)"hello", 5) == 5);
    char acc[256] = "";
    CHECK(read_until(p.out_fd, acc, sizeof acc, "hello", NULL));
    term_proc_close_input(&p);
    CHECK(p.in_fd == -1);
    int end_seen = 0;
    read_until(p.out_fd, acc, sizeof acc, NULL, &end_seen);
    CHECK(end_seen);
    int st = -1;
    CHECK(wait_status(&p, &st));
    CHECK(st == 0);
    term_proc_kill(&p);
}

static void test_stderr_status(void) {
    TermProc p;
    char *argv[] = {"/bin/sh", "-c", "echo oops >&2; exit 3", NULL};
    CHECK(term_proc_spawn(&p, "/bin/sh", argv, k_env) == 0);
    char acc[256] = "";
    CHECK(read_until(p.err_fd, acc, sizeof acc, "oops", NULL));
    int st = -1;
    CHECK(wait_status(&p, &st));
    CHECK(st == 3);
    term_proc_kill(&p);
}

static void test_no_fd_leak(void) {
    int fd = open("/dev/null", O_RDONLY);
    CHECK(fd >= 0);
    char script[128];
    snprintf(script, sizeof script, "if [ -e /dev/fd/%d ]; then echo leaked; else echo clean; fi", fd);
    TermProc p;
    char *argv[] = {"/bin/sh", "-c", script, NULL};
    CHECK(term_proc_spawn(&p, "/bin/sh", argv, k_env) == 0);
    char acc[256] = "";
    read_until(p.out_fd, acc, sizeof acc, "\n", NULL);
    CHECK(strstr(acc, "clean") != NULL);
    int st = -1;
    CHECK(wait_status(&p, &st));
    term_proc_kill(&p);
    close(fd);
}

static void test_epipe(void) {
    TermProc p;
    char *argv[] = {"/usr/bin/true", NULL};
    CHECK(term_proc_spawn(&p, "/usr/bin/true", argv, k_env) == 0);
    int st = -1;
    CHECK(wait_status(&p, &st));
    CHECK(st == 0);
    /* The child is gone: its stdin has no reader. Reaching the CHECK proves no SIGPIPE. */
    long w = term_proc_write(p.in_fd, (const unsigned char *)"x", 1);
    CHECK(w == -EPIPE);
    term_proc_kill(&p);
}

static void test_kill(void) {
    TermProc p;
    char *argv[] = {"/bin/sleep", "30", NULL};
    CHECK(term_proc_spawn(&p, "/bin/sleep", argv, k_env) == 0);
    term_proc_kill(&p);
    CHECK(p.in_fd == -1 && p.out_fd == -1 && p.err_fd == -1);
    int st = -1;
    CHECK(wait_status(&p, &st));
    CHECK(st == 143);
}

static void test_nonexistent(void) {
    TermProc p;
    char *argv[] = {"/nonexistent", NULL};
    CHECK(term_proc_spawn(&p, "/nonexistent", argv, k_env) == -ENOENT);
    CHECK(p.in_fd == -1 && p.out_fd == -1 && p.err_fd == -1 && p.pid == -1);
}

int main(void) {
    test_cat();
    test_stderr_status();
    test_no_fd_leak();
    test_epipe();
    test_kill();
    test_nonexistent();
    return TEST_RESULT();
}
