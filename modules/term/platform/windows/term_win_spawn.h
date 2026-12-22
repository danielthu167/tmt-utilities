// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#ifndef TMT_TERM_WIN_SPAWN_H
#define TMT_TERM_WIN_SPAWN_H

/* Builds the UTF-16 command line and environment for CreateProcessW (pty/proc backends only).
 * Static buffers: spawn is not a hot path and runs on one thread. */

#include <windows.h>

#include <errno.h>

#include "term_win_util.h"

#define TW_CMD_MAX 8192
#define TW_ENV_MAX 32768

typedef struct TwCommand {
    wchar_t cmd[TW_CMD_MAX]; /* writable, as CreateProcessW requires */
    wchar_t env[TW_ENV_MAX]; /* double-NUL block, valid when has_env */
    int has_env;
} TwCommand;

static int tw_widen(const char *s, int n, wchar_t *out, int cap)
{
    int w = MultiByteToWideChar(CP_UTF8, 0, s, n, out, cap);
    return w > 0 ? w : -EINVAL;
}

/* Fills c from path/argv/envp. Returns 0 or -errno. */
static int tw_build(TwCommand *c, const char *path, char *const argv[], char *const envp[])
{
    static char narrow[TW_CMD_MAX];
    static char envu8[TW_ENV_MAX];
    const char *only[2] = { path, NULL };
    int rc;
    if (!path || !*path) return -EINVAL;
    rc = term_win_quote_cmdline(argv && argv[0] ? (const char *const *)argv : only, narrow, sizeof narrow);
    if (rc < 0) return rc;
    if (tw_widen(narrow, -1, c->cmd, TW_CMD_MAX) < 0) return -EINVAL;
    c->has_env = 0;
    if (envp && envp[0]) {
        long n = term_win_env_block(envp, envu8, sizeof envu8);
        rc = n < 0 ? (int)n : tw_widen(envu8, (int)n + 1, c->env, TW_ENV_MAX) < 0 ? -EINVAL : 0;
        /* The block may hold a secret (the askpass token): no copy stays in the static buffer. */
        SecureZeroMemory(envu8, sizeof envu8);
        if (rc < 0) {
            SecureZeroMemory(c->env, sizeof c->env);
            return rc;
        }
        c->has_env = 1;
    }
    return 0;
}

/* Wipes the environment block once CreateProcessW has copied it (or failed). */
static void tw_wipe(TwCommand *c)
{
    SecureZeroMemory(c->env, sizeof c->env);
    c->has_env = 0;
}

#endif
