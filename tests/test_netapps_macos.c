// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "pulse_netapps.h"
#include "test_util.h"

#include <unistd.h>

int main(void)
{
    const PulseNetAppSource *src = pulse_netapps_source();
    PulseNetAppCounters buf[PULSE_NETAPPS_MAX];
    long n;
    int started;
    uint64_t t0, t1;

    CHECK(src != NULL);
    CHECK(src->list != NULL && src->monotonic_ns != NULL);

    /* Not started: unavailable. */
    CHECK(src->list(src->ctx, buf, PULSE_NETAPPS_MAX) == -1);

    t0 = src->monotonic_ns(src->ctx);
    started = pulse_netapps_start();
    CHECK(pulse_netapps_start() == started);   /* idempotent */
    usleep(300000);
    n = src->list(src->ctx, buf, PULSE_NETAPPS_MAX);
    if (started) {
        long i;
        CHECK(n >= 0 && n <= PULSE_NETAPPS_MAX);
        for (i = 0; i < n; i++)
            CHECK(buf[i].key_pid > 0);
        fprintf(stderr, "netapps: %ld apps\n", n);
    } else {
        CHECK(n == -1);
        fprintf(stderr, "netapps: NetworkStatistics unavailable\n");
    }
    /* Capacity smaller than the app count must not overflow. */
    n = src->list(src->ctx, buf, 1);
    CHECK(n <= 1);

    pulse_netapps_stop();
    pulse_netapps_stop();                      /* idempotent */
    CHECK(src->list(src->ctx, buf, PULSE_NETAPPS_MAX) == -1);

    /* Restart after stop works the same way. */
    CHECK(pulse_netapps_start() == started);
    pulse_netapps_stop();

    t1 = src->monotonic_ns(src->ctx);
    CHECK(t1 >= t0);
    return TEST_RESULT();
}
