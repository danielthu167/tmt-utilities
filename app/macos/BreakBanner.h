// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import <AppKit/AppKit.h>

NS_ASSUME_NONNULL_BEGIN

typedef NS_ENUM(NSInteger, BreakAction) {
    BreakActionNow,
    BreakActionSnooze,
    BreakActionSkip,
};

/// Title, message and Break Now (primary) / Snooze 5 min / Skip (ghost). No key equivalents:
/// a Return typed while it appears must not start a break.
@interface BreakNudgeView : NSView
- (instancetype)initWithTitle:(NSString *)title onAction:(void (^)(BreakAction action))onAction;
/// Set only when the text changed.
@property (nonatomic, copy) NSString *message;
@end

/// Tier 2: non-activating panel (borderless + nonactivating, NSStatusWindowLevel, all spaces +
/// fullscreen auxiliary + stationary + ignores cycle, DarkAqua, TMTCardView look) at the top
/// right of NSScreen.mainScreen's visible frame, 12 pt in. Fades in over 0.3 s unless Reduce
/// Motion. Never becomes key.
@interface BreakBanner : NSPanel
- (instancetype)initWithOnAction:(void (^)(BreakAction action))onAction;
- (void)showWithMessage:(NSString *)message;
@end

/// Borderless non-activating panel that never takes the keyboard (banner, overlay).
@interface BreakQuietPanel : NSPanel
@end

/// Fade-in length unless Reduce Motion is on (then 0).
NSTimeInterval BreakFadeDuration(NSTimeInterval seconds);

NS_ASSUME_NONNULL_END
