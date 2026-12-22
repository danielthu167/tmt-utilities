// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/*
 * "Magic" sparkles for the Wave fullscreen visualizer: glowing particles thrown up from the
 * loudest bands, rising, spreading and fading out. Neutral C99: no OS headers, no allocation
 * (fixed pool, own random generator so results are reproducible in tests).
 */
#ifndef TMT_WAVE_PARTICLES_H
#define TMT_WAVE_PARTICLES_H

#include "wave_color_effects.h"
#include "wave_fft.h"

#ifdef __cplusplus
extern "C" {
#endif

#define WAVE_PARTICLES_MAX 768u

/* World space matches the terrain: x in -1..1 across the bands, y = height (0..1.2), z = 0 at
 * the newest row, growing toward the camera. */
typedef struct {
    float x, y, z;
    float vx, vy, vz;   /* units per second */
    float life_ms, max_life_ms;
    float size;
    WaveColor color;
} WaveParticle;

typedef struct {
    WaveParticle p[WAVE_PARTICLES_MAX];
    unsigned count;
    unsigned rng;
} WaveParticles;

void wave_particles_init(WaveParticles *ps, unsigned seed);
void wave_particles_clear(WaveParticles *ps);
/* Called once per spectrum row. levels: 0..1 per band; colors: the row's colour per band;
 * burst: 0..1 beat strength (0 = no beat this row). Loud bands spawn a few particles in
 * their own colour; a beat adds a bigger burst across every band loud relative to the
 * loudest, all in one colour picked from the palette for that burst. A sparkle keeps its
 * colour for life. Particles past the pool size are dropped. */
void wave_particles_emit(WaveParticles *ps, const float levels[WAVE_SPECTRUM_BANDS],
                         const WaveColor colors[WAVE_SPECTRUM_BANDS], float burst);
/* Moves, slows and ages every particle; expired ones are removed. */
void wave_particles_step(WaveParticles *ps, float dt_ms);
/* 1 when just born -> 0 at the end of life (brightness factor for drawing). */
float wave_particle_fade(const WaveParticle *p);

#ifdef __cplusplus
}
#endif

#endif
