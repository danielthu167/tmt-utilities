// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "wave_particles.h"

#include <math.h>

#define LOUD_LEVEL 0.6f          /* bands above this emit continuously */
#define BURST_REL 0.5f           /* bands at least this loud relative to the loudest join a burst */
#define BASS_BANDS 12u           /* lowest bands: always the loudest, so they emit less */
#define BASS_WEIGHT 0.4f
#define LOUD_RATE 0.35f          /* expected spawns per loud band per row at full level */
#define BURST_RATE 1.6f          /* expected spawns per band per row at full beat strength */
#define DRAG_PER_S 1.6f          /* velocity decays by e^-drag per second */
#define LIFT 0.35f               /* steady upward push, units/s^2: keeps them rising */

static float rnd(WaveParticles *ps)   /* 0..1, xorshift32 */
{
    unsigned x = ps->rng;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    ps->rng = x ? x : 0x9e3779b9u;
    return (float)(ps->rng >> 8) / 16777216.0f;
}

void wave_particles_init(WaveParticles *ps, unsigned seed)
{
    ps->count = 0;
    ps->rng = seed ? seed : 0x9e3779b9u;
}

void wave_particles_clear(WaveParticles *ps)
{
    ps->count = 0;
}

static WaveColor mix(WaveColor a, WaveColor b, float t)
{
    WaveColor c;
    c.r = a.r + (b.r - a.r) * t;
    c.g = a.g + (b.g - a.g) * t;
    c.b = a.b + (b.b - a.b) * t;
    c.a = a.a + (b.a - a.a) * t;
    return c;
}

/* hue: palette index the colour is taken from (== band for steady sparkles, shifted for a
 * beat burst so each burst gets its own colour). */
static void spawn(WaveParticles *ps, unsigned band, unsigned hue, float level,
                  const WaveColor colors[WAVE_SPECTRUM_BANDS], float power)
{
    WaveParticle *p;
    unsigned other;
    float x;

    if (ps->count >= WAVE_PARTICLES_MAX)
        return;
    p = &ps->p[ps->count++];
    x = -1.0f + 2.0f * ((float)band + rnd(ps)) / (float)WAVE_SPECTRUM_BANDS;
    p->x = x;
    p->y = level * 1.2f;
    p->z = 0.0f;
    /* up and outward, a bit toward the camera; stronger sound throws them further */
    p->vy = (0.5f + 0.9f * rnd(ps)) * (0.6f + 0.8f * power);
    p->vx = (rnd(ps) - 0.5f) * 0.8f + x * 0.35f;
    p->vz = (rnd(ps) - 0.3f) * 0.6f;
    p->max_life_ms = p->life_ms = 700.0f + 900.0f * rnd(ps);
    p->size = 0.012f + 0.022f * rnd(ps) * (0.5f + power);
    /* blend toward a neighbouring band for a soft gradient between the palette's colours */
    other = hue == 0 ? 1u
          : hue + 1 >= WAVE_SPECTRUM_BANDS ? hue - 1u
          : (rnd(ps) < 0.5f ? hue - 1u : hue + 1u);
    p->color = mix(colors[hue], colors[other], rnd(ps));   /* fixed for the sparkle's life */
}

void wave_particles_emit(WaveParticles *ps, const float levels[WAVE_SPECTRUM_BANDS],
                         const WaveColor colors[WAVE_SPECTRUM_BANDS], float burst)
{
    unsigned b, burst_hue = 0;
    float peak = 0.0f;
    if (burst < 0.0f)
        burst = 0.0f;
    else if (burst > 1.0f)
        burst = 1.0f;
    for (b = 0; b < WAVE_SPECTRUM_BANDS; b++)
        if (levels[b] > peak)
            peak = levels[b];
    /* A whole burst shares one colour picked at random from the palette, so consecutive
     * beats throw differently coloured sparkles. */
    if (burst > 0.0f)
        burst_hue = (unsigned)(rnd(ps) * (float)WAVE_SPECTRUM_BANDS) % WAVE_SPECTRUM_BANDS;

    for (b = 0; b < WAVE_SPECTRUM_BANDS; b++) {
        float level = levels[b], expected = 0.0f, burst_expected = 0.0f;
        float weight = b < BASS_BANDS ? BASS_WEIGHT : 1.0f;
        if (level > LOUD_LEVEL)
            expected += weight * LOUD_RATE * (level - LOUD_LEVEL) / (1.0f - LOUD_LEVEL);
        /* Bursts follow each band's loudness relative to the loudest one, so treble joins in
         * even while bass dominates (otherwise sparkles pile up on the bass side). */
        if (burst > 0.0f && peak > 0.0f && level >= BURST_REL * peak)
            burst_expected = weight * BURST_RATE * burst * (level / peak);
        /* whole part spawns for sure, the fraction by chance */
        while (expected >= 1.0f) {
            spawn(ps, b, b, level, colors, burst);
            expected -= 1.0f;
        }
        if (expected > 0.0f && rnd(ps) < expected)
            spawn(ps, b, b, level, colors, burst);
        while (burst_expected >= 1.0f) {
            spawn(ps, b, burst_hue, level, colors, burst);
            burst_expected -= 1.0f;
        }
        if (burst_expected > 0.0f && rnd(ps) < burst_expected)
            spawn(ps, b, burst_hue, level, colors, burst);
    }
}

void wave_particles_step(WaveParticles *ps, float dt_ms)
{
    unsigned i = 0;
    float dt, drag;

    if (dt_ms <= 0.0f)
        return;
    dt = dt_ms / 1000.0f;
    drag = expf(-DRAG_PER_S * dt);
    while (i < ps->count) {
        WaveParticle *p = &ps->p[i];
        p->life_ms -= dt_ms;
        if (p->life_ms <= 0.0f) {
            ps->p[i] = ps->p[--ps->count];   /* order doesn't matter: swap-remove */
            continue;
        }
        p->vy += LIFT * dt;
        p->vx *= drag;
        p->vy *= drag;
        p->vz *= drag;
        p->x += p->vx * dt;
        p->y += p->vy * dt;
        p->z += p->vz * dt;
        i++;
    }
}

float wave_particle_fade(const WaveParticle *p)
{
    float t = p->max_life_ms > 0.0f ? p->life_ms / p->max_life_ms : 0.0f;
    return t < 0.0f ? 0.0f : t;
}
