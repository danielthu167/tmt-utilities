// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import <AppKit/AppKit.h>

#include <stdint.h>

NS_ASSUME_NONNULL_BEGIN

/// The break: borderless windows on every screen at NSScreenSaverWindowLevel (all spaces,
/// fullscreen auxiliary, stationary, ignores cycle), app activated while shown and the
/// previous app refocused after. The screen holding the mouse cursor shows the countdown ring + MM:SS, the
/// breathing circle, the eye-rest card and the tip card, Play Music and End Break; the others
/// show the dim background and the countdown only. Esc does nothing.
@interface BreakScreenWindow : NSObject

- (instancetype)initWithLengthMs:(uint64_t)lengthMs
                          tipKey:(NSString *)tipKey
                      showsMusic:(BOOL)showsMusic
                           onEnd:(dispatch_block_t)onEnd
                         onMusic:(dispatch_block_t)onMusic NS_DESIGNATED_INITIALIZER;
- (instancetype)init NS_UNAVAILABLE;

- (void)show;
/// Text via break_format_clock, ring strokeEnd, eye card.
- (void)updateLeftMs:(uint64_t)leftMs;
- (void)hideMusicButton;
/// "Break done…" for 3 s, fade, close, refocus.
- (void)finishThenClose;
- (void)close;

@end

NS_ASSUME_NONNULL_END
