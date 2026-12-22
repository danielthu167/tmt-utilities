// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import <AppKit/AppKit.h>

#include "hub_ipc.h"

NS_ASSUME_NONNULL_BEGIN

/// The app's UI language, kept as its own AppleLanguages override (none = follow macOS).
/// A change takes effect on the next launch.
@interface TMTLanguage : NSObject

/// Read from the app's persistent defaults domain only, so "System" means no override.
+ (HubLanguage)current;
/// Writes (or removes, for SYSTEM) the override; returns YES when it changed.
+ (BOOL)apply:(HubLanguage)language;
/// Hub: writes the override into itself and every TMT app of this channel, running or not;
/// returns YES when any of them changed.
+ (BOOL)applyToChannelApps:(HubLanguage)language;
/// Hub: tells running apps of this channel the language, and whether to restart now.
+ (void)postLanguage:(HubLanguage)language relaunch:(BOOL)relaunch;
/// Set by the app: YES while quitting would cut off work (a recording, an open session).
@property (class, nonatomic, copy, nullable) BOOL (^busy)(void);
/// Quits through the normal path and starts again once quitting is under way, so two copies
/// never run side by side. Returns NO (and does nothing) while busy.
+ (BOOL)relaunch;
/// For a quit already under way that must end in a restart (System Settings' Quit & Reopen):
/// starts again once it finishes, through the same path as +relaunch (one copy; the new copy
/// waits for this one). Unlike +relaunch it never refuses: the quit happens anyway.
+ (void)relaunchAfterQuit;
/// "Can't restart now" alert, after relaunch returned NO for a restart the user asked for.
+ (void)showBusy;
/// Hub: these apps (display names) were busy and keep the old language until they next open.
+ (void)showDeferred:(NSArray<NSString *> *)names;

/// 🇬🇧 English / 🇻🇳 Tiếng Việt / 🖥 System, item tags = HubLanguage.
+ (NSPopUpButton *)popUpWithTarget:(nullable id)target action:(nullable SEL)action;
/// "Restart now?" alert; done(YES) for Restart Now, done(NO) for Later.
+ (void)askRelaunchThen:(void (^)(BOOL now))done;

@end

NS_ASSUME_NONNULL_END
