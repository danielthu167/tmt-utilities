// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "wave_color_effects.h"

#include <math.h>
#include <stdlib.h>
#include <time.h>

static WaveColor wave_color_make(float r, float g, float b, float a)
{
    WaveColor c;
    c.r = r; c.g = g; c.b = b; c.a = a;
    return c;
}

static WaveColor wave_color_lerp(WaveColor a, WaveColor b, float t)
{
    return wave_color_make(
        a.r + (b.r - a.r) * t,
        a.g + (b.g - a.g) * t,
        a.b + (b.b - a.b) * t,
        a.a + (b.a - a.a) * t);
}

/* Dims quiet levels toward black and flashes loud peaks toward white, shared across effects so
 * brightness behavior stays consistent while only the hue differs between them. */
static WaveColor wave_color_shade_by_level(WaveColor base, float level)
{
    WaveColor white = wave_color_make(1.0f, 1.0f, 1.0f, base.a);
    float whiteMix = level > 0.7f ? (level - 0.7f) / 0.3f : 0.0f;
    WaveColor shaded = wave_color_lerp(base, white, whiteMix);
    float dim = 0.25f + 0.75f * level;
    shaded.r *= dim;
    shaded.g *= dim;
    shaded.b *= dim;
    /* Alpha carries the emissive over-bright factor, not the dim/white shading above. */
    shaded.a = 0.35f + 0.65f * level;
    return shaded;
}

/* Three flat hues with hard edges at thirds, so low/mid/high never blend into each other the
 * way a continuous gradient would. */
static WaveColor wave_color_banded_hue(float bandFrac)
{
    if (bandFrac < 1.0f / 3.0f)
        return wave_color_make(1.00f, 0.20f, 0.35f, 1.0f);   /* low: hot magenta-red */
    if (bandFrac < 2.0f / 3.0f)
        return wave_color_make(0.55f, 1.00f, 0.25f, 1.0f);   /* mid: neon lime */
    return wave_color_make(0.20f, 0.55f, 1.00f, 1.0f);       /* high: electric blue */
}

/* Original single ramp violet -> cyan -> white, driven by level alone; no band distinction. */
static WaveColor wave_color_gradient(float level)
{
    WaveColor violet = wave_color_make(0.486f, 0.302f, 1.0f, 1.0f);
    WaveColor cyan = wave_color_make(0.0f, 0.898f, 1.0f, 1.0f);
    WaveColor white = wave_color_make(1.0f, 1.0f, 1.0f, 1.0f);
    WaveColor rgb = level < 0.5f
        ? wave_color_lerp(violet, cyan, level / 0.5f)
        : wave_color_lerp(cyan, white, (level - 0.5f) / 0.5f);
    rgb.a = 0.35f + 0.65f * level;
    return rgb;
}

/* HSV (h in turns, s and v 0..1) to RGB, alpha 1. */
static WaveColor wave_color_from_hsv(float h, float s, float v)
{
    float f, p, q, t;
    int i;
    h -= floorf(h);
    h *= 6.0f;
    i = (int)h;
    f = h - (float)i;
    p = v * (1.0f - s);
    q = v * (1.0f - s * f);
    t = v * (1.0f - s * (1.0f - f));
    switch (i % 6) {
    case 0: return wave_color_make(v, t, p, 1.0f);
    case 1: return wave_color_make(q, v, p, 1.0f);
    case 2: return wave_color_make(p, v, t, 1.0f);
    case 3: return wave_color_make(p, q, v, 1.0f);
    case 4: return wave_color_make(t, p, v, 1.0f);
    default: return wave_color_make(v, p, q, 1.0f);
    }
}

WaveColor wave_color_rotate_hue(WaveColor c, float turns)
{
    float max = c.r > c.g ? (c.r > c.b ? c.r : c.b) : (c.g > c.b ? c.g : c.b);
    float min = c.r < c.g ? (c.r < c.b ? c.r : c.b) : (c.g < c.b ? c.g : c.b);
    float delta = max - min, h;
    WaveColor out;

    if (delta <= 0.0f || max <= 0.0f)
        return c;   /* grey: no hue to rotate */
    if (max == c.r)
        h = (c.g - c.b) / delta;
    else if (max == c.g)
        h = 2.0f + (c.b - c.r) / delta;
    else
        h = 4.0f + (c.r - c.g) / delta;
    out = wave_color_from_hsv(h / 6.0f + turns, delta / max, max);
    out.a = c.a;
    return out;
}

WaveColor wave_color_effect_compute(unsigned effect, float level, float bandFrac)
{
    switch (effect) {
    case WAVE_COLOR_EFFECT_GRADIENT:
        return wave_color_gradient(level);
    case WAVE_COLOR_EFFECT_SPECTRUM:
        /* red at the bass through violet at the top; 0.8 turn so the ends don't meet */
        return wave_color_shade_by_level(wave_color_from_hsv(0.8f * bandFrac, 0.85f, 1.0f), level);
    case WAVE_COLOR_EFFECT_BANDED:
    default:
        return wave_color_shade_by_level(wave_color_banded_hue(bandFrac), level);
    }
}

/* rand() is fine here: every caller runs on the main thread. */
static void wave_color_seed_once(void)
{
    static int seeded;
    if (!seeded) {
        srand((unsigned)time(NULL));
        seeded = 1;
    }
}

unsigned wave_color_effect_random(void)
{
    wave_color_seed_once();
    return (unsigned)rand() % WAVE_COLOR_EFFECT_COUNT;
}

#define DRIFT_BASE_TURNS_PER_S 0.02f
#define DRIFT_ENERGY_TURNS_PER_S 0.10f
#define CROSSFADE_MS 800.0f
#define CROSSFADE_MIN_STRENGTH 0.6f

void wave_color_drift_init(WaveColorDrift *d, unsigned effect)
{
    d->hue = 0.0f;
    d->from = d->to = effect < WAVE_COLOR_EFFECT_COUNT ? effect : 0;
    d->blend = 0.0f;
}

void wave_color_drift_step(WaveColorDrift *d, float dt_ms, float energy, int onset, float strength)
{
    if (dt_ms < 0.0f)
        dt_ms = 0.0f;
    if (energy < 0.0f)
        energy = 0.0f;
    else if (energy > 1.0f)
        energy = 1.0f;
    d->hue += dt_ms / 1000.0f * (DRIFT_BASE_TURNS_PER_S + DRIFT_ENERGY_TURNS_PER_S * energy);
    d->hue -= floorf(d->hue);

    if (d->from != d->to) {
        d->blend += dt_ms / CROSSFADE_MS;
        if (d->blend >= 1.0f) {
            d->from = d->to;
            d->blend = 0.0f;
        }
    } else if (onset && strength > CROSSFADE_MIN_STRENGTH && WAVE_COLOR_EFFECT_COUNT > 1) {
        wave_color_seed_once();
        d->to = (d->from + 1u + (unsigned)rand() % (WAVE_COLOR_EFFECT_COUNT - 1u)) % WAVE_COLOR_EFFECT_COUNT;
        d->blend = 0.0f;
    }
}

WaveColor wave_color_drift_compute(const WaveColorDrift *d, float level, float bandFrac)
{
    WaveColor c = wave_color_effect_compute(d->from, level, bandFrac);
    if (d->from != d->to)
        c = wave_color_lerp(c, wave_color_effect_compute(d->to, level, bandFrac), d->blend);
    return d->hue > 0.0f ? wave_color_rotate_hue(c, d->hue) : c;
}
