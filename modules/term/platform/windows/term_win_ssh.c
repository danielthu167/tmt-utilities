// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "term_win_ssh.h"

#include <stdio.h>
#include <string.h>

#include "sftp_path.h"
#include "term_win_util.h"

static int has_control(const char *s)
{
    for (; *s; s++)
        if ((unsigned char)*s < 0x20 || (unsigned char)*s == 0x7F) return 1;
    return 0;
}

int term_win_ssh_path_ok(const char *path)
{
    size_t n;
    if (!path) return 0;
    n = strlen(path);
    if (n == 0 || n >= TERM_HOST_PATH) return 0;
    if (path[0] == '-' || has_control(path)) return 0;
    if (strchr(path, '%') || strchr(path, '"')) return 0;
    if (strstr(path, "${") || strstr(path, "\\\\")) return 0;
    if (path[n - 1] == '\\') return 0;
    return 1;
}

/* Shell metacharacters and '%' (ssh expands % tokens in ProxyCommand); '^' is cmd.exe's escape. */
static int has_proxy_meta(const char *s)
{
    return strpbrk(s, "'\"\\$`;&|<>()*?[]{}~!#%^,=") != NULL;
}

/* What cmd.exe would act on inside a ProxyCommand line. */
static int has_cmd_meta(const char *s)
{
    return strpbrk(s, "&|<>^!$`'") != NULL;
}

static char *put(TermWinSshArgv *o, const char *s)
{
    size_t n = strlen(s) + 1;
    char *at;
    if (o->argc >= TERM_WIN_SSH_ARGS || o->used + n > sizeof o->store) return NULL;
    at = o->store + o->used;
    memcpy(at, s, n);
    o->used += n;
    o->argv[o->argc++] = at;
    o->argv[o->argc] = NULL;
    return at;
}

static int fmt(char *out, size_t cap, const char *a, const char *b, const char *c)
{
    int n = snprintf(out, cap, "%s%s%s", a, b, c);
    return n > 0 && (size_t)n < cap;
}

static int user_host(const TermHost *h, char *out, size_t cap)
{
    return h->user[0] ? fmt(out, cap, h->user, "@", h->host) : fmt(out, cap, h->host, "", "");
}

int term_win_host_name_ok(const char *host)
{
    size_t i;
    if (!host || !host[0] || host[0] == '-') return 0;
    for (i = 0; host[i]; i++) {
        char c = host[i];
        int ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
                 c == '.' || c == '-' || c == '_' || c == ':';
        if (!ok) return 0;
    }
    return 1;
}

int term_win_stale_secrets(const TermHost *before, const TermHost *after)
{
    int stale = 0;
    if (!before || !after) return 0;
    if (strcmp(before->host, after->host) != 0 || strcmp(before->user, after->user) != 0 ||
        before->port != after->port)
        return TERM_WIN_STALE_PASSWORD | TERM_WIN_STALE_PASSPHRASE;
    if (after->auth != TERM_AUTH_PASSWORD) stale |= TERM_WIN_STALE_PASSWORD;
    if (after->auth != TERM_AUTH_KEY || strcmp(before->key_path, after->key_path) != 0)
        stale |= TERM_WIN_STALE_PASSPHRASE;
    return stale;
}

static int host_ok(const TermHost *h)
{
    if (!term_host_valid(h)) return 0;
    /* ssh puts the target's name into the ProxyCommand line (%h), which cmd.exe runs: only what
     * a DNS name or an IP literal can hold is let through, for every host. */
    if (!term_win_host_name_ok(h->host)) return 0;
    if (strpbrk(h->host, "\"'") || strpbrk(h->user, "\"'")) return 0;
    if (h->auth == TERM_AUTH_KEY && !term_win_ssh_path_ok(h->key_path)) return 0;
    return 1;
}

/* The ProxyCommand line: ssh_exe again, to the jump host, forwarding stdio to %h:%p. */
static int proxy_command(const TermHost *jump, const char *ssh_exe, const char *known_opt,
                         char *out, size_t cap)
{
    const char *a[20];   /* 16 with a key file, plus the NULL */
    char port[16], dest[2 * TERM_HOST_STR + 2];
    int n = 0;
    if (!user_host(jump, dest, sizeof dest)) return 0;
    snprintf(port, sizeof port, "%d", jump->port);
    a[n++] = ssh_exe;
    a[n++] = "-F"; a[n++] = "NUL";
    a[n++] = "-o"; a[n++] = known_opt;
    a[n++] = "-o"; a[n++] = "StrictHostKeyChecking=ask";
    if (jump->auth == TERM_AUTH_KEY) {
        a[n++] = "-i"; a[n++] = jump->key_path;
        a[n++] = "-o"; a[n++] = "IdentitiesOnly=yes";
    }
    a[n++] = "-p"; a[n++] = port;
    a[n++] = "-W"; a[n++] = "[%h]:%p";
    a[n++] = dest;
    a[n] = NULL;
    return term_win_quote_cmdline(a, out, cap) == 0;
}

