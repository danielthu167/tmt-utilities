// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "wave_scene.h"
#include "test_util.h"

#define RATE 48000.0

static WaveScene scene;                                  /* large: not on the stack */
static WaveSceneVertex vertices[WAVE_SCENE_MAX_VERTICES];
static float pending[8 * WAVE_FFT_SIZE];
static size_t pending_count, pending_at;

static size_t read_pending(float *out, size_t cap)
{
    size_t n = pending_count - pending_at;
    if (n > cap)
        n = cap;
    memcpy(out, pending + pending_at, n * sizeof(float));
    pending_at += n;
    return n;
}

static void queue_tone(size_t samples, float amplitude)
{
    static unsigned phase;
    size_t i;
    pending_count = samples;
    pending_at = 0;
    for (i = 0; i < samples; i++, phase++)
        pending[i] = amplitude * sinf(2.0f * 3.14159265f * 440.0f * (float)phase / (float)RATE);
}

static float max_height(void)
{
    float top = 0.0f;
    unsigned r, b;
    for (r = 0; r < WAVE_SCENE_ROWS; r++)
        for (b = 0; b < WAVE_SPECTRUM_BANDS; b++)
            if (scene.rows[r][b].y > top)
                top = scene.rows[r][b].y;
    return top;
}

int main(void)
{
    float mvp[16], r, g, b;
    size_t count, i;
    unsigned t, rows_before;

    /* 1. a prepared scene opens on the full idle grid: every row filled, low and finite */
    wave_scene_init(&scene);
    wave_scene_prepare(&scene, 12345u, RATE);
    CHECK(scene.row_count == WAVE_SCENE_ROWS);
    CHECK(scene.particles.count == 0);
    CHECK(max_height() > 0.0f && max_height() < 0.2f);
    CHECK_NEAR(wave_scene_rms_db(&scene), WAVE_LEVEL_FLOOR_DB, 0.001);
    CHECK(wave_scene_bpm(&scene) == 0);
    count = wave_scene_vertices(&scene, vertices, WAVE_SCENE_MAX_VERTICES);
    CHECK(count == (WAVE_SCENE_ROWS - 1u) * (WAVE_SPECTRUM_BANDS - 1u) * 6u);
    for (i = 0; i < count; i++) {
        CHECK(vertices[i].x > -1.0f && vertices[i].x < 1.0f);
        CHECK(vertices[i].z <= 0.0f && vertices[i].z >= -(float)WAVE_SCENE_ROWS * 0.3f);
        CHECK(isfinite(vertices[i].y) && isfinite(vertices[i].r) && isfinite(vertices[i].a));
        if (g_test_failures)
            break;
    }
    /* a short buffer gets whole triangles only */
    CHECK(wave_scene_vertices(&scene, vertices, 100) == 96);
    CHECK(wave_scene_vertices(&scene, NULL, 100) == 0);

    /* 2. the camera matrix puts the terrain centre in front of the camera, inside the frame */
    wave_scene_mvp(&scene, 16.0f / 9.0f, mvp);
    for (i = 0; i < 16; i++)
        CHECK(isfinite(mvp[i]));
    {
        float p[4] = { 0.0f, 0.3f, -1.5f, 1.0f }, clip[4];
        int row, col;
        for (row = 0; row < 4; row++) {
            clip[row] = 0.0f;
            for (col = 0; col < 4; col++)
                clip[row] += mvp[col * 4 + row] * p[col];
        }
        CHECK(clip[3] > 0.0f);
        CHECK(fabsf(clip[0] / clip[3]) < 0.05f);
        CHECK(fabsf(clip[1] / clip[3]) < 0.05f);
        CHECK(clip[2] / clip[3] > 0.0f && clip[2] / clip[3] < 1.0f);
    }

    /* 3. a loud tone: one row per FFT window, the terrain rises, the level follows */
    rows_before = scene.write_row;
    queue_tone(2 * WAVE_FFT_SIZE + 100, 0.8f);
    wave_scene_tick(&scene, 43, RATE, read_pending);
    CHECK((scene.write_row + WAVE_SCENE_ROWS - rows_before) % WAVE_SCENE_ROWS == 2);
    CHECK(scene.carry_count == 100);
    for (t = 0; t < 40; t++) {
        queue_tone(WAVE_FFT_SIZE, 0.8f);
        wave_scene_tick(&scene, 21, RATE, read_pending);
    }
    CHECK(max_height() > 0.5f);
    CHECK(wave_scene_rms_db(&scene) > -10.0f);
    CHECK(wave_scene_hold_db(&scene) > -3.0f);
    CHECK(!wave_scene_clipping(&scene));
    CHECK(scene.idle_mix == 0.0f);
    wave_scene_accent(&scene, &r, &g, &b);
    CHECK(r >= 0.0f && r <= 1.0f && g >= 0.0f && g <= 1.0f && b >= 0.0f && b <= 1.0f);
    CHECK(r + g + b > 0.0f);
    count = wave_scene_vertices(&scene, vertices, WAVE_SCENE_MAX_VERTICES);
    CHECK(count == (WAVE_SCENE_ROWS - 1u) * (WAVE_SPECTRUM_BANDS - 1u) * 6u +
                   scene.particles.count * WAVE_SCENE_PARTICLE_VERTICES);

    /* 4. one frame without samples (a late packet) is not silence: no row, the carry is kept */
    queue_tone(300, 0.8f);
    wave_scene_tick(&scene, 7, RATE, read_pending);
    rows_before = scene.write_row;
    wave_scene_tick(&scene, 7, RATE, read_pending);
    wave_scene_tick(&scene, 7, RATE, NULL);
    CHECK(scene.write_row == rows_before);
    CHECK(scene.carry_count == 400);

    /* 5. a stopped stream scrolls on as silence and the idle grid fades back in */
    for (t = 0; t < 200; t++)
        wave_scene_tick(&scene, 16, RATE, read_pending);
    CHECK(scene.write_row != rows_before);
    CHECK(scene.carry_count == 0);
    CHECK_NEAR(wave_scene_rms_db(&scene), WAVE_LEVEL_FLOOR_DB, 0.001);
    CHECK(scene.idle_mix == 1.0f);
    CHECK(max_height() < 0.2f);

    /* 6. sparkles off: loud audio throws none */
    wave_scene_prepare(&scene, 7u, RATE);
    scene.sparkles = 0;
    for (t = 0; t < 40; t++) {
        queue_tone(WAVE_FFT_SIZE, 0.9f);
        wave_scene_tick(&scene, 21, RATE, read_pending);
    }
    CHECK(scene.particles.count == 0);
    return TEST_RESULT();
}
