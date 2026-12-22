// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import <AppKit/AppKit.h>

NS_ASSUME_NONNULL_BEGIN

/// Hub only: Reset to Defaults for every installed TMT module app of this Hub's channel.
/// Each app is quit, started once with HUB_RESET_ARG (it forgets its settings and Launch at
/// Login), its settings are cleared again from here, its privacy permissions are reset with
/// `/usr/bin/tccutil reset All <bundle id>`, and the apps that ran before start again.
/// The Hub itself is left to the caller, which resets and relaunches it last.
@interface TMTHubReset : NSObject

/// YES from the start of a reset until its completion runs.
@property (class, nonatomic, readonly) BOOL running;

/// Works off the main thread. completion runs on the main queue with the display names of apps
/// where a step failed (empty when all went well).
+ (void)resetChannelAppsThen:(void (^)(NSArray<NSString *> *failed))completion;

/// `tccutil reset All <bundleId>`; YES when it exited with status 0.
+ (BOOL)resetPrivacyOf:(NSString *)bundleId;

/// YES when event is macOS quitting apps to log out, restart or shut down: never refused.
+ (BOOL)isSessionEndQuit:(nullable NSAppleEventDescriptor *)event;

@end

NS_ASSUME_NONNULL_END
