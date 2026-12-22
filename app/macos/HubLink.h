// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import <Foundation/Foundation.h>

#import "AppStatusItem.h"

#include "hub_ipc.h"

NS_ASSUME_NONNULL_BEGIN

/// NSUserDefaults key every module app keeps: its own menu bar icon is shown (default YES).
extern NSString *const TMTHubMenuBarIconKey;

/// A module whose state the Hub's robot shows (Mic: mouth, Cam: antenna).
@protocol TMTHubStateSource <NSObject>
- (HubAppState)hubState;
@end

/// A module app's side of the Hub channel (hub_ipc.h, distributed notifications, own channel
/// only): announces {app, icon, state} at launch, on change and on the Hub's request, and
/// applies the Hub's set-icon. The app stays the source of truth for its icon.
@interface TMTHubLink : NSObject

/// appId: the product id (TMT_PRODUCT_ID). The blocks read and apply the app's own menu bar
/// icon. source (Mic/Cam) adds its state; its statusChanged is chained, not replaced.
- (instancetype)initWithAppId:(NSString *)appId
                  iconVisible:(BOOL (^)(void))iconVisible
               setIconVisible:(void (^)(BOOL visible))setIconVisible
                       source:(nullable id<TMTStatusSource, TMTHubStateSource>)source NS_DESIGNATED_INITIALIZER;
- (instancetype)init NS_UNAVAILABLE;

/// Call after the app's icon changed by any path; persists the value and announces it if it
/// differs from what was last announced.
- (void)iconChanged;
- (void)announce;

@end

NS_ASSUME_NONNULL_END
