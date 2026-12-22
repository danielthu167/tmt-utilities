// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "format.h"
#include "test_util.h"

static void check_rate(double bps, const char *expected)
{
    char buf[32];
    format_transfer_rate(bps, buf, sizeof(buf));
    CHECK_STR(buf, expected);
}

static void check_bytes(uint64_t bytes, const char *expected)
{
    char buf[32];
    format_bytes(bytes, buf, sizeof(buf));
    CHECK_STR(buf, expected);
}

int main(void)
{
    char buf[32];
    char tiny[4];

    check_rate(0.0, "0 B/s");
    check_rate(980.0, "980 B/s");
    check_rate(999.4, "999 B/s");
    check_rate(999.6, "1 KB/s");                 /* no pointless ".0" */
    check_rate(5.0 * 1024, "5 KB/s");
    check_rate(5.02 * 1024, "5 KB/s");           /* rounds to 5.0 -> "5" */
    check_rate(5.06 * 1024, "5.1 KB/s");
    check_rate(9.96 * 1024, "10 KB/s");          /* rounds past 9.9 */
    check_rate(1229.0, "1.2 KB/s");
    check_rate(1.0 * 1024 * 1024, "1 MB/s");
    check_rate(13.0 * 1024, "13 KB/s");
    check_rate(237.0 * 1024, "237 KB/s");
    check_rate(1.4 * 1024 * 1024, "1.4 MB/s");
    check_rate(120.0 * 1024 * 1024, "120 MB/s");
    check_rate(1.1 * 1024 * 1024 * 1024, "1.1 GB/s");
    check_rate(-5.0, "0 B/s");
    check_rate(NAN, "0 B/s");
    check_rate(INFINITY, "0 B/s");

    format_transfer_rate(123456.0, tiny, sizeof(tiny));
    CHECK(strlen(tiny) == 3);

    format_percent(45.6, buf, sizeof(buf));
    CHECK_STR(buf, "46%");
    format_percent(-3.0, buf, sizeof(buf));
    CHECK_STR(buf, "0%");
    format_percent(150.0, buf, sizeof(buf));
    CHECK_STR(buf, "100%");

    format_temperature(59.6, 1, buf, sizeof(buf));
    CHECK_STR(buf, "60\xC2\xB0");
    format_temperature(59.6, 0, buf, sizeof(buf));
    CHECK_STR(buf, "--\xC2\xB0");
    format_temperature(NAN, 1, buf, sizeof(buf));
    CHECK_STR(buf, "--\xC2\xB0");

    check_bytes(0, "0 B");
    check_bytes(999, "999 B");
    check_bytes(1023, "1 KB");            /* promotion at >= 999.5, same as rates */
    check_bytes(1536, "1.5 KB");
    check_bytes(536870912, "512 MB");
    check_bytes(1288490189, "1.2 GB");
    check_bytes(17179869184ULL, "16 GB");

    format_bytes(0, NULL, 32);            /* NULL buffer: no crash */
    format_bytes(0, buf, 0);              /* size 0: no crash */

    {
        char flag[16];
        char small[8];
        format_country_flag("VN", flag, sizeof(flag));
        CHECK_STR(flag, "\xF0\x9F\x87\xBB\xF0\x9F\x87\xB3");
        format_country_flag("vn", flag, sizeof(flag));
        CHECK_STR(flag, "\xF0\x9F\x87\xBB\xF0\x9F\x87\xB3");
        format_country_flag("AZ", flag, sizeof(flag));
        CHECK_STR(flag, "\xF0\x9F\x87\xA6\xF0\x9F\x87\xBF");
        format_country_flag("V", flag, sizeof(flag));
        CHECK_STR(flag, "");
        format_country_flag("VNM", flag, sizeof(flag));
        CHECK_STR(flag, "");
        format_country_flag("V1", flag, sizeof(flag));
        CHECK_STR(flag, "");
        format_country_flag(NULL, flag, sizeof(flag));
        CHECK_STR(flag, "");
        format_country_flag("VN", small, sizeof(small));
        CHECK_STR(small, "");
    }

    return TEST_RESULT();
}
