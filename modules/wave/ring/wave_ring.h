// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/*
 * Single-producer / single-consumer ring of WaveBin. No OS headers, no
 * allocation, no locks: the producer is the real-time audio thread, the
 * consumer the UI thread. Exactly one thread may push and one may pop.
 */
#ifndef TMT_WAVE_RING_H
#define TMT_WAVE_RING_H

#include <stdatomic.h>
#include <stddef.h>

#include "wave_bins.h"

#ifdef __cplusplus
extern "C" {
#endif

#define WAVE_RING_CAPACITY 256u   /* power of two */

typedef struct {
    WaveBin slots[WAVE_RING_CAPACITY];
    atomic_size_t head;   /* next write, owned by the producer */
    atomic_size_t tail;   /* next read, owned by the consumer */
    atomic_ulong dropped;
} WaveRing;

/* Only while neither side is running. A new producer may take over after the
 * old one stopped (happens-before through the caller), without re-init. */
void wave_ring_init(WaveRing *q);
size_t wave_ring_push(WaveRing *q, const WaveBin *bins, size_t n);
size_t wave_ring_pop(WaveRing *q, WaveBin *out, size_t cap);
/* Consumer only: discard everything queued (tail = head). Also brings a
 * tail that ended up outside [head - capacity, head] back in range. */
void wave_ring_skip(WaveRing *q);
/* Producer position and consumer position, for diagnostics. */
size_t wave_ring_head(const WaveRing *q);
size_t wave_ring_tail(const WaveRing *q);
unsigned long wave_ring_dropped(const WaveRing *q);

#ifdef __cplusplus
}
#endif

#endif
