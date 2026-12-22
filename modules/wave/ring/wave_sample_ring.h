// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/*
 * Single-producer / single-consumer ring of raw mono audio samples. No OS
 * headers, no allocation, no locks: the producer is the real-time audio
 * thread, the consumer the UI thread. Exactly one thread may push and one
 * may pop. Mirrors wave_ring.h's semantics with float samples instead of
 * WaveBin: on overflow the newest samples are dropped, the oldest queued
 * samples are kept.
 */
#ifndef TMT_WAVE_SAMPLE_RING_H
#define TMT_WAVE_SAMPLE_RING_H

#include <stdatomic.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define WAVE_SAMPLE_RING_CAPACITY 8192u   /* power of two; ~170 ms at 48 kHz */

typedef struct {
    float slots[WAVE_SAMPLE_RING_CAPACITY];
    atomic_size_t head;   /* next write, owned by the producer */
    atomic_size_t tail;   /* next read, owned by the consumer */
    atomic_ulong dropped;
} WaveSampleRing;

/* Only while neither side is running. A new producer may take over after the
 * old one stopped (happens-before through the caller), without re-init. */
void wave_sample_ring_init(WaveSampleRing *q);
size_t wave_sample_ring_push(WaveSampleRing *q, const float *samples, size_t n);
size_t wave_sample_ring_pop(WaveSampleRing *q, float *out, size_t cap);
/* Consumer only: discard everything queued (tail = head), see wave_ring_skip. */
void wave_sample_ring_skip(WaveSampleRing *q);
unsigned long wave_sample_ring_dropped(const WaveSampleRing *q);

#ifdef __cplusplus
}
#endif

#endif
