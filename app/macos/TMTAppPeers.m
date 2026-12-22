// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import "TMTAppPeers.h"

#include "hub_catalog.h"

BOOL TMTPeerBetaChannel(void)
{
    return [NSBundle.mainBundle.bundleIdentifier hasSuffix:@".beta"];
}

NSString *TMTPeerBundleId(NSString *appId)
{
    char buf[128];
    const HubApp *app = hub_app_find(appId.UTF8String);
    if (!app || hub_bundle_id(app, TMTPeerBetaChannel() ? 1 : 0, buf, sizeof buf) != 0)
        return nil;
    return @(buf);
}

BOOL TMTPeerInstalled(NSString *appId)
{
    NSString *bundleId = TMTPeerBundleId(appId);
    return bundleId && [NSWorkspace.sharedWorkspace URLForApplicationWithBundleIdentifier:bundleId] != nil;
}

static NSArray<NSRunningApplication *> *PeerProcesses(NSString *appId)
{
    NSString *bundleId = TMTPeerBundleId(appId);
    return bundleId ? [NSRunningApplication runningApplicationsWithBundleIdentifier:bundleId] : @[];
}

BOOL TMTPeerRunning(NSString *appId)
{
    return PeerProcesses(appId).count > 0;
}

BOOL TMTPeerIsFrontmost(NSString *appId)
{
    NSString *bundleId = TMTPeerBundleId(appId);
    NSString *front = NSWorkspace.sharedWorkspace.frontmostApplication.bundleIdentifier;
    return bundleId && [front isEqualToString:bundleId];
}

void TMTPeerLaunch(NSString *appId, void (^completion)(BOOL launched))
{
    NSString *bundleId = TMTPeerBundleId(appId);
    NSURL *url = bundleId ? [NSWorkspace.sharedWorkspace URLForApplicationWithBundleIdentifier:bundleId] : nil;
    if (!url) {
        completion(NO);
        return;
    }
    NSWorkspaceOpenConfiguration *config = [NSWorkspaceOpenConfiguration configuration];
    config.activates = NO;
    [NSWorkspace.sharedWorkspace openApplicationAtURL:url
                                        configuration:config
                                    completionHandler:^(NSRunningApplication *app, NSError *error) {
        BOOL launched = app != nil && error == nil;
        dispatch_async(dispatch_get_main_queue(), ^{ completion(launched); });
    }];
}

NSArray<NSNumber *> *TMTPeerFullscreenWindowIDs(NSString *appId)
{
    NSArray<NSRunningApplication *> *peers = PeerProcesses(appId);
    if (peers.count == 0)
        return @[];
    NSMutableSet<NSNumber *> *pids = [NSMutableSet set];
    for (NSRunningApplication *peer in peers)
        [pids addObject:@(peer.processIdentifier)];

    // CGWindowList bounds and CGDisplayBounds share the same top-left global coordinates.
    CGDirectDisplayID displays[16];
    uint32_t displayCount = 0;
    if (CGGetActiveDisplayList(16, displays, &displayCount) != kCGErrorSuccess)
        return @[];

    NSMutableArray<NSNumber *> *ids = [NSMutableArray array];
    CFArrayRef list = CGWindowListCopyWindowInfo(kCGWindowListOptionOnScreenOnly | kCGWindowListExcludeDesktopElements,
                                                 kCGNullWindowID);
    for (NSDictionary *info in (__bridge NSArray *)list) {
        NSNumber *owner = info[(__bridge NSString *)kCGWindowOwnerPID];
        NSNumber *number = info[(__bridge NSString *)kCGWindowNumber];
        NSDictionary *boundsDict = info[(__bridge NSString *)kCGWindowBounds];
        CGRect bounds;
        if (!owner || !number || ![pids containsObject:owner] || !boundsDict
            || !CGRectMakeWithDictionaryRepresentation((__bridge CFDictionaryRef)boundsDict, &bounds))
            continue;
        for (uint32_t i = 0; i < displayCount; i++) {
            if (CGRectEqualToRect(CGRectIntegral(bounds), CGRectIntegral(CGDisplayBounds(displays[i])))) {
                [ids addObject:number];
                break;
            }
        }
    }
    if (list)
        CFRelease(list);
    return ids;
}

NSString *TMTPeerMessageName(HubMessage msg)
{
    char buf[64];
    return hub_message_name(msg, TMTPeerBetaChannel() ? 1 : 0, buf, sizeof buf) == 0 ? @(buf) : nil;
}
