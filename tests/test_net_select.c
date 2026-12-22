// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "net_accum.h"
#include "net_select.h"
#include "test_util.h"

int main(void)
{
    PulseNetAccumulator acc;
    PulseIfCounters one;

    /* Blocklist: virtual, peer-to-peer and tunnel prefixes. */
    CHECK(pulse_net_name_blocked("en0") == 0);
    CHECK(pulse_net_name_blocked("en13") == 0);
    CHECK(pulse_net_name_blocked("anri0") == 1);
    CHECK(pulse_net_name_blocked("vmenet0") == 1);
    CHECK(pulse_net_name_blocked("feth0") == 1);
    CHECK(pulse_net_name_blocked("utun3") == 1);
    CHECK(pulse_net_name_blocked("bridge100") == 1);
    CHECK(pulse_net_name_blocked("awdl0") == 1);
    CHECK(pulse_net_name_blocked("anpi0") == 1);
    CHECK(pulse_net_name_blocked("lo0") == 1);
    CHECK(pulse_net_name_blocked(NULL) == 1);

    /* Primary known and up: only the primary counts, whatever the filter says. */
    CHECK(pulse_net_counts_interface("en0", 1, "en0", 1) == 1);
    CHECK(pulse_net_counts_interface("en13", 1, "en0", 1) == 0);   /* link-local only adapter */
    CHECK(pulse_net_counts_interface("anri0", 0, "en0", 1) == 0);
    CHECK(pulse_net_counts_interface("vmenet0", 0, "en0", 1) == 0);
    CHECK(pulse_net_counts_interface("feth0", 0, "en0", 1) == 0);
    CHECK(pulse_net_counts_interface("bridge100", 0, "en0", 1) == 0);
    CHECK(pulse_net_counts_interface("en00", 1, "en0", 1) == 0);   /* exact name, not a prefix */
    CHECK(pulse_net_counts_interface("utun3", 0, "utun3", 1) == 1); /* full-tunnel VPN as primary */

    /* No primary (offline / lookup failed) or primary not up: filtered set. */
    CHECK(pulse_net_counts_interface("en0", 1, "", 0) == 1);
    CHECK(pulse_net_counts_interface("en13", 1, NULL, 0) == 1);
    CHECK(pulse_net_counts_interface("anri0", 0, "", 0) == 0);
    CHECK(pulse_net_counts_interface("utun3", 0, "", 0) == 0);
    CHECK(pulse_net_counts_interface("en5", 1, "en0", 0) == 1);
    CHECK(pulse_net_counts_interface("en0", 0, "en0", 0) == 0);
    CHECK(pulse_net_counts_interface(NULL, 1, "en0", 1) == 0);

    /* Primary switch en0 -> en5: the new interface only sets a baseline. */
    pulse_net_accum_init(&acc);
    one = (PulseIfCounters){ 4, 1000, 100 };
    pulse_net_accum_update(&acc, &one, 1);
    one = (PulseIfCounters){ 4, 1500, 150 };
    pulse_net_accum_update(&acc, &one, 1);
    one = (PulseIfCounters){ 9, 8000000000ull, 900000000ull };
    pulse_net_accum_update(&acc, &one, 1);
    CHECK(acc.rx_total == 500 && acc.tx_total == 50);
    one = (PulseIfCounters){ 9, 8000000300ull, 900000030ull };
    pulse_net_accum_update(&acc, &one, 1);
    CHECK(acc.rx_total == 800 && acc.tx_total == 80);

    return TEST_RESULT();
}
