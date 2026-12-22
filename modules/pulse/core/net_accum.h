// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/*
 * Per-interface network byte accumulation (no OS headers, no allocation).
 *
 * Summing raw lifetime counters of "currently selected" interfaces breaks
 * whenever the set changes: an interface that comes up adds its whole
 * lifetime count in one tick. Instead, each backend reports per-interface
 * counters keyed by a stable index (macOS ifm_index, Windows InterfaceIndex)
 * and this accumulator adds only the deltas of interfaces present in both
 * consecutive samples. rx_total/tx_total are therefore monotonic.
 */
#ifndef TMT_PULSE_NET_ACCUM_H
#define TMT_PULSE_NET_ACCUM_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define PULSE_NET_MAX_INTERFACES 64

typedef struct {
    uint32_t index;
    uint64_t rx_bytes;
    uint64_t tx_bytes;
} PulseIfCounters;

typedef struct {
    PulseIfCounters prev[PULSE_NET_MAX_INTERFACES];
    size_t count;
    int has_prev;
    uint64_t rx_total;
    uint64_t tx_total;
} PulseNetAccumulator;

void pulse_net_accum_init(PulseNetAccumulator *acc);

/* Adds deltas of interfaces seen in the previous sample; new interfaces only
 * set a baseline, vanished ones are dropped, counter resets add nothing.
 * At most PULSE_NET_MAX_INTERFACES entries of `current` are considered. */
void pulse_net_accum_update(PulseNetAccumulator *acc, const PulseIfCounters *current, size_t count);

#ifdef __cplusplus
}
#endif

#endif
