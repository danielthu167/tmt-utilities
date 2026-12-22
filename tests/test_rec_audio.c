// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "rec_audio.h"
#include "test_util.h"

#define CAP 4096u

static void fill(int16_t *buf, uint32_t frames, int16_t value)
{
    uint32_t i;
    for (i = 0; i < frames * REC_AUDIO_CHANNELS; i++)
        buf[i] = value;
}

static int all_equal(const int16_t *buf, uint32_t from, uint32_t to, int16_t value)
{
    uint32_t i;
    for (i = from * REC_AUDIO_CHANNELS; i < to * REC_AUDIO_CHANNELS; i++) {
        if (buf[i] != value)
            return 0;
    }
    return 1;
}

int main(void)
{
    static int16_t store_a[CAP * REC_AUDIO_CHANNELS], store_b[CAP * REC_AUDIO_CHANNELS];
    static int16_t packet[CAP * REC_AUDIO_CHANNELS], out[CAP * REC_AUDIO_CHANNELS];
    RecAudioFifo a, b;
    RecAudioFifo *both[2];
    RecAudioFifo *one[1];
    both[0] = &a;
    both[1] = &b;
    one[0] = &a;

    /* Contiguous packets queue back to back; the mixer reads them in order. */
    rec_audio_fifo_init(&a, store_a, CAP);
    fill(packet, 480, 100);
    CHECK(rec_audio_fifo_push(&a, packet, 480, 0) == 480);
    fill(packet, 480, 200);
    CHECK(rec_audio_fifo_push(&a, packet, 480, 480) == 480);
    CHECK(rec_audio_fifo_end(&a) == 960);
    rec_audio_mix(one, 1, 0, out, 960);
    CHECK(all_equal(out, 0, 480, 100));
    CHECK(all_equal(out, 480, 960, 200));
    CHECK(a.count == 0 && rec_audio_fifo_end(&a) == 960);

    /* Jitter inside the slack is not a gap: the packet is appended where the queue ends. */
    fill(packet, 100, 7);
    CHECK(rec_audio_fifo_push(&a, packet, 100, 960) == 100);
    fill(packet, 100, 8);
    CHECK(rec_audio_fifo_push(&a, packet, 100, 1060 + 50) == 100);
    CHECK(rec_audio_fifo_end(&a) == 1160);
    rec_audio_mix(one, 1, 960, out, 200);
    CHECK(all_equal(out, 0, 100, 7));
    CHECK(all_equal(out, 100, 200, 8));

    /* Nothing queued: the mixer writes silence. */
    fill(out, 64, 55);
    rec_audio_mix(one, 1, 1160, out, 64);
    CHECK(all_equal(out, 0, 64, 0));

    /* A silent source resumes later: the gap stays on the timeline (empty queue jumps). */
    fill(packet, 480, 300);
    CHECK(rec_audio_fifo_push(&a, packet, 480, 48000) == 480);
    CHECK(a.base == 48000);
    rec_audio_mix(one, 1, 47900, out, 300);
    CHECK(all_equal(out, 0, 100, 0));
    CHECK(all_equal(out, 100, 300, 300));
    /* ... and a gap behind queued frames is filled with silence. */
    fill(packet, 100, 400);
    CHECK(rec_audio_fifo_push(&a, packet, 100, 48480 + 2000) == 100);
    CHECK(rec_audio_fifo_end(&a) == 48480 + 2100);
    rec_audio_mix(one, 1, 48200, out, 2380);
    CHECK(all_equal(out, 0, 280, 300));
    CHECK(all_equal(out, 280, 2280, 0));
    CHECK(all_equal(out, 2280, 2380, 400));

    /* Frames captured before the recording started are dropped. */
    rec_audio_fifo_init(&a, store_a, CAP);
    fill(packet, 480, 9);
    CHECK(rec_audio_fifo_push(&a, packet, 480, -80) == 400);
    CHECK(rec_audio_fifo_push(&a, packet, 480, -480) == 0);
    CHECK(a.base == 0 && a.count == 400);

    /* An overlapping packet loses the overlap; one fully inside what is queued is dropped. */
    rec_audio_fifo_init(&a, store_a, CAP);
    fill(packet, 3000, 1);
    CHECK(rec_audio_fifo_push(&a, packet, 3000, 0) == 3000);
    fill(packet, 2000, 2);
    CHECK(rec_audio_fifo_push(&a, packet, 2000, 1500) == 500);
    CHECK(rec_audio_fifo_push(&a, packet, 1000, 100) == 0);
    CHECK(rec_audio_fifo_end(&a) == 3500);

    /* A full queue keeps what fits. */
    CHECK(rec_audio_fifo_push(&a, packet, 2000, 3500) == CAP - 3500);
    CHECK(a.count == CAP);
    /* Frames older than the mix position are dropped, the rest is read across the wrap. */
    rec_audio_mix(one, 1, 3400, out, 200);
    CHECK(all_equal(out, 0, 200, 2));
    fill(packet, 1000, 3);
    CHECK(rec_audio_fifo_push(&a, packet, 1000, CAP) == 1000);   /* wraps around the storage */
    rec_audio_mix(one, 1, CAP - 10, out, 110);
    CHECK(all_equal(out, 0, 10, 2));
    CHECK(all_equal(out, 10, 110, 3));

    /* NULL frames queue silence. */
    rec_audio_fifo_init(&a, store_a, CAP);
    fill(store_a, CAP, 77);
    CHECK(rec_audio_fifo_push(&a, NULL, 200, 0) == 200);
    fill(out, 200, 5);
    rec_audio_mix(one, 1, 0, out, 200);
    CHECK(all_equal(out, 0, 200, 0));

    /* Two sources are summed and saturated; each keeps its own timeline. */
    rec_audio_fifo_init(&a, store_a, CAP);
    rec_audio_fifo_init(&b, store_b, CAP);
    fill(packet, 300, 20000);
    rec_audio_fifo_push(&a, packet, 300, 0);
    fill(packet, 200, 15000);
    rec_audio_fifo_push(&b, packet, 200, 100);
    rec_audio_mix(both, 2, 0, out, 400);
    CHECK(all_equal(out, 0, 100, 20000));
    CHECK(all_equal(out, 100, 300, 32767));
    CHECK(all_equal(out, 300, 400, 0));
    fill(packet, 100, -20000);
    rec_audio_fifo_push(&a, packet, 100, 400);
    rec_audio_fifo_push(&b, packet, 100, 400);
    rec_audio_mix(both, 2, 400, out, 100);
    CHECK(all_equal(out, 0, 100, -32768));

    /* Bad arguments are ignored. */
    rec_audio_fifo_init(&a, NULL, CAP);
    CHECK(rec_audio_fifo_push(&a, packet, 10, 0) == 0);
    rec_audio_mix(one, 1, 0, out, 10);
    CHECK(all_equal(out, 0, 10, 0));
    rec_audio_mix(NULL, 0, 0, out, 10);
    CHECK(rec_audio_fifo_push(NULL, packet, 10, 0) == 0);

    CHECK(rec_audio_frames_from_ticks(10000000, 10000000) == 48000);
    CHECK(rec_audio_frames_from_ticks(5000000, 10000000) == 24000);
    CHECK(rec_audio_frames_from_ticks(0, 10000000) == 0);
    CHECK(rec_audio_frames_from_ticks(1, 0) == 0);
    /* 30 days of a 10 MHz clock. */
    CHECK(rec_audio_frames_from_ticks(30ll * 86400ll * 10000000ll, 10000000) == 30ll * 86400ll * 48000ll);
    return TEST_RESULT();
}
