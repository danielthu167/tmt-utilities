// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "pulse_netinfo.h"
#include "test_util.h"

#include <arpa/inet.h>
#include <string.h>

int main(void)
{
    PulseNetInfo info;
    MonitorResult r = pulse_netinfo_get(&info);

    CHECK(r == MONITOR_OK || r == MONITOR_UNAVAILABLE);

    if (r == MONITOR_OK) {
        struct in_addr addr4;

        CHECK(info.name[0] != '\0');
        CHECK(strnlen(info.name, sizeof(info.name)) < sizeof(info.name));
        CHECK(strnlen(info.ipv4, sizeof(info.ipv4)) < sizeof(info.ipv4));
        CHECK(strnlen(info.ipv6, sizeof(info.ipv6)) < sizeof(info.ipv6));
        if (info.ipv4[0] != '\0')
            CHECK(inet_pton(AF_INET, info.ipv4, &addr4) == 1);
    }

    return TEST_RESULT();
}
