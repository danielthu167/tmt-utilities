// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "wave_particles.h"
#include "test_util.h"

static void fill(float *levels, WaveColor *colors, float level)
{
    unsigned i;
    for (i = 0; i < WAVE_SPECTRUM_BANDS; i++) {
        WaveColor c = { i % 2 ? 1.0f : 0.0f, 0.0f, i % 2 ? 0.0f : 1.0f, 1.0f };
        levels[i] = level;
        colors[i] = c;
    }
}

int main(void)
{
    WaveParticles ps;
    float levels[WAVE_SPECTRUM_BANDS];
    WaveColor colors[WAVE_SPECTRUM_BANDS];
    unsigned i, quiet_total = 0, loud_total, burst_total;

    /* quiet input never spawns */
    wave_particles_init(&ps, 1u);
    fill(levels, colors, 0.3f);
    for (i = 0; i < 200; i++)
        wave_particles_emit(&ps, levels, colors, 0.0f);
    quiet_total = ps.count;
    CHECK(quiet_total == 0);

    /* loud input spawns; a beat burst spawns more */
    wave_particles_init(&ps, 1u);
    fill(levels, colors, 0.95f);
    for (i = 0; i < 10; i++)
        wave_particles_emit(&ps, levels, colors, 0.0f);
    loud_total = ps.count;
    CHECK(loud_total > 0);

    wave_particles_init(&ps, 1u);
    for (i = 0; i < 10; i++)
        wave_particles_emit(&ps, levels, colors, 1.0f);
    burst_total = ps.count;
    CHECK(burst_total > loud_total);

    /* pool is bounded */
    for (i = 0; i < 1000; i++)
        wave_particles_emit(&ps, levels, colors, 1.0f);
    CHECK(ps.count <= WAVE_PARTICLES_MAX);

    /* colours are blends of neighbouring band colours (red/blue here, never green) */
    for (i = 0; i < ps.count; i++) {
        CHECK(ps.p[i].color.g == 0.0f);
        CHECK(ps.p[i].color.r >= 0.0f && ps.p[i].color.r <= 1.0f);
        CHECK(ps.p[i].color.b >= 0.0f && ps.p[i].color.b <= 1.0f);
    }

    /* particles rise, fade and eventually expire */
    wave_particles_init(&ps, 7u);
    wave_particles_emit(&ps, levels, colors, 1.0f);
    CHECK(ps.count > 0);
    {
        float y0 = ps.p[0].y, fade0 = wave_particle_fade(&ps.p[0]);
        wave_particles_step(&ps, 100.0f);
        CHECK(ps.p[0].y > y0);
        CHECK(wave_particle_fade(&ps.p[0]) < fade0);
    }
    for (i = 0; i < 100; i++)
        wave_particles_step(&ps, 100.0f);   /* 10 s: longer than any lifetime */
    CHECK(ps.count == 0);

    /* balance: a bass-heavy spectrum (loud left, quieter right) still sends a fair share of
     * sparkles to the right half instead of piling up on the left */
    {
        unsigned left = 0, right = 0, b;
        wave_particles_init(&ps, 3u);
        fill(levels, colors, 0.0f);
        for (b = 0; b < WAVE_SPECTRUM_BANDS; b++)
            levels[b] = 1.0f - 0.5f * (float)b / (float)(WAVE_SPECTRUM_BANDS - 1);   /* 1.0 -> 0.5 */
        for (i = 0; i < 40; i++) {
            wave_particles_emit(&ps, levels, colors, i % 4 == 0 ? 1.0f : 0.0f);
            wave_particles_step(&ps, 21.0f);
        }
        for (i = 0; i < ps.count; i++) {
            if (ps.p[i].x < 0.0f)
                left++;
            else
                right++;
        }
        CHECK(left + right > 50);
        CHECK(right * 10 >= left * 6);
    }

    /* each beat burst takes its own colour from the palette; a sparkle keeps its colour */
    {
        float mean[2] = { 0.0f, 0.0f };
        unsigned b, k, n;
        for (b = 0; b < WAVE_SPECTRUM_BANDS; b++) {
            WaveColor c = { (float)b / (float)(WAVE_SPECTRUM_BANDS - 1), 0.0f, 0.0f, 1.0f };
            colors[b] = c;
            levels[b] = 0.9f;
        }
        wave_particles_init(&ps, 11u);
        for (k = 0; k < 2; k++) {
            wave_particles_clear(&ps);
            wave_particles_emit(&ps, levels, colors, 1.0f);
            n = ps.count;
            CHECK(n > 0);
            for (i = 0; i < n; i++)
                mean[k] += ps.p[i].color.r / (float)n;
            if (k == 0) {
                WaveColor before = ps.p[0].color;
                wave_particles_step(&ps, 300.0f);
                CHECK(ps.p[0].color.r == before.r && ps.p[0].color.b == before.b);
            }
        }
        CHECK(fabsf(mean[0] - mean[1]) > 0.05f);
    }

    /* clear empties the pool */
    wave_particles_emit(&ps, levels, colors, 1.0f);
    wave_particles_clear(&ps);
    CHECK(ps.count == 0);

    return TEST_RESULT();
}