int term_win_ssh_build(const TermHost *host, const TermHost *jump, const char *ssh_exe,
                       const char *known_hosts, int sftp, TermWinSshArgv *out)
{
    char known_opt[TERM_HOST_PATH + 32], buf[TERM_HOST_PATH * 3], port[16];
    char dest[2 * TERM_HOST_STR + 2];
    int ok = 1;

    if (!out) return TERM_WIN_SSH_ERANGE;
    memset(out, 0, sizeof *out);
    if (!host || !host_ok(host) || !term_win_ssh_path_ok(known_hosts) || !term_win_ssh_path_ok(ssh_exe))
        return TERM_WIN_SSH_EHOST;
    if (jump) {
        if (!host_ok(jump) || has_proxy_meta(jump->host) || has_proxy_meta(jump->user))
            return TERM_WIN_SSH_EJUMP;
        if (has_cmd_meta(jump->key_path) || has_cmd_meta(known_hosts) || has_cmd_meta(ssh_exe) ||
            strchr(ssh_exe, ' '))
            return TERM_WIN_SSH_EJUMP;
    }
    /* The value sits in double quotes so a space in the path stays one file name. */
    if (!fmt(known_opt, sizeof known_opt, "UserKnownHostsFile=\"", known_hosts, "\"") ||
        !user_host(host, dest, sizeof dest))
        return TERM_WIN_SSH_ERANGE;
    snprintf(port, sizeof port, "%d", host->port);

    ok = ok && put(out, ssh_exe) && put(out, "-F") && put(out, "NUL");
    ok = ok && put(out, "-o") && put(out, known_opt);
    ok = ok && put(out, "-o") && put(out, "StrictHostKeyChecking=ask");
    if (jump) {
        static const char opt[] = "ProxyCommand=";
        memcpy(buf, opt, sizeof opt);
        if (!proxy_command(jump, ssh_exe, known_opt, buf + sizeof opt - 1, sizeof buf - sizeof opt + 1))
            return TERM_WIN_SSH_ERANGE;
        ok = ok && put(out, "-o") && put(out, buf);
    }
    if (host->auth == TERM_AUTH_KEY)
        ok = ok && put(out, "-i") && put(out, host->key_path) && put(out, "-o") &&
             put(out, "IdentitiesOnly=yes");
    if (sftp)
        ok = ok && put(out, "-o") && put(out, "ServerAliveInterval=15") && put(out, "-T") && put(out, "-s");
    ok = ok && put(out, "-p") && put(out, port) && put(out, dest);
    if (sftp)
        ok = ok && put(out, "sftp");
    if (!ok) {
        memset(out, 0, sizeof *out);
        return TERM_WIN_SSH_ERANGE;
    }
    return TERM_WIN_SSH_OK;
}

static int utf8_valid(const unsigned char *s, size_t n)
{
    size_t i = 0;
    while (i < n) {
        unsigned char c = s[i];
        size_t need;
        unsigned long cp;
        if (c < 0x80) { i++; continue; }
        if (c >= 0xC2 && c <= 0xDF) { need = 1; cp = c & 0x1Fu; }
        else if (c >= 0xE0 && c <= 0xEF) { need = 2; cp = c & 0x0Fu; }
        else if (c >= 0xF0 && c <= 0xF4) { need = 3; cp = c & 0x07u; }
        else return 0;
        if (i + need >= n) return 0;
        for (size_t k = 1; k <= need; k++) {
            if ((s[i + k] & 0xC0) != 0x80) return 0;
            cp = (cp << 6) | (s[i + k] & 0x3Fu);
        }
        if (need == 2 && (cp < 0x800 || (cp >= 0xD800 && cp <= 0xDFFF))) return 0;
        if (need == 3 && (cp < 0x10000 || cp > 0x10FFFF)) return 0;
        i += need + 1;
    }
    return 1;
}

static int upper(int c) { return c >= 'a' && c <= 'z' ? c - 'a' + 'A' : c; }

static int is_device_name(const unsigned char *name, size_t len)
{
    static const char *const three[] = { "CON", "PRN", "AUX", "NUL" };
    size_t stem = 0;
    char s[5];
    while (stem < len && name[stem] != '.') stem++;
    while (stem > 0 && name[stem - 1] == ' ') stem--;   /* "NUL .txt" is still the device */
    if (stem < 3 || stem > 4) return 0;
    for (size_t i = 0; i < stem; i++) s[i] = (char)upper(name[i]);
    s[stem] = '\0';
    if (stem == 3) {
        for (size_t i = 0; i < 4; i++)
            if (strcmp(s, three[i]) == 0) return 1;
        return 0;
    }
    return (strncmp(s, "COM", 3) == 0 || strncmp(s, "LPT", 3) == 0) && s[3] >= '0' && s[3] <= '9';
}

/* "~<digits>" right before a dot or the end, as in the 8.3 alias "PASSWO~1.KDB". */
static int looks_short(const unsigned char *name, size_t len)
{
    for (size_t i = 0; i < len; i++) {
        size_t k = i + 1;
        if (name[i] != '~') continue;
        while (k < len && name[k] >= '0' && name[k] <= '9') k++;
        if (k > i + 1 && (k == len || name[k] == '.')) return 1;
    }
    return 0;
}

int term_win_name_safe(const unsigned char *name, size_t len)
{
    if (!name || !sftp_name_safe(name, len) || !utf8_valid(name, len)) return 0;
    for (size_t i = 0; i < len; i++) {
        unsigned char c = name[i];
        if (c < 0x20 || c == 0x7F || strchr("\\/:*?\"<>|", c)) return 0;
    }
    if (name[len - 1] == ' ' || name[len - 1] == '.') return 0;
    if (looks_short(name, len)) return 0;
    return !is_device_name(name, len);
}
