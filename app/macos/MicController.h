// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import <AppKit/AppKit.h>

#import "AppStatusItem.h"
#import "HubLink.h"
#import "SettingsSection.h"

NS_ASSUME_NONNULL_BEGIN

/// Owns the Mic module in the app: the global mute hotkey (the only way to
/// toggle), its settings section, and its state in the app's shared menu bar
/// icon (the robot's mouth: red while muted, cyan while on).
@interface MicController : NSObject <TMTSettingsSection, TMTStatusSource, TMTHubStateSource>

@property (nonatomic, copy, nullable) dispatch_block_t statusChanged;

- (instancetype)initWithDefaults:(NSUserDefaults *)defaults NS_DESIGNATED_INITIALIZER;
- (instancetype)init NS_UNAVAILABLE;

- (void)start;
/// Called from applicationWillTerminate: unmutes when "Unmute on Quit" is on.
- (void)handleQuit;

@end

NS_ASSUME_NONNULL_END
