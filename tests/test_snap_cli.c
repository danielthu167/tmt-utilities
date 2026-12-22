// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "snap_cli.h"
#include "test_util.h"

#define ARGC(a) ((int)(sizeof(a) / sizeof((a)[0])))

int main(void)
{
    SnapCliOptions o;

    /* Ordinary launches start the app. */
    const char *none[] = { "TMT Snap" };
    CHECK(snap_cli_parse(ARGC(none), none, &o) == SNAP_CLI_NONE);
    const char *finder[] = { "TMT Snap", "-NSDocumentRevisionsDebugMode", "YES" };
    CHECK(snap_cli_parse(ARGC(finder), finder, &o) == SNAP_CLI_NONE);
    const char *reset[] = { "TMT Snap", "--tmt-reset" };
    CHECK(snap_cli_parse(ARGC(reset), reset, &o) == SNAP_CLI_NONE);
    CHECK(snap_cli_parse(ARGC(none), none, NULL) == SNAP_CLI_NONE);
    CHECK(snap_cli_parse(0, NULL, &o) == SNAP_CLI_NONE);

    /* Help. */
    const char *help[] = { "TMT Snap", "help" };
    CHECK(snap_cli_parse(ARGC(help), help, &o) == SNAP_CLI_HELP);
    const char *dash[] = { "TMT Snap", "--help" };
    CHECK(snap_cli_parse(ARGC(dash), dash, &o) == SNAP_CLI_HELP);
    const char *sub[] = { "TMT Snap", "receipt", "-h" };
    CHECK(snap_cli_parse(ARGC(sub), sub, &o) == SNAP_CLI_HELP);

    /* receipt: defaults are the clipboard in, the Desktop out, no copy. */
    const char *bare[] = { "TMT Snap", "receipt" };
    CHECK(snap_cli_parse(ARGC(bare), bare, &o) == SNAP_CLI_RECEIPT);
    CHECK(o.in_path == NULL && o.out_path == NULL && o.copy == 0 && o.error == SNAP_CLI_ERR_NONE);

    const char *full[] = { "TMT Snap", "receipt", "--in", "bill.png", "--out", "/tmp/x.png", "--copy" };
    CHECK(snap_cli_parse(ARGC(full), full, &o) == SNAP_CLI_RECEIPT);
    CHECK_STR(o.in_path, "bill.png");
    CHECK_STR(o.out_path, "/tmp/x.png");
    CHECK(o.copy == 1);

    /* Errors name the argument. */
    const char *unknown[] = { "TMT Snap", "receipt", "--zip" };
    CHECK(snap_cli_parse(ARGC(unknown), unknown, &o) == SNAP_CLI_ERROR);
    CHECK(o.error == SNAP_CLI_ERR_UNKNOWN_OPTION);
    CHECK_STR(o.error_arg, "--zip");
    const char *missing[] = { "TMT Snap", "receipt", "--out" };
    CHECK(snap_cli_parse(ARGC(missing), missing, &o) == SNAP_CLI_ERROR);
    CHECK(o.error == SNAP_CLI_ERR_MISSING_VALUE);
    CHECK_STR(o.error_arg, "--out");
    const char *empty[] = { "TMT Snap", "receipt", "--in", "" };
    CHECK(snap_cli_parse(ARGC(empty), empty, &o) == SNAP_CLI_ERROR);
    CHECK(o.error == SNAP_CLI_ERR_MISSING_VALUE);
    const char *twice[] = { "TMT Snap", "receipt", "--in", "a.png", "--in", "b.png" };
    CHECK(snap_cli_parse(ARGC(twice), twice, &o) == SNAP_CLI_ERROR);
    CHECK(o.error == SNAP_CLI_ERR_DUPLICATE);
    const char *optval[] = { "TMT Snap", "receipt", "--in", "--copy" };
    CHECK(snap_cli_parse(ARGC(optval), optval, &o) == SNAP_CLI_ERROR);
    CHECK(o.error == SNAP_CLI_ERR_MISSING_VALUE);
    CHECK_STR(o.error_arg, "--in");
    const char *stray[] ={ "TMT Snap", "receipt", "bill.png" };
    CHECK(snap_cli_parse(ARGC(stray), stray, &o) == SNAP_CLI_ERROR);
    CHECK(o.error == SNAP_CLI_ERR_UNKNOWN_OPTION);

    /* URL actions: only <scheme>://receipt, never data from the URL. */
    CHECK(snap_url_action("tmt-snap://receipt", "tmt-snap") == SNAP_URL_RECEIPT);
    CHECK(snap_url_action("TMT-Snap://Receipt", "tmt-snap") == SNAP_URL_RECEIPT);
    CHECK(snap_url_action("tmt-snap://receipt/", "tmt-snap") == SNAP_URL_RECEIPT);
    CHECK(snap_url_action("tmt-snap://receipt?from=in3d", "tmt-snap") == SNAP_URL_RECEIPT);
    CHECK(snap_url_action("tmt-snap://receipt#x", "tmt-snap") == SNAP_URL_RECEIPT);
    CHECK(snap_url_action("tmt-snap-beta://receipt", "tmt-snap-beta") == SNAP_URL_RECEIPT);
    CHECK(snap_url_action("tmt-snap-beta://receipt", "tmt-snap") == SNAP_URL_UNKNOWN);
    CHECK(snap_url_action("tmt-snap://receipt", "tmt-snap-beta") == SNAP_URL_UNKNOWN);
    CHECK(snap_url_action("tmt-snap://receipts", "tmt-snap") == SNAP_URL_UNKNOWN);
    CHECK(snap_url_action("tmt-snap://receipt/../x", "tmt-snap") == SNAP_URL_UNKNOWN);
    CHECK(snap_url_action("tmt-snap://capture", "tmt-snap") == SNAP_URL_UNKNOWN);
    CHECK(snap_url_action("tmt-snap:receipt", "tmt-snap") == SNAP_URL_UNKNOWN);
    CHECK(snap_url_action("https://receipt", "tmt-snap") == SNAP_URL_UNKNOWN);
    CHECK(snap_url_action("tmt-sna", "tmt-snap") == SNAP_URL_UNKNOWN);
    CHECK(snap_url_action(NULL, "tmt-snap") == SNAP_URL_UNKNOWN);
    CHECK(snap_url_action("tmt-snap://receipt", NULL) == SNAP_URL_UNKNOWN);
    CHECK(snap_url_action("tmt-snap://receipt", "") == SNAP_URL_UNKNOWN);

    /* A page opening the link in a loop: one run per SNAP_URL_MIN_INTERVAL. */
    double last = -1;
    CHECK(snap_url_accept(100.0, &last) == 1);
    CHECK_NEAR(last, 100.0, 1e-9);
    CHECK(snap_url_accept(100.2, &last) == 0);
    CHECK(snap_url_accept(101.9, &last) == 0);
    CHECK_NEAR(last, 100.0, 1e-9);
    CHECK(snap_url_accept(102.0, &last) == 1);
    CHECK(snap_url_accept(50.0, &last) == 1);   /* clock went back (reboot): never stuck */
    CHECK(snap_url_accept(1.0, NULL) == 0);
    return TEST_RESULT();
}
