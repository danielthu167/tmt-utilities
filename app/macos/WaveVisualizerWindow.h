// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import <AppKit/AppKit.h>

NS_ASSUME_NONNULL_BEGIN

/// A fullscreen, borderless, always-on-top window hosting the Metal spectrum terrain
/// visualizer plus a 4-corner HUD. Activates the app while shown (so Esc never reaches the
/// app behind) and hands focus back to the previous app on close; closes on a held Esc, a
/// double-click anywhere in it, and stays up across desktop/app switches. Follows WaveOverlay's pattern of owning a window rather
/// than subclassing NSWindowController.
@interface WaveVisualizerWindow : NSObject

- (instancetype)initWithScreen:(NSScreen *)screen NS_DESIGNATED_INITIALIZER;
- (instancetype)init NS_UNAVAILABLE;

/// Called when the window closes itself (held Esc or double-click), so the owner can update
/// its own tracking state. Not called by an external -hide.
@property(nonatomic, copy, nullable) void (^onClose)(void);

/// Magic sparkles on strong sound (forwarded to the Metal view).
@property(nonatomic) BOOL sparklesEnabled;

/// R pressed while shown (no modifiers): the owner toggles a recording of screen.
@property(nonatomic, copy, nullable) void (^onRecordKey)(NSScreen *screen);
/// Corner readouts hidden (H toggles it while shown). The owner persists it and sets it
/// before -show; onHudHiddenChanged reports a toggle made with H.
@property(nonatomic) BOOL hudHidden;
@property(nonatomic, copy, nullable) void (^onHudHiddenChanged)(BOOL hidden);
/// Shows a "● REC" badge (kept out of screen captures) while a recording runs.
- (void)setRecording:(BOOL)recording;
/// Window number of the REC badge while it is up, 0 otherwise.
@property(nonatomic, readonly) NSInteger recordingBadgeWindowNumber;
/// Window number of the fullscreen visualizer window while it is up, 0 otherwise.
@property(nonatomic, readonly) NSInteger visualizerWindowNumber;

- (void)show;
- (void)hide;
- (BOOL)isVisible;

/// Advances the visualizer and HUD by one tick. WaveController calls this from its own
/// existing timer (same cadence as the overlay bars) instead of the window running one.
- (void)tickWithElapsedMs:(unsigned)elapsedMs;

@end

NS_ASSUME_NONNULL_END
