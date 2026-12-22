// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#ifndef WAVE_COLOR_EFFECTS_H
#define WAVE_COLOR_EFFECTS_H

#ifdef __cplusplus
extern "C" {
#endif

/// One RGBA color. Alpha carries an emissive "over-bright" factor for additive blending, not
/// transparency -- consumers decide what that means for their own render pipeline.
typedef struct {
    float r, g, b, a;
} WaveColor;

/// Visualizer color effects. Each maps (level, bandFrac) to a WaveColor; the terrain host
/// decides which effect is active per frame/session (fixed pick or wave_color_effect_random()).
/// New effects are added here as a new case, not by growing call sites in the app layer.
enum {
    WAVE_COLOR_EFFECT_BANDED = 0,   /* flat hue per low/mid/high third -- bands read apart at a glance */
    WAVE_COLOR_EFFECT_GRADIENT = 1, /* single violet -> cyan -> white ramp driven by level only */
    WAVE_COLOR_EFFECT_SPECTRUM = 2, /* full hue sweep across the bands, rainbow-like */
    WAVE_COLOR_EFFECT_COUNT
};

/// level: 0 (silent) .. 1 (loudest). bandFrac: 0 (lowest frequency band) .. 1 (highest).
WaveColor wave_color_effect_compute(unsigned effect, float level, float bandFrac);

/// A uniformly random valid effect index, for callers that want to roll a new look (e.g. each
/// time the visualizer opens) instead of always using a fixed one.
unsigned wave_color_effect_random(void);

/// Rotates the hue by `turns` (1.0 = full circle); saturation, value and alpha are kept.
WaveColor wave_color_rotate_hue(WaveColor c, float turns);

/// Music-driven colour motion: a continuous hue drift whose speed follows the audio energy,
/// plus a crossfade to another effect when a strong beat lands. Plain value state, no allocation.
typedef struct {
    float hue;       /* 0..1 turns added on top of the blended effect */
    unsigned from;   /* effect being shown */
    unsigned to;     /* effect being faded towards (== from when idle) */
    float blend;     /* 0..1 progress of from -> to */
} WaveColorDrift;

void wave_color_drift_init(WaveColorDrift *d, unsigned effect);
/// dt_ms: time since the last step; energy 0..1; onset != 0 with strength > 0.6 starts an
/// 800 ms crossfade to a different effect (ignored while one is already running).
void wave_color_drift_step(WaveColorDrift *d, float dt_ms, float energy, int onset, float strength);
WaveColor wave_color_drift_compute(const WaveColorDrift *d, float level, float bandFrac);

#ifdef __cplusplus
}
#endif

#endif
