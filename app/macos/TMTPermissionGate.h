// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import <AppKit/AppKit.h>

#import "TMTPrivacy.h"

NS_ASSUME_NONNULL_BEGIN

/// One permission an app cannot work without: its row title, the System Settings pane that
/// grants it, and a cheap check (it runs every second while the gate is started).
@interface TMTPermissionRequirement : NSObject
@property (nonatomic, readonly, copy) NSString *title;
@property (nonatomic, readonly) TMTPrivacyPane pane;
@property (nonatomic, readonly, copy) BOOL (^check)(void);
+ (instancetype)requirementWithTitle:(NSString *)title pane:(TMTPrivacyPane)pane check:(BOOL (^)(void))check;
@end

/// A blocking "Permissions needed" window: one row per missing-or-granted permission with an
/// Open Settings button, and Quit; there is no way to skip it. It polls about once a second:
/// once every permission is granted it closes and calls onReady; when one is lost while the
/// app runs it calls onLost and shows again. It never asks macOS for a prompt itself, so it
/// never shows in the same step as a system dialog.
@interface TMTPermissionGate : NSObject
- (instancetype)initWithRequirements:(NSArray<TMTPermissionRequirement *> *)requirements
                             onReady:(void (^)(void))onReady
                              onLost:(void (^)(void))onLost NS_DESIGNATED_INITIALIZER;
- (instancetype)init NS_UNAVAILABLE;
/// Checks now (onReady at once when all are granted, else the window), then polls.
- (void)start;
/// Stops polling and closes the window.
- (void)stop;
/// Checks now instead of at the next poll.
- (void)recheck;
@end

NS_ASSUME_NONNULL_END
