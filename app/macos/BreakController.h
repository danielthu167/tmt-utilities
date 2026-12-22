// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import <AppKit/AppKit.h>

#import "AppStatusItem.h"
#import "SettingsSection.h"

NS_ASSUME_NONNULL_BEGIN

/// Owns the Break module in the app: counts real active time (break_timer), reads the idle,
/// call, sharing and fullscreen signals (BreakSignals) only when the timer needs them, and
/// nudges in three steps — the menu bar icon turns orange, a soft banner (BreakBanner), a dimmed
/// overlay (BreakOverlay) — then runs the break screen (BreakScreenWindow) and the optional
/// music (BreakMusic). Today's totals persist through BreakStore. Main thread only.
@interface BreakController : NSObject <TMTSettingsSection, TMTStatusSource>

@property (nonatomic, copy, nullable) dispatch_block_t statusChanged;

- (instancetype)initWithDefaults:(NSUserDefaults *)defaults NS_DESIGNATED_INITIALIZER;
- (instancetype)init NS_UNAVAILABLE;

- (void)start;
- (void)handleQuit;
- (void)handleWake;
/// YES while a break screen is up (a language restart waits for it).
- (BOOL)isBusy;

@end

NS_ASSUME_NONNULL_END
