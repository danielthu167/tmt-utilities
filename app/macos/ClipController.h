// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import <AppKit/AppKit.h>

#import "ClipPickerPanel.h"
#import "SettingsSection.h"

NS_ASSUME_NONNULL_BEGIN

/// Owns the Clip module in the app: pasteboard watcher, history + store,
/// global shortcut, picker panel, paste, and its main-window settings section.
@interface ClipController : NSObject <ClipPickerDataSource, TMTSettingsSection>

- (instancetype)initWithDefaults:(NSUserDefaults *)defaults NS_DESIGNATED_INITIALIZER;
- (instancetype)init NS_UNAVAILABLE;

/// Loads history and, when enabled, starts capture and the shortcut.
- (void)start;

/// Call after wake from sleep: runs the 30-day expiry that may have been missed.
- (void)handleWake;

@end

NS_ASSUME_NONNULL_END
