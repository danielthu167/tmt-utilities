// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "askpass_wire.h"
#include "test_util.h"
#include <string.h>

static void test_u32(void)
{
    unsigned char b[4];
    askpass_wire_put_u32le(b, 0x01020304u);
    CHECK(b[0] == 4 && b[1] == 3 && b[2] == 2 && b[3] == 1);
    CHECK(askpass_wire_get_u32le(b) == 0x01020304u);
}

static void test_len(void)
{
    CHECK(askpass_wire_len_ok(0));
    CHECK(askpass_wire_len_ok(4096));
    CHECK(!askpass_wire_len_ok(4097));
    CHECK(!askpass_wire_len_ok(0xffffffffu));
}

static void test_token(void)
{
    CHECK(askpass_wire_token_equal("abcd", "abcd", 4));
    CHECK(!askpass_wire_token_equal("abcd", "abce", 4));
    CHECK(!askpass_wire_token_equal("abcd", "abc", 3));
    CHECK(!askpass_wire_token_equal("abcd", "abcde", 5));
    CHECK(!askpass_wire_token_equal("abcd", "", 0));
}

static void test_reply_header(void)
{
    unsigned char h[ASKPASS_WIRE_REPLY_HDR];
    askpass_wire_reply_header(h, 1, 7);
    CHECK(h[0] == 1 && askpass_wire_get_u32le(h + 1) == 7);
    askpass_wire_reply_header(h, 0, 7);
    CHECK(h[0] == 0 && askpass_wire_get_u32le(h + 1) == 0);
}

static void test_frame(void)
{
    unsigned char f[4 + 4097];
    const unsigned char *body = NULL;
    uint32_t len = 0;
    askpass_wire_put_u32le(f, 2);
    f[4] = 'h';
    f[5] = 'i';
    CHECK(askpass_wire_parse_frame(f, 6, &body, &len) == 1 && len == 2 && body == f + 4);
    CHECK(askpass_wire_parse_frame(f, 3, &body, &len) == 0);   /* truncated header */
    CHECK(askpass_wire_parse_frame(f, 5, &body, &len) == 0);   /* truncated body */
    askpass_wire_put_u32le(f, 4096);
    CHECK(askpass_wire_parse_frame(f, 4 + 4096, &body, &len) == 1 && len == 4096);
    CHECK(askpass_wire_parse_frame(f, 4 + 4095, &body, &len) == 0);
    askpass_wire_put_u32le(f, 4097);
    CHECK(askpass_wire_parse_frame(f, 4, &body, &len) == -1);   /* rejected from the header alone */
}

int main(void)
{
    test_u32();
    test_len();
    test_frame();
    test_token();
    test_reply_header();
    return TEST_RESULT();
}
