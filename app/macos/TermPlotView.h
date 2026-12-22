// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import <AppKit/AppKit.h>

NS_ASSUME_NONNULL_BEGIN

/// Simple serial plotter: numbers from each received line ("1.5,2", "t:20.5 h:61")
/// become up to 8 series in a fixed ring (term_plot); the y axis autoscales.
@interface TermPlotView : NSView

@property (nonatomic, getter=isPaused) BOOL paused;

/// Feeds one complete line (no terminator). Redraws at most once per display cycle.
- (void)addLine:(const unsigned char *)line length:(size_t)n;
- (void)clear;

@end

NS_ASSUME_NONNULL_END
