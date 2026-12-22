// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "net_accum.h"
#include "test_util.h"

int main(void)
{
    PulseNetAccumulator acc;
    PulseIfCounters sample[2];

    pulse_net_accum_init(&acc);

    /* First sample: baseline only, nothing accumulated. */
    sample[0] = (PulseIfCounters){ 4, 1000, 100 };
    pulse_net_accum_update(&acc, sample, 1);
    CHECK(acc.rx_total == 0 && acc.tx_total == 0);

    /* Existing interface grows: its delta is accumulated. */
    sample[0] = (PulseIfCounters){ 4, 1500, 150 };
    pulse_net_accum_update(&acc, sample, 1);
    CHECK(acc.rx_total == 500 && acc.tx_total == 50);

    /* A new interface joins with a large lifetime counter: no spike. */
    sample[0] = (PulseIfCounters){ 4, 1600, 160 };
    sample[1] = (PulseIfCounters){ 9, 10000000000ull, 5000000000ull };
    pulse_net_accum_update(&acc, sample, 2);
    CHECK(acc.rx_total == 600 && acc.tx_total == 60);

    /* The joined interface now contributes its own delta. */
    sample[0] = (PulseIfCounters){ 4, 1600, 160 };
    sample[1] = (PulseIfCounters){ 9, 10000000100ull, 5000000010ull };
    pulse_net_accum_update(&acc, sample, 2);
    CHECK(acc.rx_total == 700 && acc.tx_total == 70);

    /* An interface leaves: totals never go backwards. */
    sample[0] = (PulseIfCounters){ 9, 10000000200ull, 5000000020ull };
    pulse_net_accum_update(&acc, sample, 1);
    CHECK(acc.rx_total == 800 && acc.tx_total == 80);

    /* A counter reset (value lower than before) contributes nothing. */
    sample[0] = (PulseIfCounters){ 9, 50, 5 };
    pulse_net_accum_update(&acc, sample, 1);
    CHECK(acc.rx_total == 800 && acc.tx_total == 80);
    sample[0] = (PulseIfCounters){ 9, 80, 9 };
    pulse_net_accum_update(&acc, sample, 1);
    CHECK(acc.rx_total == 830 && acc.tx_total == 84);

    /* More interfaces than capacity: extra ones are ignored, no overflow. */
    {
        PulseIfCounters many[PULSE_NET_MAX_INTERFACES + 8];
        size_t i;
        for (i = 0; i < PULSE_NET_MAX_INTERFACES + 8; i++)
            many[i] = (PulseIfCounters){ (uint32_t)(100 + i), 1, 1 };
        pulse_net_accum_update(&acc, many, PULSE_NET_MAX_INTERFACES + 8);
        CHECK(acc.count == PULSE_NET_MAX_INTERFACES);
    }

    return TEST_RESULT();
}
