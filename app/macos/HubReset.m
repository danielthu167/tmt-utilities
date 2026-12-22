// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import "HubReset.h"

#import "TMTReset.h"

#include <errno.h>
#include <signal.h>
#include <unistd.h>
#include "hub_catalog.h"
#include "hub_ipc.h"

static const NSTimeInterval kQuitWait = 10;    // an app saving state on quit
static const NSTimeInterval kResetWait = 10;   // an app started with HUB_RESET_ARG
static const NSTimeInterval kPrivacyResetTimeout = 15;
static NSString *const kTccutil = @"/usr/bin/tccutil";

static BOOL sRunning;

/// Polls done every 0.2 s until it returns YES (YES) or timeout passes (NO).
static BOOL WaitUntil(NSTimeInterval timeout, BOOL (^done)(void))
{
    NSDate *deadline = [NSDate dateWithTimeIntervalSinceNow:timeout];
    while (!done()) {
        if (deadline.timeIntervalSinceNow <= 0)
            return NO;
        usleep(200 * 1000);
    }
    return YES;
}

/// Process ids of the running copies of bundleId (fresh from the system, safe off the main thread).
static NSArray<NSNumber *> *LivePids(NSString *bundleId)
{
    NSMutableArray<NSNumber *> *pids = [NSMutableArray array];
    for (NSRunningApplication *app in [NSRunningApplication runningApplicationsWithBundleIdentifier:bundleId])
        if (!app.terminated && app.processIdentifier > 0)
            [pids addObject:@(app.processIdentifier)];
    return pids;
}

static BOOL Exited(NSArray<NSNumber *> *pids)
{
    for (NSNumber *pid in pids)
        if (kill(pid.intValue, 0) == 0 || errno != ESRCH)
            return NO;
    return YES;
}

/// Asks every running copy to quit (it may save state first) and waits; never force-quits.
static BOOL QuitAll(NSString *bundleId)
{
    NSArray<NSNumber *> *pids = LivePids(bundleId);
    for (NSNumber *pid in pids)
        [[NSRunningApplication runningApplicationWithProcessIdentifier:pid.intValue] terminate];
    return WaitUntil(kQuitWait, ^{ return Exited(pids); });
}

/// The installed copy to use: the one in /Applications when there is one (a build folder may
/// hold another copy with the same bundle id).
static NSURL *InstalledURL(NSString *bundleId)
{
    NSArray<NSURL *> *urls = [NSWorkspace.sharedWorkspace URLsForApplicationsWithBundleIdentifier:bundleId];
    for (NSURL *url in urls)
        if ([url.path hasPrefix:@"/Applications/"])
            return url;
    return urls.firstObject;
}

static BOOL ResetDone(CFStringRef appId)
{
    CFPreferencesAppSynchronize(appId);
    id done = CFBridgingRelease(CFPreferencesCopyAppValue(CFSTR(HUB_RESET_DONE_KEY), appId));
    return [done isKindOfClass:NSNumber.class] && [done boolValue];
}

/// Starts the app with HUB_RESET_ARG and waits for its "done" flag, not for the launch result
/// (the app exits before it ever checks in). A copy that does not know the argument opens as
/// usual: it is quit again and the step fails.
static BOOL RunResetLaunch(NSURL *url, NSString *bundleId)
{
    CFStringRef appId = (__bridge CFStringRef)bundleId;
    CFPreferencesSetAppValue(CFSTR(HUB_RESET_DONE_KEY), NULL, appId);
    CFPreferencesAppSynchronize(appId);
    NSWorkspaceOpenConfiguration *config = [NSWorkspaceOpenConfiguration configuration];
    config.arguments = @[ @HUB_RESET_ARG ];
    config.activates = NO;
    config.addsToRecentItems = NO;
    config.promptsUserIfNeeded = NO;
    [NSWorkspace.sharedWorkspace openApplicationAtURL:url configuration:config
                                    completionHandler:^(NSRunningApplication *app, NSError *error) {
        (void)app;
        (void)error;
    }];
    BOOL done = WaitUntil(kResetWait, ^{ return ResetDone(appId); });
    // Settings are cleared next: the copy must be gone so it cannot write them back.
    if (!done || !WaitUntil(kQuitWait, ^{ return (BOOL)(LivePids(bundleId).count == 0); })) {
        QuitAll(bundleId);
        return NO;
    }
    return YES;
}

