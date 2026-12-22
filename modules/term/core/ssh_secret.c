// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "ssh_secret.h"

#include <string.h>

static int lower(int c) { return c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c; }

static int is_space(int c) { return c == ' ' || (c >= '\t' && c <= '\r'); }

/* A cursor over the trimmed prompt. */
typedef struct Cur { const char *p; size_t n; } Cur;

static int eat_char(Cur *c, char ch)
{
    if (c->n == 0 || c->p[0] != ch) return 0;
    c->p++; c->n--;
    return 1;
}

static int eat_lit(Cur *c, const char *s)
{
    size_t m = strlen(s);
    if (c->n < m || memcmp(c->p, s, m) != 0) return 0;
    c->p += m; c->n -= m;
    return 1;
}

/* The first max bytes of s; fold_case compares s in lower case (the prompt holds lower case). */
static int eat_field(Cur *c, const char *s, size_t max, int fold_case)
{
    size_t m = strlen(s);
    if (m > max) m = max;
    if (c->n < m) return 0;
    for (size_t i = 0; i < m; i++)
        if ((unsigned char)c->p[i] != (unsigned char)(fold_case ? lower((unsigned char)s[i]) : s[i])) return 0;
    c->p += m; c->n -= m;
    return 1;
}

static int path_ch(int c, int flags)
{
    if (!(flags & SSH_SECRET_WINDOWS_PATHS)) return c;
    return c == '\\' ? '/' : lower(c);
}

static int eat_path(Cur *c, const char *s, size_t max, int flags)
{
    size_t m = strlen(s);
    if (m > max) m = max;
    if (c->n < m) return 0;
    for (size_t i = 0; i < m; i++)
        if (path_ch((unsigned char)c->p[i], flags) != path_ch((unsigned char)s[i], flags)) return 0;
    c->p += m; c->n -= m;
    return 1;
}

static int rest_is_ci(const Cur *c, const char *s)
{
    size_t m = strlen(s);
    if (c->n != m) return 0;
    for (size_t i = 0; i < m; i++)
        if (lower((unsigned char)c->p[i]) != s[i]) return 0;
    return 1;
}

SshSecretKind ssh_secret_kind_for_prompt(const char *prompt, size_t n, const TermHost *host,
                                         const char *local_user, const char *key_path, int flags)
{
    const char *user;
    Cur c;
    if (!prompt || !host) return SSH_SECRET_NONE;
    user = host->user[0] ? host->user : local_user;
    if (!user || !user[0] || !host->host[0]) return SSH_SECRET_NONE;
    while (n > 0 && is_space((unsigned char)prompt[0])) { prompt++; n--; }
    while (n > 0 && is_space((unsigned char)prompt[n - 1])) n--;

    /* sshconnect2.c: "%.30s@%.128s's password: " */
    c.p = prompt; c.n = n;
    if (eat_field(&c, user, 30, 0) && eat_char(&c, '@') && eat_field(&c, host->host, 128, 1) &&
        eat_lit(&c, "'s password:") && c.n == 0)
        return SSH_SECRET_PASSWORD;
    /* Keyboard-interactive: "(%s@%s) %s", no length limit on user and host. */
    c.p = prompt; c.n = n;
    if (eat_char(&c, '(') && eat_field(&c, user, (size_t)-1, 0) && eat_char(&c, '@') &&
        eat_field(&c, host->host, (size_t)-1, 1) && eat_lit(&c, ") ") && rest_is_ci(&c, "password:"))
        return SSH_SECRET_PASSWORD;
    /* sshconnect2.c: "Enter passphrase for key '%.100s': " */
    if (!key_path) key_path = host->key_path;
    c.p = prompt; c.n = n;
    if (host->auth == TERM_AUTH_KEY && key_path[0] && eat_lit(&c, "Enter passphrase for key '") &&
        eat_path(&c, key_path, 100, flags) && eat_char(&c, '\''))
        return SSH_SECRET_PASSPHRASE;
    return SSH_SECRET_NONE;
}

int ssh_secret_jump_ambiguous(const TermHost *host, const TermHost *jump, const char *local_user)
{
    const char *hu, *ju;
    size_t i;
    int fold;
    if (!host || !jump) return 0;
    hu = host->user[0] ? host->user : (local_user ? local_user : "");
    ju = jump->user[0] ? jump->user : (local_user ? local_user : "");
    /* The matcher's own comparison: the password prompt holds the first 30 bytes of the user, and
     * a name taken from the local account may be printed in either case. */
    fold = !host->user[0] || !jump->user[0];
    for (i = 0; i < 30 && hu[i] && ju[i]; i++) {
        int a = (unsigned char)hu[i], b = (unsigned char)ju[i];
        if (fold ? lower(a) != lower(b) : a != b) return 0;
    }
    if (i < 30 && hu[i] != ju[i]) return 0;
    for (i = 0; host->host[i] && jump->host[i]; i++)
        if (lower((unsigned char)host->host[i]) != lower((unsigned char)jump->host[i])) return 0;
    return host->host[i] == jump->host[i];
}
