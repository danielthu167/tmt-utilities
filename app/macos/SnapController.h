// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import <AppKit/AppKit.h>

#import "SettingsSection.h"

NS_ASSUME_NONNULL_BEGIN

/// Owns the Snap module in the app: hotkeys, settings section, Screen Recording
/// permission, area/full-screen capture, save to Desktop + clipboard.
@interface SnapController : NSObject <TMTSettingsSection>

- (instancetype)initWithDefaults:(NSUserDefaults *)defaults NS_DESIGNATED_INITIALIZER;
- (instancetype)init NS_UNAVAILABLE;

/// Registers the hotkeys when Snap is enabled and supported (macOS 14+).
- (void)start;

/// Set by the app layer: other modules' windows picked like ordinary windows even when
/// their level would hide them (a fullscreen view at screen-saver level). nil = none.
@property (nonatomic, copy, nullable) NSArray<NSNumber *> *(^pickableWindowIDs)(void);

/// TMT_URL_SCHEME://receipt: the clipboard image framed as a receipt, saved to the Desktop and
/// copied back (SnapReceipt.h); an alert says why when it fails. NO for any other URL.
- (BOOL)handleURL:(NSURL *)url;

@end

NS_ASSUME_NONNULL_END
