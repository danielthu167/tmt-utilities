// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import <AppKit/AppKit.h>

NS_ASSUME_NONNULL_BEGIN

/// Shared window rules of the Break overlay and break screen: the display that holds the mouse
/// cursor is the one that gets the card / full content, and every window sits at
/// NSScreenSaverWindowLevel on every Space. One instance per window set owns the chosen display.
@interface BreakWindowSupport : NSObject

/// Picks the display holding NSEvent.mouseLocation (fallback: mainScreen, then the first
/// screen), remembers it and returns it. Call on every show.
- (nullable NSScreen *)pickScreen;
/// The remembered display; picks again when it is no longer in NSScreen.screens.
- (nullable NSScreen *)chosenScreen;
/// NSScreenSaverWindowLevel + CanJoinAllSpaces; the window's other collection-behavior flags stay.
+ (void)applyLevelAndSpacesToWindow:(NSWindow *)window;

@end

NS_ASSUME_NONNULL_END
