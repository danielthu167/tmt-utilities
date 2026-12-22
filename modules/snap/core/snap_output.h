// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/*
 * Output size of a saved/copied screenshot: native capture pixels, 1x (point
 * size) or 2x. Pure math; the resampling itself is platform code. No OS headers.
 */
#ifndef TMT_SNAP_OUTPUT_H
#define TMT_SNAP_OUTPUT_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    SNAP_OUTPUT_NATIVE = 0,   /* capture pixels as they are (default) */
    SNAP_OUTPUT_1X = 1,       /* one pixel per point */
    SNAP_OUTPUT_2X = 2        /* two pixels per point (an upscale on 1x displays) */
} SnapOutputSize;

/* Largest output side accepted, in pixels. */
#define SNAP_OUTPUT_MAX_SIDE 32768u

typedef struct {
    uint32_t width, height;   /* output pixels */
    double scale;             /* output pixels per point; DPI = 72 * scale */
    int resample;             /* 0: output equals the capture, skip scaling */
    int upscale;              /* 1: output larger than the capture (interpolated) */
} SnapOutputPlan;

/* Settings key ("native", "1x", "2x") to size; anything else is NATIVE. */
SnapOutputSize snap_output_from_key(const char *key);
/* Size to settings key; out-of-range values give "native". */
const char *snap_output_key(SnapOutputSize size);

/* Output for a width x height capture taken at capture_scale pixels per point.
 * 1 with *out filled; 0 on a zero size, non-positive/NaN scale, NULL out, or a
 * result side above SNAP_OUTPUT_MAX_SIDE. */
int snap_output_plan(uint32_t width, uint32_t height, double capture_scale, SnapOutputSize size,
                     SnapOutputPlan *out);

#ifdef __cplusplus
}
#endif

#endif
