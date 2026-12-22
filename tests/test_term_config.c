// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "term_config.h"
#include "test_util.h"

int main(void)
{
    TermSerialConfig c;
    char buf[64];

    term_config_default(&c);
    CHECK(term_config_summary(&c, buf, sizeof buf) == 0);
    CHECK_STR(buf, "115200 8N1");

    {
        TermSerialConfig c2 = { 9600, 7, TERM_PARITY_EVEN, 2, TERM_FLOW_RTSCTS };
        CHECK(term_config_summary(&c2, buf, sizeof buf) == 0);
        CHECK_STR(buf, "9600 7E2 RTS/CTS");
    }

    {
        TermSerialConfig c3 = { 9600, 8, TERM_PARITY_NONE, 1, TERM_FLOW_XONXOFF };
        CHECK(term_config_summary(&c3, buf, sizeof buf) == 0);
        CHECK_STR(buf, "9600 8N1 XON/XOFF");
    }

    CHECK(term_config_summary(&c, buf, 3) == -1);

    {
        TermSerialConfig bad = c;
        bad.data_bits = 9;
        CHECK(term_config_valid(&bad) == 0);
    }
    {
        TermSerialConfig bad = c;
        bad.stop_bits = 3;
        CHECK(term_config_valid(&bad) == 0);
    }
    {
        TermSerialConfig bad = c;
        bad.baud = 0;
        CHECK(term_config_valid(&bad) == 0);
    }
    CHECK(term_config_valid(&c) == 1);

    CHECK(term_baud_is_standard(115200) == 1);
    CHECK(term_baud_is_standard(250000) == 0);

    CHECK(term_baud_preset(0) == 300);
    CHECK(term_baud_preset(8) == 115200);
    CHECK(term_baud_preset(TERM_BAUD_PRESET_COUNT - 1) == 921600);
    CHECK(term_baud_preset(TERM_BAUD_PRESET_COUNT) == 0);
    CHECK(term_baud_preset(12) == 0);

    return TEST_RESULT();
}
