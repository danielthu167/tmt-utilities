// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "wave_scene.h"

#include <math.h>
#include <string.h>

/* C99 has no standard PI macro (M_PI is POSIX/BSD, not available on MSVC by default). */
#define SCENE_PI 3.14159265358979323846f
#define SCENE_TWO_PI (2.0f * SCENE_PI)

/* Camera sway phase per millisecond (0.05 degrees per 40 ms frame). */
#define CAMERA_STEP_PER_MS (0.05f * SCENE_PI / 180.0f / 40.0f)
/* The orbit is a bounded sway, not a full circle: a full orbit at this radius swings past
 * the terrain's edge and jams the strip against one side of the frame. */
#define CAMERA_SWAY (18.0f * SCENE_PI / 180.0f)
#define CAMERA_RADIUS 3.5f
#define CAMERA_FOV (60.0f * SCENE_PI / 180.0f)
#define ROW_DEPTH 0.3f
/* Idle look: with no sound the terrain becomes a faint grid that breathes slowly. */
#define QUIET_DB (-55.0f)
#define QUIET_HOLD_MS 600.0f
#define IDLE_FADE_IN_PER_MS (1.0f / 800.0f)
#define IDLE_FADE_OUT_PER_MS (1.0f / 250.0f)
#define BREATH_HZ 0.2f
#define BREATH_BASE 0.04f
#define BREATH_DEPTH 0.03f
/* Synthetic silent windows per tick (the rest of a stall's backlog is dropped). */
#define MAX_IDLE_WINDOWS_PER_TICK 4u

static const float kZeroWindow[WAVE_FFT_SIZE] = { 0.0f };

static float window_ms(double sample_rate)
{
    double rate = (sample_rate >= 16000.0 && sample_rate <= 384000.0) ? sample_rate : 48000.0;
    return (float)(WAVE_FFT_SIZE * 1000.0 / rate);
}

static void push_row(WaveScene *s)
{
    unsigned char heights[WAVE_SPECTRUM_BANDS];
    float levels[WAVE_SPECTRUM_BANDS];
    WaveColor spark_colors[WAVE_SPECTRUM_BANDS];
    float breath_phase = SCENE_TWO_PI * BREATH_HZ * (float)(s->clock_ms / 1000.0);
    unsigned b;

    wave_spectrum_heights(&s->spectrum, 100, heights);
    for (b = 0; b < WAVE_SPECTRUM_BANDS; b++) {
        float band_frac = (float)b / (float)(WAVE_SPECTRUM_BANDS - 1u);
        float level = (float)heights[b] / 100.0f;
        /* Idle grid: a faint swell rolling across the bands, baked into rows as they scroll. */
        float breath = BREATH_BASE + BREATH_DEPTH * sinf(breath_phase + band_frac * SCENE_PI);
        if (s->idle_mix * breath > level)
            level = s->idle_mix * breath;
        s->rows[s->write_row][b].y = level * 1.2f;   /* small world-space height range */
        s->rows[s->write_row][b].color = wave_color_drift_compute(&s->drift, level, band_frac);
        levels[b] = level;
        /* Sparkles take the vivid version of the band's current colour. */
        spark_colors[b] = wave_color_drift_compute(&s->drift, level > 0.85f ? level : 0.85f, band_frac);
    }
    if (s->sparkles && !s->prefilling)
        wave_particles_emit(&s->particles, levels, spark_colors, s->pending_burst);
    s->pending_burst = 0.0f;
    s->write_row = (s->write_row + 1u) % WAVE_SCENE_ROWS;
    if (s->row_count < WAVE_SCENE_ROWS)
        s->row_count++;
}

