// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import <AppKit/AppKit.h>

NS_ASSUME_NONNULL_BEGIN

/// Synthesizes ⌘V into the app the user was working in. Needs the
/// Accessibility permission; without it nothing is posted.
@interface ClipPaster : NSObject
+ (BOOL)canSynthesizePaste;
+ (BOOL)pasteIntoApplication:(nullable NSRunningApplication *)app;
@end

NS_ASSUME_NONNULL_END
