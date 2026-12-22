// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "wave_hud.h"

#include <math.h>
#include <stdio.h>

#include "wave_level.h"

int wave_hud_segments_for_db(float db)
{
    float frac = (db - WAVE_LEVEL_FLOOR_DB) / -WAVE_LEVEL_FLOOR_DB;
    if (!(frac > 0.0f))
        return 0;
    if (frac > 1.0f)
        frac = 1.0f;
    return (int)floorf(frac * (float)(WAVE_HUD_SEGMENTS - 1) + 0.5f);
}

float wave_hud_db_for_segment(int index)
{
    return WAVE_LEVEL_FLOOR_DB + -WAVE_LEVEL_FLOOR_DB * ((float)index + 1.0f) / (float)(WAVE_HUD_SEGMENTS - 1);
}

int wave_hud_format_rate(double sample_rate, char *buf, size_t cap)
{
    double khz = sample_rate / 1000.0;
    if (!(sample_rate > 0.0)) {
        if (buf && cap)
            buf[0] = '\0';
        return 0;
    }
    if (fabs(khz - floor(khz + 0.5)) < 0.05)
        return snprintf(buf, cap, "%.0f kHz", khz);
    return snprintf(buf, cap, "%.1f kHz", khz);
}

static long long overlap_area(const WaveHudRect *a, int x, int y, int w, int h)
{
    int left = x > a->x ? x : a->x;
    int top = y > a->y ? y : a->y;
    int right = x + w < a->x + a->w ? x + w : a->x + a->w;
    int bottom = y + h < a->y + a->h ? y + h : a->y + a->h;
    if (right <= left || bottom <= top)
        return 0;
    return (long long)(right - left) * (long long)(bottom - top);
}

int wave_hud_place_meter(int has_saved, int saved_x, int saved_y, int w, int h,
                         const WaveHudRect *work, size_t work_count, int margin,
                         int *out_x, int *out_y)
{
    size_t i;
    if (!work || work_count == 0 || !out_x || !out_y)
        return 0;
    if (has_saved) {
        const WaveHudRect *best = NULL;
        long long best_area = 0;
        for (i = 0; i < work_count; i++) {
            long long area = overlap_area(&work[i], saved_x, saved_y, w, h);
            if (area > best_area) {
                best_area = area;
                best = &work[i];
            }
        }
        if (best) {
            int x = saved_x, y = saved_y;
            if (x > best->x + best->w - w)
                x = best->x + best->w - w;
            if (x < best->x)
                x = best->x;
            if (y > best->y + best->h - h)
                y = best->y + best->h - h;
            if (y < best->y)
                y = best->y;
            *out_x = x;
            *out_y = y;
            return 1;
        }
    }
    *out_x = work[0].x + work[0].w - w - margin;
    *out_y = work[0].y + margin;
    return 1;
}
