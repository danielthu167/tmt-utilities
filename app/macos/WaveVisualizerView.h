// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import <MetalKit/MetalKit.h>

NS_ASSUME_NONNULL_BEGIN

/// Fullscreen 3D spectrum terrain: one scrolling row of WAVE_SPECTRUM_BANDS neon bars per
/// tick, receding into the distance, viewed from a slowly orbiting camera. Driven by
/// -tick, called on the same timer WaveVisualizerWindow already runs (no timer of its own).
@interface WaveVisualizerView : MTKView

- (instancetype)initWithFrame:(NSRect)frameRect device:(nullable id<MTLDevice>)device NS_DESIGNATED_INITIALIZER;
- (instancetype)initWithFrame:(NSRect)frameRect NS_UNAVAILABLE;
- (instancetype)initWithCoder:(NSCoder *)coder NS_UNAVAILABLE;

/// Drains and discards whatever is currently in the raw-sample ring, and resets the
/// carry-over/spectrum state. Call once right when the visualizer opens (the ring keeps
/// whatever's oldest when full, so a visualizer left closed can be sitting on ~170ms of
/// stale audio) to avoid a stale/gapped first frame.
- (void)prepareForShow;

/// Drains new raw samples, advances the spectrum + camera, and pushes a new terrain row.
/// elapsedMs: monotonic delta since the previous tick (same convention as WaveController).
- (void)tickWithElapsedMs:(unsigned)elapsedMs;

/// Glowing sparkles thrown up from loud bands and beats. Turning it off stops new ones; the
/// ones already flying fade out on their own.
@property(nonatomic) BOOL sparklesEnabled;

/// HUD readouts: peak hold / RMS in dBFS, clip flag, tempo (0 = unknown), beat-in-bar 0..3,
/// and whether the tempo is steady.
- (float)holdDb;
- (float)rmsDb;
- (BOOL)clipping;
- (unsigned)bpm;
- (unsigned)beatPhase;
- (BOOL)beatStable;
/// The effect's current vivid colour (for HUD accents), as sRGB components 0..1.
- (void)getAccentRed:(CGFloat *)r green:(CGFloat *)g blue:(CGFloat *)b;

@end

NS_ASSUME_NONNULL_END
