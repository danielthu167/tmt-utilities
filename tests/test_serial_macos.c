// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "term_serial.h"
#include "test_util.h"
#include <util.h>
#include <unistd.h>
#include <string.h>

int main(void)
{
    int master, slave;
    char name[128];
    CHECK(openpty(&master, &slave, name, NULL, NULL) == 0);

    TermSerialConfig c;
    term_config_default(&c);

    int h = term_serial_open(name, &c);
    CHECK(h >= 0);

    unsigned char buf[16];
    CHECK(term_serial_read(h, buf, sizeof buf) == 0); /* non-blocking, nothing yet */

    CHECK(write(master, "hi", 2) == 2);
    usleep(20000);
    CHECK(term_serial_read(h, buf, sizeof buf) == 2 && buf[0] == 'h');

    CHECK(term_serial_write(h, (const unsigned char *)"ok", 2) == 2);
    usleep(20000);
    CHECK(read(master, buf, sizeof buf) == 2 && buf[1] == 'k');

    c.data_bits = 9;
    CHECK(term_serial_apply(h, &c) < 0);

    term_serial_close(h);
    close(master);
    close(slave);

    TermPortInfo ports[64];
    int n = term_serial_list(ports, 64);
    CHECK(n >= 0); /* may be 0 on CI */
    for (int i = 0; i < n; i++) {
        CHECK(strncmp(ports[i].path, "/dev/cu.", 8) == 0);
        CHECK(strcmp(ports[i].name, ports[i].path + 8) == 0);
    }

    CHECK(term_serial_open("/dev/does-not-exist", &c) < 0);

    return TEST_RESULT();
}