/* One FFT window, real or synthetic silence: level, spectrum, beat, colour, then a new row. */
static void process_window(WaveScene *s, const float *window, double sample_rate, unsigned elapsed_ms, float win_ms)
{
    int onset;
    wave_level_push(&s->level, window, WAVE_FFT_SIZE);
    wave_spectrum_tick(&s->spectrum, window, sample_rate, elapsed_ms);
    s->pending_elapsed_ms = 0;
    onset = wave_beat_push(&s->beat, s->spectrum.envelope, win_ms);
    if (onset && wave_beat_strength(&s->beat) > s->pending_burst)
        s->pending_burst = wave_beat_strength(&s->beat);
    wave_color_drift_step(&s->drift, win_ms, wave_beat_energy(&s->beat), onset, wave_beat_strength(&s->beat));
    push_row(s);
}

void wave_scene_init(WaveScene *s)
{
    memset(s, 0, sizeof(*s));
    wave_fft_init();
    s->sparkles = 1;
    wave_scene_prepare(s, 1u, 0.0);
}

void wave_scene_prepare(WaveScene *s, unsigned seed, double sample_rate)
{
    float win_ms = window_ms(sample_rate);
    unsigned r;

    s->carry_count = 0;
    s->pending_elapsed_ms = 0;
    wave_spectrum_init(&s->spectrum);
    s->row_count = 0;
    s->write_row = 0;
    wave_color_drift_init(&s->drift, seed % WAVE_COLOR_EFFECT_COUNT);
    wave_beat_init(&s->beat);
    wave_particles_init(&s->particles, seed);
    s->pending_burst = 0.0f;
    /* A point of the sway picked by the seed: a different position and direction on every
     * opening, always inside the range that keeps the terrain framed. */
    s->camera_angle = (float)((seed >> 8) % 3600u) / 3600.0f * SCENE_TWO_PI;

    /* Open straight into the idle grid (never a blank frame); live audio fades it out. */
    wave_level_init(&s->level);
    s->starved_ms = 0.0f;
    s->idle_ms = 0.0f;
    s->quiet_ms = QUIET_HOLD_MS;
    s->idle_mix = 1.0f;
    s->clock_ms = 0.0;
    s->prefilling = 1;
    for (r = 0; r < WAVE_SCENE_ROWS; r++) {
        s->clock_ms += win_ms;
        push_row(s);
    }
    s->prefilling = 0;
}

void wave_scene_tick(WaveScene *s, unsigned elapsed_ms, double sample_rate, WaveSceneReader read)
{
    /* Only the first FFT window completed in this tick gets elapsed time (accumulated across
     * every tick since the last completed window); a further window in the same tick passes
     * 0 so the spectrum envelope does not decay more than once per real tick. */
    float win_ms = window_ms(sample_rate);
    float drained[WAVE_FFT_SIZE];
    unsigned window_elapsed_ms;
    int received = 0;

    s->pending_elapsed_ms += elapsed_ms;
    s->clock_ms += elapsed_ms;
    window_elapsed_ms = s->pending_elapsed_ms;

    for (;;) {
        size_t n = read ? read(drained, WAVE_FFT_SIZE) : 0;
        size_t offset = 0;
        if (n == 0)
            break;
        if (n > WAVE_FFT_SIZE)
            n = WAVE_FFT_SIZE;
        received = 1;
        while (n > 0) {
            size_t need = WAVE_FFT_SIZE - s->carry_count;
            size_t take = n < need ? n : need;
            memcpy(s->carry + s->carry_count, drained + offset, take * sizeof(float));
            s->carry_count += take;
            offset += take;
            n -= take;
            if (s->carry_count == WAVE_FFT_SIZE) {
                s->carry_count = 0;
                process_window(s, s->carry, sample_rate, window_elapsed_ms, win_ms);
                window_elapsed_ms = 0;
            }
        }
    }
    if (received) {
        s->starved_ms = 0.0f;
        s->idle_ms = 0.0f;
    } else {
        /* Capture delivers nothing (an idle stream): after the grace period feed silent
         * windows on the audio-window clock, so a stopped stream looks exactly like one
         * delivering silence (terrain, level, tempo expiry and colours advance the same way).
         * Stale samples from before the pause are dropped. */
        s->starved_ms += (float)elapsed_ms;
        if (s->starved_ms >= WAVE_SCENE_IDLE_GRACE_MS) {
            unsigned emitted = 0;
            s->idle_ms += (float)elapsed_ms;
            while (s->idle_ms >= win_ms && emitted < MAX_IDLE_WINDOWS_PER_TICK) {
                s->carry_count = 0;
                process_window(s, kZeroWindow, sample_rate, (unsigned)win_ms, win_ms);
                s->idle_ms -= win_ms;
                emitted++;
            }
            if (s->idle_ms >= win_ms)
                s->idle_ms = 0.0f;   /* after a stall, drop the backlog instead of catching up */
        }
    }

    wave_level_tick(&s->level, (float)elapsed_ms);
    if (wave_level_rms_db(&s->level) <= QUIET_DB)
        s->quiet_ms += (float)elapsed_ms;
    else
        s->quiet_ms = 0.0f;
    if (s->quiet_ms > QUIET_HOLD_MS)
        s->idle_mix = fminf(1.0f, s->idle_mix + IDLE_FADE_IN_PER_MS * (float)elapsed_ms);
    else
        s->idle_mix = fmaxf(0.0f, s->idle_mix - IDLE_FADE_OUT_PER_MS * (float)elapsed_ms);

    wave_particles_step(&s->particles, (float)elapsed_ms);

    s->camera_angle += CAMERA_STEP_PER_MS * (float)elapsed_ms;
    s->camera_angle = fmodf(s->camera_angle, SCENE_TWO_PI);
}

