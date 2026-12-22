// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/*
 * Snap's command line and URL actions, parsed without OS headers. The app runs
 * the command line before any window or hotkey (main), and the URL through the
 * running app; both end in the same receipt render.
 *
 *   TMT Snap receipt [--in FILE] [--out FILE] [--copy]
 *   TMT Snap help
 *   <scheme>://receipt        frame the clipboard image, save it and copy it
 */
#ifndef TMT_SNAP_CLI_H
#define TMT_SNAP_CLI_H

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    SNAP_CLI_NONE = 0,   /* not a command line call: start the app */
    SNAP_CLI_RECEIPT,    /* frame an image as a receipt */
    SNAP_CLI_HELP,       /* print usage, exit 0 */
    SNAP_CLI_ERROR       /* bad arguments: print error + usage, exit 2 */
} SnapCliCommand;

typedef enum {
    SNAP_CLI_ERR_NONE = 0,
    SNAP_CLI_ERR_UNKNOWN_OPTION,
    SNAP_CLI_ERR_MISSING_VALUE,
    SNAP_CLI_ERR_DUPLICATE
} SnapCliError;

typedef struct {
    SnapCliCommand command;
    const char *in_path;    /* NULL: the clipboard image */
    const char *out_path;   /* NULL: a new screenshot name on the Desktop */
    int copy;               /* 1: also put the result on the clipboard */
    SnapCliError error;
    const char *error_arg;  /* the argument the error is about (borrowed from argv) */
} SnapCliOptions;

/* Exit codes of a command line call. */
enum { SNAP_CLI_EXIT_OK = 0, SNAP_CLI_EXIT_FAILED = 1, SNAP_CLI_EXIT_USAGE = 2 };

/* Parses argv (argv[0] is the program). Only a known command in argv[1]
 * ("receipt", "help", "--help", "-h") makes a command line call; anything else,
 * such as no arguments or the options macOS passes to a launched app, gives
 * SNAP_CLI_NONE. Fills *out and returns its command; NULL out gives NONE. */
SnapCliCommand snap_cli_parse(int argc, const char *const *argv, SnapCliOptions *out);

typedef enum {
    SNAP_URL_UNKNOWN = 0,
    SNAP_URL_RECEIPT     /* <scheme>://receipt: frame the clipboard image */
} SnapUrlAction;

/* Action of url for this app's scheme (case-insensitive, no "://"). A query or
 * fragment is ignored: the action never takes data from the URL. */
SnapUrlAction snap_url_action(const char *url, const char *scheme);

/* Seconds a receipt URL is ignored after the last one it accepted: a web page opening the link in
 * a loop gets one picture, not a Desktop full of files. */
#define SNAP_URL_MIN_INTERVAL 2.0

/* 1 when a URL arriving at now (monotonic seconds) may run, and *last becomes now; 0 while
 * within SNAP_URL_MIN_INTERVAL of *last. *last < 0 means none yet. NULL last gives 0. */
int snap_url_accept(double now, double *last);

#ifdef __cplusplus
}
#endif

#endif
