// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "wave_sample_ring.h"
#include "test_util.h"

int main(void)
{
    static WaveSampleRing q;
    float in[WAVE_SAMPLE_RING_CAPACITY + 8];
    float out[WAVE_SAMPLE_RING_CAPACITY + 8];
    size_t i;

    for (i = 0; i < WAVE_SAMPLE_RING_CAPACITY + 8; i++)
        in[i] = (float)i - 4096.0f;

    wave_sample_ring_init(&q);
    CHECK(wave_sample_ring_pop(&q, out, 4) == 0);

    CHECK(wave_sample_ring_push(&q, in, 3) == 3);
    CHECK(wave_sample_ring_pop(&q, out, 2) == 2);
    CHECK(out[0] == in[0] && out[1] == in[1]);
    CHECK(wave_sample_ring_pop(&q, out, 8) == 1);
    CHECK(out[0] == in[2]);

    /* fill to capacity across the wrap point, overflow is dropped */
    CHECK(wave_sample_ring_push(&q, in, WAVE_SAMPLE_RING_CAPACITY + 8) == WAVE_SAMPLE_RING_CAPACITY);
    CHECK(wave_sample_ring_dropped(&q) == 8);
    CHECK(wave_sample_ring_pop(&q, out, WAVE_SAMPLE_RING_CAPACITY + 8) == WAVE_SAMPLE_RING_CAPACITY);
    CHECK(out[WAVE_SAMPLE_RING_CAPACITY - 1] == in[WAVE_SAMPLE_RING_CAPACITY - 1]);
    CHECK(wave_sample_ring_pop(&q, out, 1) == 0);

    /* skip discards what is queued, including a tail left out of range */
    CHECK(wave_sample_ring_push(&q, in, 5) == 5);
    wave_sample_ring_skip(&q);
    CHECK(wave_sample_ring_pop(&q, out, 8) == 0);
    atomic_store(&q.tail, atomic_load(&q.head) + 1000);
    wave_sample_ring_skip(&q);
    CHECK(wave_sample_ring_push(&q, in, 3) == 3);
    CHECK(wave_sample_ring_pop(&q, out, 8) == 3);
    return TEST_RESULT();
}
