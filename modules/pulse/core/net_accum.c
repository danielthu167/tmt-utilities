// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "net_accum.h"

#include <string.h>

void pulse_net_accum_init(PulseNetAccumulator *acc)
{
    memset(acc, 0, sizeof(*acc));
}

static const PulseIfCounters *find_prev(const PulseNetAccumulator *acc, uint32_t index)
{
    size_t i;
    for (i = 0; i < acc->count; i++) {
        if (acc->prev[i].index == index)
            return &acc->prev[i];
    }
    return NULL;
}

void pulse_net_accum_update(PulseNetAccumulator *acc, const PulseIfCounters *current, size_t count)
{
    size_t i;

    if (count > PULSE_NET_MAX_INTERFACES)
        count = PULSE_NET_MAX_INTERFACES;

    if (acc->has_prev) {
        for (i = 0; i < count; i++) {
            const PulseIfCounters *prev = find_prev(acc, current[i].index);
            if (!prev)
                continue; /* newly joined: baseline only */
            if (current[i].rx_bytes >= prev->rx_bytes)
                acc->rx_total += current[i].rx_bytes - prev->rx_bytes;
            if (current[i].tx_bytes >= prev->tx_bytes)
                acc->tx_total += current[i].tx_bytes - prev->tx_bytes;
        }
    }

    /* n <= 64: a linear lookup beats any structure here. */
    if (count)
        memcpy(acc->prev, current, count * sizeof(*current));
    acc->count = count;
    acc->has_prev = 1;
}