static void OpenInBackground(NSURL *url)
{
    NSWorkspaceOpenConfiguration *config = [NSWorkspaceOpenConfiguration configuration];
    config.activates = NO;
    [NSWorkspace.sharedWorkspace openApplicationAtURL:url configuration:config completionHandler:nil];
}

@implementation TMTHubReset

+ (BOOL)running
{
    return sRunning;
}

+ (BOOL)resetPrivacyOf:(NSString *)bundleId
{
    NSTask *task = [[NSTask alloc] init];
    task.executableURL = [NSURL fileURLWithPath:kTccutil];
    task.arguments = @[ @"reset", @"All", bundleId ];
    task.standardInput = NSFileHandle.fileHandleWithNullDevice;
    task.standardOutput = NSFileHandle.fileHandleWithNullDevice;
    task.standardError = NSFileHandle.fileHandleWithNullDevice;
    dispatch_semaphore_t exited = dispatch_semaphore_create(0);
    task.terminationHandler = ^(NSTask *t) {
        (void)t;
        dispatch_semaphore_signal(exited);
    };
    if (![task launchAndReturnError:NULL])
        return NO;
    if (dispatch_semaphore_wait(exited, dispatch_time(DISPATCH_TIME_NOW, (int64_t)(kPrivacyResetTimeout * NSEC_PER_SEC)))) {
        [task terminate];
        dispatch_semaphore_wait(exited, dispatch_time(DISPATCH_TIME_NOW, 2 * NSEC_PER_SEC));
        return NO;
    }
    return task.terminationReason == NSTaskTerminationReasonExit && task.terminationStatus == 0;
}

+ (BOOL)isSessionEndQuit:(NSAppleEventDescriptor *)event
{
    if (!event || event.eventClass != kCoreEventClass || event.eventID != kAEQuitApplication)
        return NO;
    // The reason comes as a parameter; some senders set it as an attribute instead.
    NSAppleEventDescriptor *reason = [event paramDescriptorForKeyword:kAEQuitReason];
    if (!reason)
        reason = [event attributeDescriptorForKeyword:kAEQuitReason];
    switch (reason ? reason.enumCodeValue : 0) {
    case kAELogOut:
    case kAEReallyLogOut:
    case kAEShowRestartDialog:
    case kAEShowShutdownDialog:
    case kAERestart:
    case kAEShutDown:
        return YES;
    default:
        return NO;
    }
}

+ (void)resetChannelAppsThen:(void (^)(NSArray<NSString *> *failed))completion
{
    sRunning = YES;
    BOOL beta = [NSBundle.mainBundle.bundleIdentifier hasSuffix:@".beta"];
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        NSMutableArray<NSString *> *failed = [NSMutableArray array];
        NSMutableArray<NSURL *> *reopen = [NSMutableArray array];
        for (size_t i = 0; i < HUB_APP_COUNT; i++) {
            const HubApp *app = hub_app_at(i);
            char buf[64];
            if (hub_bundle_id(app, beta ? 1 : 0, buf, sizeof buf) != 0)
                continue;
            NSString *bundleId = @(buf);
            NSURL *url = InstalledURL(bundleId);
            if (!url)
                continue;   // not installed
            NSString *name = beta ? [NSString stringWithFormat:@"%s Beta", app->name] : @(app->name);
            BOOL wasRunning = LivePids(bundleId).count > 0;
            if (!QuitAll(bundleId)) {
                [failed addObject:name];   // still running: left untouched
                continue;
            }
            BOOL ok = RunResetLaunch(url, bundleId);
            TMTResetClearDefaults(bundleId);   // also for a copy that did not reset itself
            ok = [self resetPrivacyOf:bundleId] && ok;
            if (!ok)
                [failed addObject:name];
            if (wasRunning)
                [reopen addObject:url];
        }
        for (NSURL *url in reopen)
            OpenInBackground(url);
        dispatch_async(dispatch_get_main_queue(), ^{
            sRunning = NO;
            completion(failed);
        });
    });
}

@end
