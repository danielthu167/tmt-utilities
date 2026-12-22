// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#ifndef TMT_TERM_WIN_SSH_H
#define TMT_TERM_WIN_SSH_H

#include <stddef.h>

#include "term_host.h"

/* term_win_ssh.h — argv for the Windows OpenSSH client. Pure C99, no Win32 headers: the same
 * checks as the macOS builder, with Windows quoting. Every string is UTF-8. */

enum {
    TERM_WIN_SSH_OK = 0,
    TERM_WIN_SSH_EHOST = -1,   /* host, key path, known_hosts path or ssh path refused */
    TERM_WIN_SSH_EJUMP = -2,   /* jump host refused */
    TERM_WIN_SSH_ERANGE = -3   /* does not fit */
};
enum { TERM_WIN_SSH_ARGS = 24, TERM_WIN_SSH_STORE = 8192 };

typedef struct TermWinSshArgv {
    char *argv[TERM_WIN_SSH_ARGS + 1];   /* NULL-terminated; argv[0] is the full ssh.exe path */
    int argc;
    char store[TERM_WIN_SSH_STORE];
    size_t used;
} TermWinSshArgv;

/* 1 when path can be handed to ssh: not empty, shorter than TERM_HOST_PATH, no control character,
 * no '%' (ssh expands it as a token), no '"', no leading '-', no "${" (ssh expands it), no "\\\\"
 * and no trailing '\\' (ssh's option parser reads both as escapes inside the quotes). */
int term_win_ssh_path_ok(const char *path);

/* 1 when host holds only what a DNS name, an IPv4 address or an IPv6 address without brackets can
 * hold: letters, digits, '.', '-', '_' and ':', not empty, no leading '-'. ssh expands %h — the
 * target's name — inside the ProxyCommand line that cmd.exe runs, so nothing cmd.exe acts on
 * (& | < > ^ % ( ) ! quotes, spaces) may be in a host name. An IPv6 zone ("%eth0") is refused. */
int term_win_host_name_ok(const char *host);

/* Which saved secrets of a host no longer belong to it after an edit (before -> after): both when
 * the host name, port or user changed (the next prompt comes from another server or account);
 * otherwise the kind the new auth method does not use, and the passphrase when the key file
 * changed. */
enum { TERM_WIN_STALE_PASSWORD = 1, TERM_WIN_STALE_PASSPHRASE = 2 };
int term_win_stale_secrets(const TermHost *before, const TermHost *after);

/* The ssh argv for host, optionally through jump (a ProxyCommand that runs ssh_exe again with the
 * same known_hosts file, never -J). sftp != 0 builds the SFTP subsystem argv
 * ("-o ServerAliveInterval=15 -T -s" before "-p", "sftp" after the destination).
 * Refused (nothing is escaped, the build fails closed):
 *   host: term_host_valid fails, a host name that fails term_win_host_name_ok, a quote in the
 *         user, a key / known_hosts / ssh path that fails term_win_ssh_path_ok;
 *   jump: the same checks, a shell metacharacter or '%' in its user, or — because
 *         the ProxyCommand line goes through cmd.exe — a cmd metacharacter in its key path or in
 *         known_hosts, or a space in ssh_exe. */
int term_win_ssh_build(const TermHost *host, const TermHost *jump, const char *ssh_exe,
                       const char *known_hosts, int sftp, TermWinSshArgv *out);

/* 1 when a server file name (len bytes) can be a Windows file name as it is: sftp_name_safe, valid
 * UTF-8, no control character, none of \ / : * ? " < > |, no trailing space or dot, not a device
 * name (CON, NUL, COM1 …, with or without an extension), and not shaped like an 8.3 short name
 * ("~" and digits right before a dot or the end), which could open another file's alias. */
int term_win_name_safe(const unsigned char *name, size_t len);

#endif
