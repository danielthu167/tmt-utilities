// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "wave_beat.h"
#include "test_util.h"

#define WINDOW_MS (1024.0f * 1000.0f / 48000.0f)   /* ~21.3 ms, one FFT window at 48 kHz */

/* Feeds `duration_ms` of audio windows where the bass bands spike for one window every
 * `period_ms` (0 = never) over a quiet floor. Returns the onset count; the gap between
 * consecutive onsets is tracked in *min_gap_ms (left untouched if fewer than two onsets). */
static unsigned feed(WaveBeat *b, float period_ms, float duration_ms, float *min_gap_ms)
{
    float env[WAVE_SPECTRUM_BANDS];
    float t = 0.0f, next_hit = 0.0f, last_onset = -1.0f;
    unsigned onsets = 0, i;

    while (t < duration_ms) {
        int hit = period_ms > 0.0f && t >= next_hit;
        if (hit)
            next_hit += period_ms;
        for (i = 0; i < WAVE_SPECTRUM_BANDS; i++)
            env[i] = period_ms > 0.0f ? (hit && i < 8 ? 0.9f : 0.1f) : 0.0f;
        if (wave_beat_push(b, env, WINDOW_MS)) {
            if (last_onset >= 0.0f && min_gap_ms && t - last_onset < *min_gap_ms)
                *min_gap_ms = t - last_onset;
            last_onset = t;
            onsets++;
        }
        t += WINDOW_MS;
    }
    return onsets;
}

int main(void)
{
    WaveBeat b;
    float gap;

    /* 1. silence: no onset, bpm unknown */
    wave_beat_init(&b);
    CHECK(feed(&b, 0.0f, 5000.0f, NULL) == 0);
    CHECK(wave_beat_bpm(&b) == 0);

    /* 2. 120 BPM impulse train */
    wave_beat_init(&b);
    CHECK(feed(&b, 500.0f, 6000.0f, NULL) >= 8);
    CHECK_NEAR(wave_beat_bpm(&b), 120, 2);
    CHECK(wave_beat_energy(&b) > 0.0f);

    /* 3. refractory: a 150 ms train never yields onsets closer than 250 ms */
    wave_beat_init(&b);
    gap = 1e9f;
    CHECK(feed(&b, 150.0f, 4000.0f, &gap) >= 2);
    CHECK(gap >= 250.0f);

    /* 4. beats then 5 s of silent windows: bpm drops back to unknown */
    wave_beat_init(&b);
    feed(&b, 500.0f, 6000.0f, NULL);
    CHECK(wave_beat_bpm(&b) != 0);
    feed(&b, 0.0f, 5000.0f, NULL);
    CHECK(wave_beat_bpm(&b) == 0);

    /* 5. 150 BPM */
    wave_beat_init(&b);
    feed(&b, 400.0f, 6000.0f, NULL);
    CHECK_NEAR(wave_beat_bpm(&b), 150, 3);

    /* 6. beats then 5 s with no audio windows at all (capture idle): idle time still expires bpm */
    wave_beat_init(&b);
    feed(&b, 500.0f, 6000.0f, NULL);
    CHECK(wave_beat_bpm(&b) != 0);
    wave_beat_idle(&b, 2500.0f);
    wave_beat_idle(&b, 2500.0f);
    CHECK(wave_beat_bpm(&b) == 0);

    /* 7. warm-up: the very first loud window is not an onset */
    {
        float env[WAVE_SPECTRUM_BANDS];
        unsigned i;
        for (i = 0; i < WAVE_SPECTRUM_BANDS; i++)
            env[i] = 0.9f;
        wave_beat_init(&b);
        CHECK(wave_beat_push(&b, env, WINDOW_MS) == 0);
    }

    /* 8. steady 120 BPM: stable, and phase steps by one per onset once bpm is known */
    {
        float env[WAVE_SPECTRUM_BANDS];
        float t = 0.0f, next_hit = 0.0f;
        unsigned i, last_phase = 99, steps = 0, bad = 0;
        wave_beat_init(&b);
        CHECK(wave_beat_phase(&b) == 0);
        CHECK(!wave_beat_stable(&b));
        while (t < 8000.0f) {
            int hit = t >= next_hit;
            if (hit)
                next_hit += 500.0f;
            for (i = 0; i < WAVE_SPECTRUM_BANDS; i++)
                env[i] = hit && i < 8 ? 0.9f : 0.1f;
            if (wave_beat_push(&b, env, WINDOW_MS) && wave_beat_bpm(&b)) {
                unsigned p = wave_beat_phase(&b);
                CHECK(p < 4);
                if (last_phase != 99 && p != (last_phase + 1) % 4)
                    bad++;
                last_phase = p;
                steps++;
            }
            t += WINDOW_MS;
        }
        CHECK(steps >= 6);
        CHECK(bad == 0);
        CHECK(wave_beat_stable(&b));

        /* 9. a pause longer than the expiry clears bpm, phase and stability */
        wave_beat_idle(&b, 4100.0f);
        CHECK(wave_beat_bpm(&b) == 0);
        CHECK(wave_beat_phase(&b) == 0);
        CHECK(!wave_beat_stable(&b));
    }

    /* 11. beat clock: with every 3rd kick missing, the phase still steps once per beat
     * (sampled mid-beat), never stalling on the gaps */
    {
        float env[WAVE_SPECTRUM_BANDS];
        float t = 0.0f, next_hit = 0.0f, next_sample = 4250.0f;   /* mid-beat, after lock */
        unsigned i, beat = 0, last_phase = 99, bad = 0, samples = 0;
        wave_beat_init(&b);
        while (t < 12000.0f) {
            int hit = t >= next_hit;
            if (hit) {
                next_hit += 500.0f;
                if (beat++ % 3 == 2)
                    hit = 0;   /* this kick is missing */
            }
            for (i = 0; i < WAVE_SPECTRUM_BANDS; i++)
                env[i] = hit && i < 8 ? 0.9f : 0.1f;
            wave_beat_push(&b, env, WINDOW_MS);
            if (t >= next_sample) {
                next_sample += 500.0f;
                if (wave_beat_bpm(&b)) {
                    unsigned p = wave_beat_phase(&b);
                    if (last_phase != 99 && p != (last_phase + 1) % 4)
                        bad++;
                    last_phase = p;
                    samples++;
                }
            }
            t += WINDOW_MS;
        }
        CHECK(samples >= 10);
        CHECK(bad == 0);
    }

    /* 10. jittery intervals (alternating 350/650 ms): tempo is not stable */
    {
        float env[WAVE_SPECTRUM_BANDS];
        float t = 0.0f, next_hit = 0.0f;
        unsigned i, k = 0;
        wave_beat_init(&b);
        while (t < 10000.0f) {
            int hit = t >= next_hit;
            if (hit)
                next_hit += (k++ % 2) ? 650.0f : 350.0f;
            for (i = 0; i < WAVE_SPECTRUM_BANDS; i++)
                env[i] = hit && i < 8 ? 0.9f : 0.1f;
            wave_beat_push(&b, env, WINDOW_MS);
            t += WINDOW_MS;
        }
        CHECK(!wave_beat_stable(&b));
    }

    return TEST_RESULT();
}
