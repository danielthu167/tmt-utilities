// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import <AppKit/AppKit.h>

NS_ASSUME_NONNULL_BEGIN

/// Animated "AI" border for the picker's search pill: a conic gradient of the
/// app's kind colours (ClipKindColor) that slowly rotates around a rounded rect, with a
/// soft wider halo behind it. Sized a few points larger than the pill it
/// surrounds (see ClipSearchGlowOutset). Honors Reduce Motion (static ring).
@interface ClipSearchGlowView : NSView

/// Corner radius of the ring; 0 (default) = a pill (half the ring's height).
@property (nonatomic) CGFloat cornerRadius;
/// Stroke widths and halo opacity; defaults suit the search pill.
@property (nonatomic) CGFloat ringWidth;
@property (nonatomic) CGFloat haloWidth;
@property (nonatomic) float haloOpacity;

/// Starts/stops the rotation; stopped while the search row is hidden.
- (void)startAnimating;
- (void)stopAnimating;

/// Brief brightening of the halo, e.g. on every keystroke.
- (void)pulse;

@end

/// How far the glow view extends past the pill on each side.
extern const CGFloat ClipSearchGlowOutset;

NS_ASSUME_NONNULL_END
