// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import <Foundation/Foundation.h>

NS_ASSUME_NONNULL_BEGIN

/// What an app's code signature (and that of its embedded extensions and login items) says
/// about where it keeps data. Read from the static code, nothing is executed.
@interface SweepSignature : NSObject
/// Accepted app groups (sweep_group_id_is_accepted) of the app and its embedded code.
@property (nonatomic, readonly) NSArray<NSString *> *groups;
/// Bundle ids of Contents/PlugIns/*.appex and Contents/Library/LoginItems/*.app.
@property (nonatomic, readonly) NSArray<NSString *> *embeddedIDs;
/// com.apple.developer.networking.networkextension on the app or embedded code.
@property (nonatomic, readonly) BOOL networkExtension;
@end

/// Blocking (reads the bundle): call off the main thread. Never nil; empty when unsigned.
/// Cached by bundle path + modification date, so a re-read of an unchanged app is free.
SweepSignature *SweepReadSignature(NSURL *appURL);

/// Ownership index of the installed apps: bundle path → signature (declared groups, embedded
/// ids). Blocking: build it once per app-list load off the main thread, then reuse it.
NSDictionary<NSString *, SweepSignature *> *SweepBuildOwnershipIndex(NSArray<NSURL *> *appURLs);

NS_ASSUME_NONNULL_END
