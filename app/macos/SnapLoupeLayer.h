// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import <QuartzCore/QuartzCore.h>

#include "snap_loupe.h"

NS_ASSUME_NONNULL_BEGIN

/// Round magnifier: pixels scaled nearest-neighbour on the GPU, a pixel grid
/// and a crosshair on the centre pixel. Contents is a frozen CGImage (Static)
/// or the latest live IOSurface (Dynamic). Place it in a flipped (top-left)
/// host; every setter disables implicit animations.
@interface SnapLoupeLayer : CALayer

- (instancetype)initWithSide:(CGFloat)side;
/// CGImageRef or IOSurfaceRef, bridged to id; nil shows black.
- (void)setImage:(nullable id)image;
/// l from snap_loupe_compute; unit is l.sample in 0..1 units of the image
/// (snap_unit_rect, top-left origin).
- (void)showLoupe:(SnapLoupe)l unitRect:(SnapRect)unit;

@end

NS_ASSUME_NONNULL_END