static WaveSceneVertex cell_vertex(const WaveScene *s, unsigned row, unsigned band, float z)
{
    const WaveSceneCell *cell = &s->rows[row][band];
    WaveSceneVertex v;
    v.x = -1.0f + 2.0f * ((float)band + 0.5f) / (float)WAVE_SPECTRUM_BANDS;
    v.y = cell->y;
    v.z = z;
    v.r = cell->color.r;
    v.g = cell->color.g;
    v.b = cell->color.b;
    v.a = cell->color.a;
    return v;
}

size_t wave_scene_vertices(const WaveScene *s, WaveSceneVertex *out, size_t cap)
{
    size_t count = 0;
    unsigned age, b, i, t;

    if (!out)
        return 0;
    for (age = 0; age + 1u < s->row_count; age++) {
        unsigned new_row = (s->write_row + WAVE_SCENE_ROWS - 1u - age) % WAVE_SCENE_ROWS;
        unsigned old_row = (s->write_row + 2u * WAVE_SCENE_ROWS - 2u - age) % WAVE_SCENE_ROWS;
        float z_new = -(float)age * ROW_DEPTH;
        float z_old = -(float)(age + 1u) * ROW_DEPTH;
        for (b = 0; b + 1u < WAVE_SPECTRUM_BANDS; b++) {
            WaveSceneVertex v00, v01, v10, v11;
            if (count + 6u > cap)
                return count;
            v00 = cell_vertex(s, new_row, b, z_new);
            v01 = cell_vertex(s, new_row, b + 1u, z_new);
            v10 = cell_vertex(s, old_row, b, z_old);
            v11 = cell_vertex(s, old_row, b + 1u, z_old);
            out[count++] = v00;
            out[count++] = v10;
            out[count++] = v01;
            out[count++] = v01;
            out[count++] = v10;
            out[count++] = v11;
        }
    }
    /* Sparkles: in world space at the front row, drawn with the same additive blending. */
    for (i = 0; i < s->particles.count; i++) {
        const WaveParticle *p = &s->particles.p[i];
        float fade = wave_particle_fade(p);
        WaveSceneVertex core, tips[4];
        if (count + WAVE_SCENE_PARTICLE_VERTICES > cap)
            return count;
        core.x = p->x;
        core.y = p->y;
        core.z = p->z;
        core.r = p->color.r;
        core.g = p->color.g;
        core.b = p->color.b;
        core.a = 1.6f * fade;
        for (t = 0; t < 4u; t++) {
            tips[t] = core;
            tips[t].a = 0.0f;
        }
        tips[0].y += p->size * 1.6f;   /* taller than wide: a sparkle, not a dot */
        tips[1].x += p->size;
        tips[2].y -= p->size * 1.6f;
        tips[3].x -= p->size;
        for (t = 0; t < 4u; t++) {
            out[count++] = core;
            out[count++] = tips[t];
            out[count++] = tips[(t + 1u) % 4u];
        }
    }
    return count;
}

