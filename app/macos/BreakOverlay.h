// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import <AppKit/AppKit.h>

#import "BreakBanner.h"

NS_ASSUME_NONNULL_BEGIN

/// Tier 3: one borderless non-activating panel per NSScreen (black 45 %, NSScreenSaverWindowLevel,
/// all spaces + fullscreen auxiliary + stationary + ignores cycle, ignoresMouseEvents NO so
/// clicks outside the card do nothing); a BreakNudgeView card centred on the display that holds
/// the mouse cursor when the overlay is shown.
/// Fades in over 0.8 s unless Reduce Motion. Keyboard input stays with the app behind.
@interface BreakOverlay : NSObject
- (instancetype)initWithOnAction:(void (^)(BreakAction action))onAction;
- (void)showWithMessage:(NSString *)message;
/// Updates the card's text while shown.
@property (nonatomic, copy) NSString *message;
@property (nonatomic, readonly, getter=isShown) BOOL shown;
- (void)close;
@end

NS_ASSUME_NONNULL_END
