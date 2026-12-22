// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "snap_output.h"

#include <math.h>
#include <string.h>

SnapOutputSize snap_output_from_key(const char *key)
{
    if (key && strcmp(key, "1x") == 0)
        return SNAP_OUTPUT_1X;
    if (key && strcmp(key, "2x") == 0)
        return SNAP_OUTPUT_2X;
    return SNAP_OUTPUT_NATIVE;
}

const char *snap_output_key(SnapOutputSize size)
{
    switch (size) {
    case SNAP_OUTPUT_1X:
        return "1x";
    case SNAP_OUTPUT_2X:
        return "2x";
    default:
        return "native";
    }
}

/* Nearest pixel count, at least 1; 0 when above the limit. */
static uint32_t scaled_side(uint32_t side, double factor)
{
    double v = floor((double)side * factor + 0.5);
    if (v < 1.0)
        v = 1.0;
    if (v > (double)SNAP_OUTPUT_MAX_SIDE)
        return 0;
    return (uint32_t)v;
}

int snap_output_plan(uint32_t width, uint32_t height, double capture_scale, SnapOutputSize size,
                     SnapOutputPlan *out)
{
    if (!out || width == 0 || height == 0 || !(capture_scale > 0.0))
        return 0;
    double target = size == SNAP_OUTPUT_1X ? 1.0 : size == SNAP_OUTPUT_2X ? 2.0 : capture_scale;
    double factor = target / capture_scale;
    uint32_t w = scaled_side(width, factor);
    uint32_t h = scaled_side(height, factor);
    if (w == 0 || h == 0)
        return 0;
    out->width = w;
    out->height = h;
    out->scale = target;
    out->resample = w != width || h != height;
    out->upscale = out->resample && factor > 1.0;
    return 1;
}
