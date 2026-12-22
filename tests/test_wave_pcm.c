// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "test_util.h"
#include "wave_pcm.h"
#include "wave_ring.h"
#include "wave_sample_ring.h"
#include "../app/windows/WaveController.h"

#include <stdint.h>

static WaveRing ring;
static WaveSampleRing sample_ring;

static size_t read_bins(WaveBin *out, size_t cap)
{
    return wave_ring_pop(&ring, out, cap);
}

static size_t read_samples(float *out, size_t cap)
{
    return wave_sample_ring_pop(&sample_ring, out, cap);
}

static void test_windows_monitor(void)
{
    WaveBin bins[70] = {{0}};
    float samples[WAVE_SAMPLE_RING_CAPACITY] = {0};
    WaveWatchdog watchdog;
    WaveWatchdogInput input = {1, 0, 0, 1, 0, 0};
    WaveWindowsLevels levels;
    wave_ring_init(&ring);
    wave_sample_ring_init(&sample_ring);
    bins[69].max = 0.75f;
    CHECK(wave_ring_push(&ring, bins, 70) == 70);
    CHECK(wave_sample_ring_push(&sample_ring, samples, WAVE_SAMPLE_RING_CAPACITY) ==
          WAVE_SAMPLE_RING_CAPACITY);
    levels = wave_windows_drain(read_bins, read_samples);
    CHECK(levels.bins == 70);
    CHECK_NEAR(levels.peak, 0.75f, 1e-6);
    CHECK(read_bins(bins, 70) == 0);
    CHECK(read_samples(samples, WAVE_SAMPLE_RING_CAPACITY) == 0);
    /* Repeated 500 ms ticks at common/high mix rates never leave a bin backlog. */
    for (unsigned t = 0; t < 100; t++) {
        CHECK(wave_ring_push(&ring, bins, 70) == 70);
        levels = wave_windows_drain(read_bins, read_samples);
        CHECK(levels.bins == 70);
        CHECK(wave_ring_head(&ring) == wave_ring_tail(&ring));
    }
    CHECK(wave_ring_dropped(&ring) == 0);
    /* The meter's drain keeps the bins (as many as fit) and can leave the samples alone. */
    bins[3].max = 0.5f;
    CHECK(wave_ring_push(&ring, bins, 70) == 70);
    CHECK(wave_sample_ring_push(&sample_ring, samples, 100) == 100);
    {
        WaveBin kept[32];
        levels = wave_windows_drain_into(read_bins, NULL, kept, 32);
        CHECK(levels.bins == 70);
        CHECK_NEAR(levels.peak, 0.75f, 1e-6);
        CHECK_NEAR(kept[3].max, 0.5f, 1e-6);
        CHECK(read_bins(bins, 70) == 0);
        CHECK(read_samples(samples, WAVE_SAMPLE_RING_CAPACITY) == 100);
    }

    wave_watchdog_reset(&watchdog);
    /* WASAPI delivers no packets during idle, but its poll heartbeat is healthy. */
    for (unsigned t = 0; t <= 60000; t += 500) {
        input.io_count++;
        input.now_ns = (uint64_t)t * 1000000ull;
        CHECK(wave_windows_watchdog_tick(&watchdog, &input) == WAVE_WD_NONE);
    }
    /* A real stall still exhausts the bounded recovery budget. */
    for (unsigned r = 0; r <= WAVE_WD_MAX_RESTARTS; r++) {
        input.now_ns += WAVE_WD_STALL_NS;
        CHECK(wave_windows_watchdog_tick(&watchdog, &input) ==
              (r == WAVE_WD_MAX_RESTARTS ? WAVE_WD_GIVE_UP : WAVE_WD_RESTART));
        input.now_ns++;
        CHECK(wave_windows_watchdog_tick(&watchdog, &input) == WAVE_WD_NONE);
    }
    input.io_count++;
    input.now_ns++;
    CHECK(wave_windows_watchdog_tick(&watchdog, &input) == WAVE_WD_NONE);
    CHECK(watchdog.restarts == 0); /* idle heartbeat is also a recovery */

    /* Preserve the shared watchdog's one recovery attempt for silent output. */
    wave_watchdog_reset(&watchdog);
    input.output_running = 1;
    unsigned restarts = 0;
    for (unsigned t = 0; t <= 60000; t += 500) {
        input.io_count++;
        input.now_ns = (uint64_t)t * 1000000ull;
        WaveWatchdogAction action = wave_windows_watchdog_tick(&watchdog, &input);
        restarts += action == WAVE_WD_RESTART;
        CHECK(action != WAVE_WD_GIVE_UP);
    }
    CHECK(restarts == 1);
    /* Audible recovery re-arms silence detection and restores the stall budget. */
    input.silent = 0;
    input.bins = 1;
    input.io_count++;
    input.now_ns++;
    CHECK(wave_windows_watchdog_tick(&watchdog, &input) == WAVE_WD_NONE);
    CHECK(watchdog.restarts == 0);
    CHECK(watchdog.silent_restarted == 0);
}

int main(void)
{
    test_windows_monitor();
    float out[6] = { 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f };
    float f32[] = { -1.0f, 0.0f, 0.5f, 1.0f };
    int16_t s16[] = { INT16_MIN, -16384, 0, INT16_MAX };
    uint8_t s24[] = { 0x00, 0x00, 0x80, 0x00, 0x00, 0xc0,
                      0x00, 0x00, 0x00, 0xff, 0xff, 0x7f };
    int32_t s32[] = { INT32_MIN, -1073741824, 0, INT32_MAX };

    CHECK(wave_pcm_to_float(f32, WAVE_PCM_F32, 4, 0, out) == 4);
    CHECK_NEAR(out[0], -1.0f, 1e-6);
    CHECK_NEAR(out[2], 0.5f, 1e-6);
    CHECK_NEAR(out[3], 1.0f, 1e-6);

    CHECK(wave_pcm_to_float(s16, WAVE_PCM_S16, 4, 0, out) == 4);
    CHECK_NEAR(out[0], -1.0f, 1e-6);
    CHECK_NEAR(out[1], -0.5f, 1e-6);
    CHECK_NEAR(out[2], 0.0f, 1e-6);
    CHECK(out[3] > 0.999f && out[3] < 1.0f);

    CHECK(wave_pcm_to_float(s24, WAVE_PCM_S24, 4, 0, out) == 4);
    CHECK_NEAR(out[0], -1.0f, 1e-6);
    CHECK_NEAR(out[1], -0.5f, 1e-6);
    CHECK_NEAR(out[2], 0.0f, 1e-6);
    CHECK(out[3] > 0.999f && out[3] < 1.0f);

    CHECK(wave_pcm_to_float(s32, WAVE_PCM_S32, 4, 0, out) == 4);
    CHECK_NEAR(out[0], -1.0f, 1e-6);
    CHECK_NEAR(out[1], -0.5f, 1e-6);
    CHECK_NEAR(out[2], 0.0f, 1e-6);
    CHECK_NEAR(out[3], 1.0f, 1e-6);

    CHECK(wave_pcm_to_float(NULL, WAVE_PCM_F32, 6, 1, out) == 6);
    for (size_t i = 0; i < 6; i++)
        CHECK_NEAR(out[i], 0.0f, 1e-6);
    CHECK(wave_pcm_to_float(NULL, WAVE_PCM_F32, 1, 0, out) == 0);
    CHECK(wave_pcm_to_float(f32, WAVE_PCM_F32, 1, 0, NULL) == 0);
    return TEST_RESULT();
}
