// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import <AppKit/AppKit.h>

NS_ASSUME_NONNULL_BEGIN

/// Big 3-2-1 bubble centred on a screen before recording starts.
@interface RecCountdownWindow : NSPanel

- (instancetype)initOnScreen:(NSScreen *)screen;
- (void)showNumber:(unsigned)n;   // 3, 2, 1

@end

NS_ASSUME_NONNULL_END
