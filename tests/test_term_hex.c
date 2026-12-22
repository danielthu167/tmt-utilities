// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "term_hex.h"
#include "test_util.h"
int main(void)
{
    char s[64]; unsigned char b[16];
    CHECK(term_hex_format((const unsigned char *)"He\r", 3, s, sizeof s) == 8); CHECK_STR(s, "48 65 0D");
    CHECK(term_hex_format((const unsigned char *)"He", 2, s, 4) == -1);
    CHECK(term_hex_mixed((const unsigned char *)"ok\r\n", 4, s, sizeof s) > 0); CHECK_STR(s, "ok<0D><0A>");
    CHECK(term_hex_parse("48 65 0d", b, sizeof b) == 3 && b[2] == 0x0D);
    CHECK(term_hex_parse("0x48,0x65", b, sizeof b) == 2 && b[1] == 0x65);
    CHECK(term_hex_parse("486", b, sizeof b) == -1);
    CHECK(term_hex_parse("zz", b, sizeof b) == -1);
    CHECK(term_hex_parse("01 02 03", b, 2) == -1);
    CHECK(term_hex_parse("", b, sizeof b) == 0);
    return TEST_RESULT();
}
