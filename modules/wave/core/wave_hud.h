// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/*
 * Small layout and text rules shared by Wave's on-screen pieces: the LED level meter of the
 * fullscreen readouts, the "48 kHz" text and where the floating mini meter goes. Neutral C99:
 * no OS headers, no allocation, locale-neutral output only.
 */
#ifndef TMT_WAVE_HUD_H
#define TMT_WAVE_HUD_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define WAVE_HUD_SEGMENTS 30        /* LED meter segments; the last one is the clip lamp */
#define WAVE_HUD_AMBER_DB (-12.0f)  /* segments at or above this are amber */
#define WAVE_HUD_RED_DB (-3.0f)     /* segments at or above this are red */

/* dBFS -> lit level segments (0..WAVE_HUD_SEGMENTS - 1, the clip lamp excluded), over the
 * WAVE_LEVEL_FLOOR_DB..0 range. */
int wave_hud_segments_for_db(float db);
/* The level a segment stands for (its upper edge). */
float wave_hud_db_for_segment(int index);
/* "48 kHz", "44.1 kHz"; "" when the rate is unknown (<= 0). snprintf return semantics. */
int wave_hud_format_rate(double sample_rate, char *buf, size_t cap);

typedef struct {
    int x, y, w, h;   /* top-left origin, y grows downwards */
} WaveHudRect;

/* Where the mini meter (w x h) goes. With a remembered origin it stays there, moved back
 * inside the work area it overlaps most; without one, or when that spot is on no work area
 * any more (a display was unplugged), it goes to the top-right corner of the first work
 * area, `margin` from the edges. Returns 0 and leaves the outputs alone when there is no
 * work area. */
int wave_hud_place_meter(int has_saved, int saved_x, int saved_y, int w, int h,
                         const WaveHudRect *work, size_t work_count, int margin,
                         int *out_x, int *out_y);

#ifdef __cplusplus
}
#endif

#endif
