// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import <AppKit/AppKit.h>

NS_ASSUME_NONNULL_BEGIN

/// Window background: a faint PCB layout (circuit_geom.h) with signal pulses running along a few
/// traces. Pulses run only while the window is key and visible and "Reduce motion" is off.
@interface TMTCircuitBackgroundView : NSView

/// productId picks the layout variant (TMT_PRODUCT_ID).
- (instancetype)initWithProductId:(NSString *)productId NS_DESIGNATED_INITIALIZER;
- (instancetype)initWithFrame:(NSRect)frameRect NS_UNAVAILABLE;
- (nullable instancetype)initWithCoder:(NSCoder *)coder NS_UNAVAILABLE;

@end

NS_ASSUME_NONNULL_END