static void normalize3(float v[3])
{
    float len = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    if (len > 0.0f) {
        v[0] /= len;
        v[1] /= len;
        v[2] /= len;
    }
}

static float dot3(const float a[3], const float b[3])
{
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

void wave_scene_mvp(const WaveScene *s, float aspect, float out[16])
{
    /* The camera slowly sways side to side around the terrain's centre, always looking at it. */
    float orbit = CAMERA_SWAY * sinf(s->camera_angle);
    float center[3] = { 0.0f, 0.3f, -1.5f };
    float eye[3], x[3], y[3], z[3];
    float view[16], proj[16];
    float fy = 1.0f / tanf(CAMERA_FOV * 0.5f);
    float near_z = 0.1f, far_z = 50.0f;
    float depth = far_z / (near_z - far_z);
    int c, r, k;

    if (!(aspect > 0.0f))
        aspect = 1.0f;
    eye[0] = center[0] + CAMERA_RADIUS * sinf(orbit);
    eye[1] = center[1] + 1.4f;
    eye[2] = center[2] + CAMERA_RADIUS * cosf(orbit);

    z[0] = eye[0] - center[0];
    z[1] = eye[1] - center[1];
    z[2] = eye[2] - center[2];
    normalize3(z);
    /* x = up (0, 1, 0) cross z */
    x[0] = z[2];
    x[1] = 0.0f;
    x[2] = -z[0];
    normalize3(x);
    y[0] = z[1] * x[2] - z[2] * x[1];
    y[1] = z[2] * x[0] - z[0] * x[2];
    y[2] = z[0] * x[1] - z[1] * x[0];

    view[0] = x[0]; view[1] = y[0]; view[2] = z[0]; view[3] = 0.0f;
    view[4] = x[1]; view[5] = y[1]; view[6] = z[1]; view[7] = 0.0f;
    view[8] = x[2]; view[9] = y[2]; view[10] = z[2]; view[11] = 0.0f;
    view[12] = -dot3(x, eye); view[13] = -dot3(y, eye); view[14] = -dot3(z, eye); view[15] = 1.0f;

    memset(proj, 0, sizeof(proj));
    proj[0] = fy / aspect;
    proj[5] = fy;
    proj[10] = depth;
    proj[11] = -1.0f;
    proj[14] = depth * near_z;

    for (c = 0; c < 4; c++) {
        for (r = 0; r < 4; r++) {
            float sum = 0.0f;
            for (k = 0; k < 4; k++)
                sum += proj[k * 4 + r] * view[c * 4 + k];
            out[c * 4 + r] = sum;
        }
    }
}

float wave_scene_hold_db(const WaveScene *s) { return wave_level_hold_db(&s->level); }
float wave_scene_rms_db(const WaveScene *s) { return wave_level_rms_db(&s->level); }
int wave_scene_clipping(const WaveScene *s) { return wave_level_clipping(&s->level); }
unsigned wave_scene_bpm(const WaveScene *s) { return wave_beat_bpm(&s->beat); }
unsigned wave_scene_beat_phase(const WaveScene *s) { return wave_beat_phase(&s->beat); }
int wave_scene_beat_stable(const WaveScene *s) { return wave_beat_stable(&s->beat); }

void wave_scene_accent(const WaveScene *s, float *r, float *g, float *b)
{
    WaveColor c = wave_color_drift_compute(&s->drift, 1.0f, 0.5f);
    float m = fmaxf(c.r, fmaxf(c.g, c.b));
    float k = m > 1.0f ? 1.0f / m : 1.0f;   /* colours may be over-bright for the additive glow */
    *r = c.r * k;
    *g = c.g * k;
    *b = c.b * k;
}
