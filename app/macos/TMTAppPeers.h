// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import <AppKit/AppKit.h>

#include "hub_ipc.h"

NS_ASSUME_NONNULL_BEGIN

/// The other TMT module apps on the same channel (prod or beta), found by bundle id.
/// Used where two modules that once shared a process now talk across apps.

/// This app runs on the beta channel (its bundle id ends in ".beta").
BOOL TMTPeerBetaChannel(void);

/// "com.tmt.utilities.<appId>[.beta]" on this app's channel; nil for an unknown id.
NSString *_Nullable TMTPeerBundleId(NSString *appId);

BOOL TMTPeerInstalled(NSString *appId);
BOOL TMTPeerRunning(NSString *appId);
BOOL TMTPeerIsFrontmost(NSString *appId);

/// Launches the peer in the background (no activation). completion runs on the main queue
/// with YES once macOS has started it.
void TMTPeerLaunch(NSString *appId, void (^completion)(BOOL launched));

/// On-screen windows of the running peer that exactly cover a display (e.g. Wave's
/// fullscreen view). Empty when the peer is not running.
NSArray<NSNumber *> *TMTPeerFullscreenWindowIDs(NSString *appId);

/// Distributed notification name of msg on this app's channel.
NSString *_Nullable TMTPeerMessageName(HubMessage msg);

NS_ASSUME_NONNULL_END
