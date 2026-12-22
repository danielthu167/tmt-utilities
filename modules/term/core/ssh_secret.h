// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#ifndef TMT_TERM_SSH_SECRET_H
#define TMT_TERM_SSH_SECRET_H

/* ssh_secret.h — which saved secret, if any, an ssh prompt may be answered with. Only the prompts
 * ssh itself prints for one host match; a jump host's prompt and server-worded text never do. */

#include <stddef.h>

#include "term_host.h"

typedef enum { SSH_SECRET_NONE = 0, SSH_SECRET_PASSWORD = 1, SSH_SECRET_PASSPHRASE = 2 } SshSecretKind;

enum { SSH_SECRET_WINDOWS_PATHS = 1 };   /* key paths compare without case, '/' equal to '\\' */

/* The kind of secret prompt (n bytes, surrounding white space ignored) asks for, for host:
 *   "<user>@<host>'s password:"            (user cut to 30 bytes, host to 128, host in lower case)
 *   "(<user>@<host>) Password:"            (keyboard-interactive; "password:" in any case)
 *   "Enter passphrase for key '<path>'…"   (key auth only; path cut to 100 bytes)
 * local_user stands in when host has no user. key_path is the path as ssh prints it (the caller
 * expands "~"); NULL uses host->key_path. SSH_SECRET_NONE for anything else. */
SshSecretKind ssh_secret_kind_for_prompt(const char *prompt, size_t n, const TermHost *host,
                                         const char *local_user, const char *key_path, int flags);

/* 1 when jump could print a password prompt that ssh_secret_kind_for_prompt accepts for host: the
 * same host name without case and the same user as far as the prompt shows it (its first 30
 * bytes; without case when either side has no user and the local account stands in, which ssh may
 * print in either case). The two cannot be told apart, so no saved password may be offered in
 * that session. */
int ssh_secret_jump_ambiguous(const TermHost *host, const TermHost *jump, const char *local_user);

#endif /* TMT_TERM_SSH_SECRET_H */
