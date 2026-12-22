// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "wave_ring.h"
#include "test_util.h"

int main(void)
{
    static WaveRing q;
    WaveBin in[WAVE_RING_CAPACITY + 8];
    WaveBin out[WAVE_RING_CAPACITY + 8];
    size_t i;

    for (i = 0; i < WAVE_RING_CAPACITY + 8; i++) {
        in[i].min = -(float)i;
        in[i].max = (float)i;
        in[i].rms = 0.0f;
    }
    wave_ring_init(&q);
    CHECK(wave_ring_pop(&q, out, 4) == 0);

    CHECK(wave_ring_push(&q, in, 3) == 3);
    CHECK(wave_ring_pop(&q, out, 2) == 2);
    CHECK(out[0].max == 0.0f && out[1].max == 1.0f);
    CHECK(wave_ring_pop(&q, out, 8) == 1);
    CHECK(out[0].max == 2.0f);

    /* fill to capacity across the wrap point, overflow is dropped */
    CHECK(wave_ring_push(&q, in, WAVE_RING_CAPACITY + 8) == WAVE_RING_CAPACITY);
    CHECK(wave_ring_dropped(&q) == 8);
    CHECK(wave_ring_pop(&q, out, WAVE_RING_CAPACITY + 8) == WAVE_RING_CAPACITY);
    CHECK(out[WAVE_RING_CAPACITY - 1].max == (float)(WAVE_RING_CAPACITY - 1));
    CHECK(wave_ring_pop(&q, out, 1) == 0);

    /* skip discards what is queued; pushes after it are read normally */
    CHECK(wave_ring_push(&q, in, 5) == 5);
    wave_ring_skip(&q);
    CHECK(wave_ring_head(&q) == wave_ring_tail(&q));
    CHECK(wave_ring_pop(&q, out, 8) == 0);
    CHECK(wave_ring_push(&q, in + 1, 1) == 1);
    CHECK(wave_ring_pop(&q, out, 8) == 1 && out[0].max == 1.0f);

    /* skip repairs a tail left outside [head - capacity, head] */
    atomic_store(&q.tail, wave_ring_head(&q) + 1000);
    wave_ring_skip(&q);
    CHECK(wave_ring_pop(&q, out, 8) == 0);
    CHECK(wave_ring_push(&q, in, 3) == 3);
    CHECK(wave_ring_pop(&q, out, 8) == 3);
    return TEST_RESULT();
}
