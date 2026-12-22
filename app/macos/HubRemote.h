// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import <AppKit/AppKit.h>

#import "AppStatusItem.h"

NS_ASSUME_NONNULL_BEGIN

/// The Hub's side of the module-app channel (hub_ipc.h, this Hub's channel only). Tracks what
/// each running app announced, forwards icon switches, and turns Mic/Cam announcements into
/// status sources for the robot.
///
/// Sync model: the app owns its icon. A switch flip is a *pending* request: sent now, re-sent
/// at most once per announce until the app reports the same value, then cleared. Without a
/// pending request the Hub adopts what the app announces (e.g. after a ⌘-drag).
@interface TMTHubRemote : NSObject

@property (nonatomic, readonly) id<TMTStatusSource> micSource;   // robot mouth
@property (nonatomic, readonly) id<TMTStatusSource> camSource;   // robot antenna
/// Any announced or cleared app state changed (the Apps section refreshes).
@property (nonatomic, copy, nullable) dispatch_block_t onChange;

- (BOOL)wantsIconForApp:(NSString *)appId;
- (void)setWantsIcon:(BOOL)wants forApp:(NSString *)appId;
- (void)requestAnnouncements;
/// Listens for `seconds` for running apps that skipped a language restart (busy), then calls
/// done with their display names, sorted (empty when none).
- (void)collectDeferredLanguageFor:(NSTimeInterval)seconds then:(void (^)(NSArray<NSString *> *names))done;

@end

NS_ASSUME_NONNULL_END
