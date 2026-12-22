// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import <AppKit/AppKit.h>

#import "AppStatusItem.h"
#import "HubLink.h"
#import "SettingsSection.h"

NS_ASSUME_NONNULL_BEGIN

/// Owns the Cam module in the app: shows when any camera is in use (the
/// robot's antenna tip turns red), optionally notifies when one turns on, and
/// its settings section. macOS cannot switch cameras off, so there is no toggle.
@interface CamController : NSObject <TMTSettingsSection, TMTStatusSource, TMTHubStateSource>

@property (nonatomic, copy, nullable) dispatch_block_t statusChanged;

- (instancetype)initWithDefaults:(NSUserDefaults *)defaults NS_DESIGNATED_INITIALIZER;
- (instancetype)init NS_UNAVAILABLE;

- (void)start;
- (void)handleQuit;

@end

NS_ASSUME_NONNULL_END
