// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import <AppKit/AppKit.h>

NS_ASSUME_NONNULL_BEGIN

/// A small floating, draggable, always-on-top panel that shows the current
/// low/mid/high bar heights of the Wave meter. Never becomes key/main, never
/// steals focus, and stays above other windows on every Space.
@interface WaveOverlay : NSObject <NSWindowDelegate>

- (instancetype)initWithDefaults:(NSUserDefaults *)defaults NS_DESIGNATED_INITIALIZER;
- (instancetype)init NS_UNAVAILABLE;

/// Maximum bar height in points, as passed to wave_meter_heights().
+ (unsigned)maxBarHeight;

/// Shows the overlay, restoring its last dragged position (or a default
/// top-right placement when there is none, or it no longer fits any screen).
- (void)show;

/// Hides the overlay without losing the last dragged position.
- (void)hide;

/// The screen the overlay's panel currently sits on, for placing other Wave windows
/// (e.g. the fullscreen visualizer) on the same screen. nil only if no screen fits it.
@property(nonatomic, readonly, nullable) NSScreen *currentScreen;

/// Updates the drawn bar heights (one per band, 1...maxBarHeight) and whether
/// they should be drawn dimmed (currently silent). Call only when something
/// changed; this always triggers a redraw.
- (void)setHeights:(const unsigned char *)heights silent:(BOOL)silent;

/// Called on a double-click anywhere on the bars (not the drag chrome). The
/// overlay itself does not know what to do with it; WaveController decides.
@property(nonatomic, copy, nullable) void (^onDoubleClick)(void);

@end

NS_ASSUME_NONNULL_END
