// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import <AppKit/AppKit.h>

#import "SettingsSection.h"

NS_ASSUME_NONNULL_BEGIN

/// Owns the Term module in the app: a sidebar of SSH hosts (encrypted vault) and serial ports,
/// and tabs — SSH terminals, SFTP file browsers plus one serial terminal tab (port list with hot-plug, line
/// settings, ASCII/HEX view, send box with history and macros, file log, plotter).
@interface TermController : NSObject <TMTSettingsSection>

- (instancetype)initWithDefaults:(NSUserDefaults *)defaults NS_DESIGNATED_INITIALIZER;
- (instancetype)init NS_UNAVAILABLE;

- (void)handleQuit;
/// A serial port is connected or an SSH or SFTP tab is open.
- (BOOL)isBusy;

@end

NS_ASSUME_NONNULL_END
