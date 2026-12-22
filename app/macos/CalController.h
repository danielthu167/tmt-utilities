// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import <AppKit/AppKit.h>

#import "AppStatusItem.h"
#import "ModuleStatusItem.h"
#import "SettingsSection.h"

NS_ASSUME_NONNULL_BEGIN

/// Owns the Cal module in the app: the Vietnamese lunar calendar (cal-core) shown from the
/// menu bar icon, whose text is today's date (cal.statusFormat, cal.showTime). Main thread only.
@interface CalController : NSObject <TMTSettingsSection, TMTModuleStatusExtras>

@property (nonatomic, copy, nullable) dispatch_block_t statusChanged;
/// Shows the app window on this section (the calendar's gear); set by the app delegate.
@property (nonatomic, copy, nullable) dispatch_block_t openWindow;

- (instancetype)initWithDefaults:(NSUserDefaults *)defaults NS_DESIGNATED_INITIALIZER;
- (instancetype)init NS_UNAVAILABLE;

- (void)start;
- (void)handleWake;

@end

NS_ASSUME_NONNULL_END
