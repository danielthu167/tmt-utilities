// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/*
 * The fullscreen visualizer's scene, without any drawing API: raw mono samples go in, a
 * scrolling spectrum terrain (plus sparkles), its camera matrix and the readout values come
 * out. Neutral C99: no OS headers, no allocation. Main thread only. The host draws the
 * triangle list with additive blending (colour = rgb * a) and no depth test.
 */
#ifndef TMT_WAVE_SCENE_H
#define TMT_WAVE_SCENE_H

#include <stddef.h>

#include "wave_beat.h"
#include "wave_color_effects.h"
#include "wave_fft.h"
#include "wave_level.h"
#include "wave_particles.h"

#ifdef __cplusplus
extern "C" {
#endif

#define WAVE_SCENE_ROWS 96u               /* terrain history rows; the oldest scroll into the distance */
#define WAVE_SCENE_PARTICLE_VERTICES 12u  /* a sparkle is a diamond: 4 triangles around a bright centre */
#define WAVE_SCENE_MAX_VERTICES \
    ((WAVE_SCENE_ROWS - 1u) * (WAVE_SPECTRUM_BANDS - 1u) * 6u + WAVE_PARTICLES_MAX * WAVE_SCENE_PARTICLE_VERTICES)
/* No samples for this long before synthetic silent windows start, so a late audio packet
 * between two frames at a high refresh rate is not mistaken for silence. */
#define WAVE_SCENE_IDLE_GRACE_MS 100.0f

typedef struct {
    float x, y, z;
    float r, g, b, a;   /* a is the emissive factor for additive blending, not transparency */
} WaveSceneVertex;

typedef struct {
    float y;
    WaveColor color;
} WaveSceneCell;

/* Raw mono samples produced since the last call, oldest first; 0 when there are none. */
typedef size_t (*WaveSceneReader)(float *out, size_t cap);

typedef struct {
    WaveSceneCell rows[WAVE_SCENE_ROWS][WAVE_SPECTRUM_BANDS];
    unsigned write_row;   /* next row to overwrite (the oldest) */
    unsigned row_count;   /* rows filled so far, saturating at WAVE_SCENE_ROWS */
    float camera_angle;   /* phase of the side-to-side sway */
    WaveColorDrift drift;
    WaveBeat beat;
    WaveParticles particles;
    float pending_burst;  /* strongest onset since the last row, fed to the next emit */
    WaveSpectrum spectrum;
    float carry[WAVE_FFT_SIZE];
    size_t carry_count;
    unsigned pending_elapsed_ms;   /* elapsed time not yet applied to a completed FFT window */
    WaveLevel level;
    float starved_ms;     /* time since samples last arrived */
    float idle_ms;        /* starved time not yet turned into synthetic silent windows */
    float quiet_ms;       /* how long RMS has stayed at the quiet floor */
    float idle_mix;       /* 0 = live terrain, 1 = full idle breathing grid */
    double clock_ms;      /* breathing time source */
    int sparkles;         /* emit sparkles (a setting; kept across wave_scene_prepare) */
    int prefilling;
} WaveScene;

/* Once per scene. Sparkles start enabled. */
void wave_scene_init(WaveScene *s);
/* Before each showing: clears the history, picks the starting colour effect and camera
 * phase from `seed`, and prefills the idle grid so the first frame is never blank. The host
 * discards stale queued samples first. */
void wave_scene_prepare(WaveScene *s, unsigned seed, double sample_rate);
/* One frame: drains `read` (may be NULL), runs every completed FFT window through level,
 * spectrum, beat and colour, pushes one terrain row per window and moves the sparkles.
 * sample_rate follows the wave_spectrum_tick fallback rule. */
void wave_scene_tick(WaveScene *s, unsigned elapsed_ms, double sample_rate, WaveSceneReader read);

/* Triangle list (3 vertices per triangle); returns the vertex count written, at most `cap`
 * rounded down to whole triangles. WAVE_SCENE_MAX_VERTICES always fits everything. */
size_t wave_scene_vertices(const WaveScene *s, WaveSceneVertex *out, size_t cap);
/* Projection * view, column-major (out[column * 4 + row]), for column vectors, clip-space
 * depth 0..1. aspect = width / height. */
void wave_scene_mvp(const WaveScene *s, float aspect, float out[16]);

float wave_scene_hold_db(const WaveScene *s);
float wave_scene_rms_db(const WaveScene *s);
int wave_scene_clipping(const WaveScene *s);
unsigned wave_scene_bpm(const WaveScene *s);
unsigned wave_scene_beat_phase(const WaveScene *s);
int wave_scene_beat_stable(const WaveScene *s);
/* The current effect's accent colour, each channel 0..1. */
void wave_scene_accent(const WaveScene *s, float *r, float *g, float *b);

#ifdef __cplusplus
}
#endif

#endif
