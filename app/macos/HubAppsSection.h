// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import <AppKit/AppKit.h>

#import "SettingsSection.h"

@class TMTHubRemote;

NS_ASSUME_NONNULL_BEGIN

/// Hub section: one row per TMT module app (hub-core catalog) with its install and running
/// state, an Open button and a switch for the app's menu bar icon. Refreshes when apps launch or quit; no polling.
@interface HubAppsSection : NSObject <TMTSettingsSection>
- (instancetype)initWithRemote:(TMTHubRemote *)remote NS_DESIGNATED_INITIALIZER;
- (instancetype)init NS_UNAVAILABLE;
@end

NS_ASSUME_NONNULL_END
