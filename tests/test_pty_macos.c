// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <string.h>
#include <time.h>

#include "term_pty.h"
#include "test_util.h"

static char *const k_env[] = {"PATH=/usr/bin:/bin", "TERM=xterm-256color", NULL};

static long now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

/* Reads into acc until needle appears (5 s cap). Returns 1 if found. */
static int read_until(TermPty *p, char *acc, size_t cap, const char *needle) {
    size_t len = strlen(acc);
    long end = now_ms() + 5000;
    while (now_ms() < end) {
        struct pollfd pfd = {p->fd, POLLIN, 0};
        int left = (int)(end - now_ms());
        if (left < 0) left = 0;
        if (poll(&pfd, 1, left) <= 0) continue;
        long r = term_pty_read(p, (unsigned char *)acc + len, cap - 1 - len);
        if (r < 0) break;
        len += (size_t)r;
        acc[len] = '\0';
        if (strstr(acc, needle)) return 1;
        if (len + 1 >= cap) break;
    }
    return strstr(acc, needle) != NULL;
}

static int wait_status(TermPty *p, int *st) {
    for (int i = 0; i < 500; i++) {
        if (term_pty_wait(p, st) == 1) return 1;
        struct timespec ts = {0, 10 * 1000000L};
        nanosleep(&ts, NULL);
    }
    return 0;
}

static void test_cat_echo(void) {
    TermPty p;
    char *argv[] = {"/bin/cat", NULL};
    CHECK(term_pty_spawn(&p, "/bin/cat", argv, k_env, 24, 80) == 0);
    CHECK(p.fd >= 0 && p.pid > 0);
    CHECK((fcntl(p.fd, F_GETFL) & O_NONBLOCK) != 0);
    CHECK((fcntl(p.fd, F_GETFD) & FD_CLOEXEC) != 0);
    unsigned char none[1];
    CHECK(term_pty_read(&p, none, 0) == 0);
    CHECK(term_pty_write(&p, (const unsigned char *)"hi\n", 3) == 3);
    char acc[4096] = "";
    /* tty echo "hi\r\n" followed by cat's own output "hi". */
    CHECK(read_until(&p, acc, sizeof acc, "hi\r\nhi"));
    term_pty_kill(&p);
    CHECK(p.fd == -1);
    int st = 0;
    CHECK(wait_status(&p, &st));
    CHECK(p.pid == -1);
    CHECK(term_pty_wait(&p, &st) == 1);
}

static void test_resize(void) {
    TermPty p;
    char *argv[] = {"/bin/sh", "-c", "read x; stty size", NULL};
    CHECK(term_pty_spawn(&p, "/bin/sh", argv, k_env, 24, 80) == 0);
    CHECK(term_pty_resize(&p, 30, 100) == 0);
    CHECK(term_pty_resize(&p, 0, 100) == -EINVAL);
    CHECK(term_pty_resize(&p, 30, 70000) == -EINVAL);
    CHECK(term_pty_write(&p, (const unsigned char *)"\n", 1) == 1);
    char acc[4096] = "";
    CHECK(read_until(&p, acc, sizeof acc, "30 100"));
    int st = -1;
    CHECK(wait_status(&p, &st));
    CHECK(st == 0);
    term_pty_kill(&p);
}

static void test_false_status(void) {
    TermPty p;
    char *argv[] = {"/usr/bin/false", NULL};
    CHECK(term_pty_spawn(&p, "/usr/bin/false", argv, k_env, 24, 80) == 0);
    int st = -1;
    CHECK(wait_status(&p, &st));
    CHECK(st == 1);
    /* Child gone: a read eventually reports -EIO. */
    unsigned char buf[256];
    long r = 0;
    long end = now_ms() + 5000;
    while (now_ms() < end) {
        r = term_pty_read(&p, buf, sizeof buf);
        if (r < 0) break;
        struct timespec ts = {0, 10 * 1000000L};
        nanosleep(&ts, NULL);
    }
    CHECK(r == -EIO);
    /* SIGPIPE probe: writing to a dead child fails with an error instead of
     * killing this process (reaching the next CHECK proves we are alive). */
    long w = term_pty_write(&p, (const unsigned char *)"x", 1);
    CHECK(w == -EIO);
    term_pty_kill(&p);
}

static void test_nonexistent(void) {
    TermPty p;
    char *argv[] = {"/nonexistent", NULL};
    CHECK(term_pty_spawn(&p, "/nonexistent", argv, k_env, 24, 80) == 0);
    int st = -1;
    CHECK(wait_status(&p, &st));
    CHECK(st == 127);
    term_pty_kill(&p);
}

static void test_bad_size(void) {
    TermPty p;
    char *argv[] = {"/bin/cat", NULL};
    CHECK(term_pty_spawn(&p, "/bin/cat", argv, k_env, 0, 80) == -EINVAL);
    CHECK(p.fd == -1 && p.pid == -1);
}

int main(void) {
    test_cat_echo();
    test_resize();
    test_false_status();
    test_nonexistent();
    test_bad_size();
    return TEST_RESULT();
}
