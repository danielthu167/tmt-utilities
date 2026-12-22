// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import "TMTLanguage.h"

#include "hub_catalog.h"

static NSString *const kAppleLanguages = @"AppleLanguages";

static BOOL IsBeta(void)
{
    return [NSBundle.mainBundle.bundleIdentifier hasSuffix:@".beta"];
}

/// The override for a language; nil = none (follow macOS).
static NSArray<NSString *> *Override(HubLanguage language)
{
    switch (language) {
    case HUB_LANG_EN:
        return @[ @"en" ];
    case HUB_LANG_VI:
        return @[ @"vi" ];
    default:
        return nil;
    }
}

@implementation TMTLanguage

+ (HubLanguage)current
{
    NSString *bundleId = NSBundle.mainBundle.bundleIdentifier;
    NSArray *languages = bundleId ? [NSUserDefaults.standardUserDefaults persistentDomainForName:bundleId][kAppleLanguages] : nil;
    id first = [languages isKindOfClass:NSArray.class] ? languages.firstObject : nil;
    if (![first isKindOfClass:NSString.class])
        return HUB_LANG_SYSTEM;
    if ([first hasPrefix:@"en"])
        return HUB_LANG_EN;
    if ([first hasPrefix:@"vi"])
        return HUB_LANG_VI;
    return HUB_LANG_SYSTEM;
}

+ (BOOL)apply:(HubLanguage)language
{
    if (language == [self current])
        return NO;
    NSArray *value = Override(language);
    if (value)
        [NSUserDefaults.standardUserDefaults setObject:value forKey:kAppleLanguages];
    else
        [NSUserDefaults.standardUserDefaults removeObjectForKey:kAppleLanguages];
    return YES;
}

+ (BOOL)applyToChannelApps:(HubLanguage)language
{
    NSString *own = NSBundle.mainBundle.bundleIdentifier;
    NSArray *override = Override(language);
    BOOL changed = NO;
    for (size_t i = 0; i < HUB_APP_COUNT; i++) {
        char buf[64];
        if (hub_bundle_id(hub_app_at(i), IsBeta() ? 1 : 0, buf, sizeof buf) != 0)
            continue;
        NSString *bundleId = @(buf);
        if ([bundleId isEqualToString:own])
            continue;
        CFStringRef appId = (__bridge CFStringRef)bundleId;
        id stored = CFBridgingRelease(CFPreferencesCopyAppValue((__bridge CFStringRef)kAppleLanguages, appId));
        if (stored == override || [stored isEqual:override])
            continue;
        CFPreferencesSetAppValue((__bridge CFStringRef)kAppleLanguages, (__bridge CFPropertyListRef)override, appId);
        CFPreferencesAppSynchronize(appId);
        changed = YES;
    }
    return [self apply:language] || changed;
}

+ (void)postLanguage:(HubLanguage)language relaunch:(BOOL)relaunch
{
    char name[64];
    if (hub_message_name(HUB_MSG_SET_LANGUAGE, IsBeta() ? 1 : 0, name, sizeof name) != 0)
        return;
    [NSDistributedNotificationCenter.defaultCenter postNotificationName:@(name)
                                                                 object:nil
                                                               userInfo:@{ @HUB_KEY_LANGUAGE: @(hub_language_code(language)),
                                                                           @HUB_KEY_RELAUNCH: @(relaunch) }
                                                     deliverImmediately:YES];
}

static BOOL (^sBusy)(void);
static id sRelaunchObserver;   // the armed WillTerminate observer of +relaunch, nil when none

+ (BOOL (^)(void))busy
{
    return sBusy;
}

+ (void)setBusy:(BOOL (^)(void))busy
{
    sBusy = [busy copy];
}

