// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "tray_text.h"
#include "test_util.h"

int main(void)
{
    char out[PULSE_TRAY_TOOLTIP_MAX];
    PulseTrayText t = { "CPU", "46%", "MEM", "58%", "13 KB/s", "237 KB/s", 1, 1, 1, "60\xC2\xB0", 0 };

    pulse_tray_tooltip(&t, out, sizeof(out));
    CHECK_STR(out, "CPU 46% | MEM 58%\n\xE2\x86\x91" "13 KB/s \xE2\x86\x93" "237 KB/s");

    t.show_network = 0;
    pulse_tray_tooltip(&t, out, sizeof(out));
    CHECK_STR(out, "CPU 46% | MEM 58%");

    /* Temperature follows memory; it is the first part when CPU and memory are hidden. */
    t.show_temperature = 1;
    pulse_tray_tooltip(&t, out, sizeof(out));
    CHECK_STR(out, "CPU 46% | MEM 58% | 60\xC2\xB0");
    t.show_cpu = 0;
    t.show_memory = 0;
    pulse_tray_tooltip(&t, out, sizeof(out));
    CHECK_STR(out, "60\xC2\xB0");
    t.show_cpu = 1;
    t.show_memory = 1;
    t.show_temperature = 0;

    t.show_cpu = 0;
    pulse_tray_tooltip(&t, out, sizeof(out));
    CHECK_STR(out, "MEM 58%");

    t.show_memory = 0;
    t.show_network = 1;
    pulse_tray_tooltip(&t, out, sizeof(out));
    CHECK_STR(out, "\xE2\x86\x91" "13 KB/s \xE2\x86\x93" "237 KB/s");

    /* Nothing shown: empty string, the host falls back to the app name. */
    t.show_network = 0;
    pulse_tray_tooltip(&t, out, sizeof(out));
    CHECK_STR(out, "");

    /* Truncation never splits a UTF-8 sequence. */
    {
        char s[] = "ab\xE2\x86\x91";      /* "ab↑" = 5 bytes */
        CHECK(pulse_utf8_truncate(s, 4) == 2);
        CHECK_STR(s, "ab");
        char v[] = "M\xE1\xBB\x99t";      /* "Một" */
        CHECK(pulse_utf8_truncate(v, 10) == 5);
        CHECK_STR(v, "M\xE1\xBB\x99t");
    }

    /* A tiny buffer yields a valid, NUL-terminated prefix. */
    {
        char small[6];
        t.show_cpu = 1;
        t.show_memory = 1;
        pulse_tray_tooltip(&t, small, sizeof(small));
        CHECK_STR(small, "CPU 4");
    }

    return TEST_RESULT();
}
