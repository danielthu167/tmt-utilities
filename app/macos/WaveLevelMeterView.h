// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import <AppKit/AppKit.h>

NS_ASSUME_NONNULL_BEGIN

/// Slim horizontal LED level meter for the Wave fullscreen HUD: lit segments show RMS,
/// a single brighter segment marks the peak hold, and the last segment is a clip lamp.
/// Green below -12 dBFS, amber to -3, red above. Redraws only when a quantized value changes.
@interface WaveLevelMeterView : NSView

/// Values in dBFS (<= 0). Cheap to call every tick.
- (void)setRmsDb:(float)rmsDb holdDb:(float)holdDb clipping:(BOOL)clipping;

@end

NS_ASSUME_NONNULL_END
