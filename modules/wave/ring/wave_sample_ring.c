// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "wave_sample_ring.h"

void wave_sample_ring_init(WaveSampleRing *q)
{
    atomic_init(&q->head, 0);
    atomic_init(&q->tail, 0);
    atomic_init(&q->dropped, 0);
}

size_t wave_sample_ring_push(WaveSampleRing *q, const float *samples, size_t n)
{
    size_t head = atomic_load_explicit(&q->head, memory_order_relaxed);
    size_t tail = atomic_load_explicit(&q->tail, memory_order_acquire);
    size_t space = WAVE_SAMPLE_RING_CAPACITY - (head - tail);
    size_t count = n < space ? n : space;
    size_t i;

    for (i = 0; i < count; i++)
        q->slots[(head + i) & (WAVE_SAMPLE_RING_CAPACITY - 1)] = samples[i];
    atomic_store_explicit(&q->head, head + count, memory_order_release);
    if (count < n)
        atomic_fetch_add_explicit(&q->dropped, (unsigned long)(n - count), memory_order_relaxed);
    return count;
}

size_t wave_sample_ring_pop(WaveSampleRing *q, float *out, size_t cap)
{
    size_t tail = atomic_load_explicit(&q->tail, memory_order_relaxed);
    size_t head = atomic_load_explicit(&q->head, memory_order_acquire);
    size_t avail = head - tail;
    size_t count = cap < avail ? cap : avail;
    size_t i;

    for (i = 0; i < count; i++)
        out[i] = q->slots[(tail + i) & (WAVE_SAMPLE_RING_CAPACITY - 1)];
    atomic_store_explicit(&q->tail, tail + count, memory_order_release);
    return count;
}

void wave_sample_ring_skip(WaveSampleRing *q)
{
    size_t head = atomic_load_explicit(&q->head, memory_order_acquire);
    atomic_store_explicit(&q->tail, head, memory_order_release);
}

unsigned long wave_sample_ring_dropped(const WaveSampleRing *q)
{
    return atomic_load_explicit(&((WaveSampleRing *)q)->dropped, memory_order_relaxed);
}