/// Arms the restart for the next quit.
static void ArmRelaunch(void)
{
    // Start the new copy only once this one is really quitting (nothing cancelled it), and wait
    // for LaunchServices to take the request before the process exits.
    // One armed observer at most: a second Restart Now replaces the first, so one copy starts.
    if (sRelaunchObserver)
        [NSNotificationCenter.defaultCenter removeObserver:sRelaunchObserver];
    __block id observer = [NSNotificationCenter.defaultCenter
        addObserverForName:NSApplicationWillTerminateNotification object:NSApp queue:nil
                usingBlock:^(NSNotification *note) {
        (void)note;
        if (sRelaunchObserver != observer)
            return;
        [NSNotificationCenter.defaultCenter removeObserver:observer];
        sRelaunchObserver = nil;
        NSWorkspaceOpenConfiguration *config = [NSWorkspaceOpenConfiguration configuration];
        config.createsNewApplicationInstance = YES;
        dispatch_semaphore_t sent = dispatch_semaphore_create(0);
        [NSWorkspace.sharedWorkspace openApplicationAtURL:NSBundle.mainBundle.bundleURL
                                            configuration:config
                                        completionHandler:^(NSRunningApplication *app, NSError *error) {
            (void)app;
            (void)error;
            dispatch_semaphore_signal(sent);
        }];
        dispatch_semaphore_wait(sent, dispatch_time(DISPATCH_TIME_NOW, 3 * NSEC_PER_SEC));
    }];
    sRelaunchObserver = observer;
    // Still armed after this: the quit was cancelled or deferred. Disarm, so a later ordinary
    // quit does not start the app again (a quit deferred longer than this goes without the
    // restart). Scheduled before the quit: terminate: either never returns or returns at once.
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 5 * NSEC_PER_SEC), dispatch_get_main_queue(), ^{
        if (sRelaunchObserver != observer)
            return;
        [NSNotificationCenter.defaultCenter removeObserver:observer];
        sRelaunchObserver = nil;
    });
}

+ (BOOL)relaunch
{
    if (sBusy && sBusy())
        return NO;
    [NSUserDefaults.standardUserDefaults synchronize];
    ArmRelaunch();
    [NSApp terminate:nil];
    return YES;
}

+ (void)relaunchAfterQuit
{
    ArmRelaunch();
}

+ (void)showDeferred:(NSArray<NSString *> *)names
{
    NSAlert *alert = [[NSAlert alloc] init];
    alert.messageText = NSLocalizedString(@"alert.language.deferred", nil);
    alert.informativeText = [NSString stringWithFormat:NSLocalizedString(@"alert.language.deferred.message", nil),
                                                       [names componentsJoinedByString:@", "]];
    [alert addButtonWithTitle:NSLocalizedString(@"alert.ok", nil)];
    [NSApp activateIgnoringOtherApps:YES];
    [alert runModal];
}

+ (void)showBusy
{
    NSAlert *alert = [[NSAlert alloc] init];
    alert.messageText = NSLocalizedString(@"alert.language.busy", nil);
    alert.informativeText = NSLocalizedString(@"alert.language.message", nil);
    [alert addButtonWithTitle:NSLocalizedString(@"alert.ok", nil)];
    [NSApp activateIgnoringOtherApps:YES];
    [alert runModal];
}

+ (NSPopUpButton *)popUpWithTarget:(id)target action:(SEL)action
{
    NSPopUpButton *popUp = [[NSPopUpButton alloc] initWithFrame:NSZeroRect pullsDown:NO];
    NSArray *items = @[
        @[ @(HUB_LANG_EN), [@"🇬🇧 " stringByAppendingString:NSLocalizedString(@"general.language.en", nil)] ],
        @[ @(HUB_LANG_VI), [@"🇻🇳 " stringByAppendingString:NSLocalizedString(@"general.language.vi", nil)] ],
        @[ @(HUB_LANG_SYSTEM), [@"🖥 " stringByAppendingString:NSLocalizedString(@"general.language.system", nil)] ],
    ];
    for (NSArray *item in items) {
        [popUp addItemWithTitle:item[1]];
        popUp.lastItem.tag = [item[0] integerValue];
    }
    popUp.target = target;
    popUp.action = action;
    return popUp;
}

+ (void)askRelaunchThen:(void (^)(BOOL now))done
{
    NSAlert *alert = [[NSAlert alloc] init];
    alert.messageText = NSLocalizedString(@"alert.language.title", nil);
    alert.informativeText = NSLocalizedString(@"alert.language.message", nil);
    [alert addButtonWithTitle:NSLocalizedString(@"alert.language.restart", nil)];
    [alert addButtonWithTitle:NSLocalizedString(@"alert.language.later", nil)];
    [NSApp activateIgnoringOtherApps:YES];
    done([alert runModal] == NSAlertFirstButtonReturn);
}

@end
