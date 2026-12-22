// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "snap_cli.h"

#include <ctype.h>
#include <stddef.h>
#include <string.h>

static int is_help(const char *arg)
{
    return strcmp(arg, "help") == 0 || strcmp(arg, "--help") == 0 || strcmp(arg, "-h") == 0;
}

static SnapCliCommand fail(SnapCliOptions *out, SnapCliError error, const char *arg)
{
    out->command = SNAP_CLI_ERROR;
    out->error = error;
    out->error_arg = arg;
    return SNAP_CLI_ERROR;
}

SnapCliCommand snap_cli_parse(int argc, const char *const *argv, SnapCliOptions *out)
{
    if (!out)
        return SNAP_CLI_NONE;
    memset(out, 0, sizeof(*out));
    if (argc < 2 || !argv || !argv[1])
        return SNAP_CLI_NONE;
    if (is_help(argv[1])) {
        out->command = SNAP_CLI_HELP;
        return SNAP_CLI_HELP;
    }
    if (strcmp(argv[1], "receipt") != 0)
        return SNAP_CLI_NONE;
    out->command = SNAP_CLI_RECEIPT;
    for (int i = 2; i < argc; i++) {
        const char *arg = argv[i];
        if (!arg)
            break;
        if (is_help(arg)) {
            out->command = SNAP_CLI_HELP;
            return SNAP_CLI_HELP;
        }
        if (strcmp(arg, "--copy") == 0) {
            out->copy = 1;
            continue;
        }
        const char **slot = strcmp(arg, "--in") == 0 ? &out->in_path
                          : strcmp(arg, "--out") == 0 ? &out->out_path : NULL;
        if (!slot)
            return fail(out, SNAP_CLI_ERR_UNKNOWN_OPTION, arg);
        if (*slot)
            return fail(out, SNAP_CLI_ERR_DUPLICATE, arg);
        /* A value that is itself an option (`--in --copy`) is a missing value, not a file name. */
        if (i + 1 >= argc || !argv[i + 1] || argv[i + 1][0] == '\0' || strncmp(argv[i + 1], "--", 2) == 0)
            return fail(out, SNAP_CLI_ERR_MISSING_VALUE, arg);
        *slot = argv[++i];
    }
    return out->command;
}

int snap_url_accept(double now, double *last)
{
    if (!last)
        return 0;
    if (*last >= 0 && now >= *last && now - *last < SNAP_URL_MIN_INTERVAL)
        return 0;
    *last = now;
    return 1;
}

SnapUrlAction snap_url_action(const char *url, const char *scheme)
{
    if (!url || !scheme || !scheme[0])
        return SNAP_URL_UNKNOWN;
    size_t n = strlen(scheme);
    for (size_t i = 0; i < n; i++) {
        if (!url[i] || tolower((unsigned char)url[i]) != tolower((unsigned char)scheme[i]))
            return SNAP_URL_UNKNOWN;
    }
    if (strncmp(url + n, "://", 3) != 0)
        return SNAP_URL_UNKNOWN;
    const char *host = url + n + 3;
    static const char kReceipt[] = "receipt";
    size_t len = sizeof(kReceipt) - 1;
    for (size_t i = 0; i < len; i++) {
        if (tolower((unsigned char)host[i]) != kReceipt[i])
            return SNAP_URL_UNKNOWN;
    }
    char next = host[len];
    if (next == '\0' || next == '?' || next == '#' || (next == '/' && (host[len + 1] == '\0' ||
                                                                    host[len + 1] == '?' || host[len + 1] == '#')))
        return SNAP_URL_RECEIPT;
    return SNAP_URL_UNKNOWN;
}
