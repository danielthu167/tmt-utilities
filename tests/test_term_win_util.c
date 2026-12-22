// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "term_win_util.h"
#include "test_util.h"

#include <errno.h>

static void cmdline(const char *const argv[], const char *expect)
{
    char buf[128];
    CHECK(term_win_quote_cmdline(argv, buf, sizeof buf) == 0);
    CHECK_STR(buf, expect);
}

int main(void)
{
    /* GetLastError mapping. */
    CHECK(term_win_errno(2) == ENOENT);
    CHECK(term_win_errno(5) == EACCES);
    CHECK(term_win_errno(109) == EPIPE);
    CHECK(term_win_errno(233) == EPIPE);
    CHECK(term_win_errno(87) == EINVAL);
    CHECK(term_win_errno(99999) == EIO);

    /* Command line quoting (MS argv rules). */
    {
        const char *a1[] = { "cmd.exe", "a b", NULL };
        const char *a2[] = { "p", "a\"b", NULL };
        const char *a3[] = { "p", "C:\\x y\\", NULL };
        const char *a4[] = { "p", "", "plain", NULL };
        cmdline(a1, "cmd.exe \"a b\"");
        cmdline(a2, "p \"a\\\"b\"");
        cmdline(a3, "p \"C:\\x y\\\\\"");
        cmdline(a4, "p \"\" plain");
    }

    /* Environment block. */
    {
        char *env[] = { "A=1", "BB=22", NULL };
        char blk[32];
        long n = term_win_env_block(env, blk, sizeof blk);
        CHECK(n == 10);
        CHECK(memcmp(blk, "A=1\0BB=22\0\0", 11) == 0);
        CHECK(term_win_env_block(env, blk, 8) == -ERANGE);
    }

    /* COM path. */
    {
        char p[16];
        CHECK(term_win_com_path("COM3", p, sizeof p) == 0);
        CHECK_STR(p, "\\\\.\\COM3");
        CHECK(term_win_com_path("COM10", p, sizeof p) == 0);
        CHECK_STR(p, "\\\\.\\COM10");
        CHECK(term_win_com_path("\\\\.\\COM12", p, sizeof p) == 0);
        CHECK_STR(p, "\\\\.\\COM12");
        CHECK(term_win_com_path("COM10", p, 6) == -ERANGE);
    }

    /* DCB fields. */
    {
        TermSerialConfig c;
        TermWinDcb d;
        term_config_default(&c);
        CHECK(term_win_dcb_fields(&c, &d) == 0);
        CHECK(d.baud == 115200 && d.byte_size == 8 && d.parity == 0 && d.stop_bits == 0);
        CHECK(d.out_cts == 0 && d.rts_control == 0 && d.out_x == 0 && d.in_x == 0);
        c.data_bits = 7; c.parity = TERM_PARITY_EVEN; c.stop_bits = 2; c.flow = TERM_FLOW_RTSCTS;
        CHECK(term_win_dcb_fields(&c, &d) == 0);
        CHECK(d.byte_size == 7 && d.parity == 2 && d.stop_bits == 2);
        CHECK(d.out_cts == 1 && d.rts_control == 2);
        c.data_bits = 9;
        CHECK(term_win_dcb_fields(&c, &d) == -EINVAL);
    }

    /* Handle table: ids start at 1, never reused while open, full -> EMFILE. */
    {
        TermWinTable t = { 0 };
        int items[TERM_WIN_TABLE_SIZE + 1];
        for (int i = 0; i < TERM_WIN_TABLE_SIZE; i++) CHECK(term_win_table_add(&t, &items[i]) == i + 1);
        CHECK(term_win_table_add(&t, &items[TERM_WIN_TABLE_SIZE]) == -EMFILE);
        CHECK(term_win_table_remove(&t, 3) == &items[2]);
        CHECK(term_win_table_get(&t, 3) == NULL);
        CHECK(term_win_table_add(&t, &items[2]) == TERM_WIN_TABLE_SIZE + 1);
    }

    return TEST_RESULT();
}
