// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import <AppKit/AppKit.h>

#include "pulse_history.h"

NS_ASSUME_NONNULL_BEGIN

/// Area + line chart over one or two history buffers (oldest left, newest
/// right). NAN samples break the line. Redraws only via needsDisplay.
@interface PulseChartView : NSView

/// b may be NULL. maxValue <= 0 → auto (max of both, min 1). Draws only; never retains pointers
/// past the call — copies the ≤120 doubles into ivars.
- (void)setPrimary:(const PulseHistory *)a secondary:(nullable const PulseHistory *)b maxValue:(double)maxValue;

@end

NS_ASSUME_NONNULL_END
