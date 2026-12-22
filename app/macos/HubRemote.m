// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import "HubRemote.h"

#include "hub_catalog.h"
#include "hub_ipc.h"
#import "HubDefaults.h"

static NSString *HubName(HubMessage msg, BOOL beta)
{
    char buf[64];
    return hub_message_name(msg, beta ? 1 : 0, buf, sizeof buf) == 0 ? @(buf) : nil;
}

/// Robot slot fed by one module app's announcements.
@interface TMTRemoteStatusSource : NSObject <TMTStatusSource>
@property (nonatomic) HubAppState state;
@property (nonatomic, copy, nullable) dispatch_block_t statusChanged;
@end

@implementation TMTRemoteStatusSource

- (void)setState:(HubAppState)state
{
    if (state == _state)
        return;
    _state = state;
    if (self.statusChanged)
        self.statusChanged();
}

/// Same colors as MicController / CamController show in their own icons.
- (nullable NSColor *)statusBadgeColor
{
    switch (_state) {
    case HUB_STATE_MIC_MUTED:
    case HUB_STATE_CAM_IN_USE:
        return NSColor.systemRedColor;
    case HUB_STATE_MIC_LIVE:
        return [NSColor colorWithSRGBRed:0.20 green:0.85 blue:1.00 alpha:1];
    default:
        return nil;
    }
}

- (nullable NSString *)statusDescription
{
    switch (_state) {
    case HUB_STATE_MIC_MUTED:
        return NSLocalizedString(@"menu.mic.status.muted", nil);
    case HUB_STATE_MIC_LIVE:
        return NSLocalizedString(@"menu.mic.status.live", nil);
    case HUB_STATE_CAM_IN_USE:
        return NSLocalizedString(@"menu.cam.status.inUse", nil);
    default:
        return nil;
    }
}

@end

@implementation TMTHubRemote {
    BOOL _beta;
    TMTRemoteStatusSource *_mic;
    TMTRemoteStatusSource *_cam;
    NSMutableDictionary<NSString *, NSNumber *> *_announcedIcon;   // app id -> last reported
    NSMutableDictionary<NSString *, NSNumber *> *_pendingIcon;     // app id -> user's request
    NSMutableSet<NSString *> *_resent;                             // pending already re-sent once
}

- (instancetype)init
{
    if ((self = [super init])) {
        _beta = [NSBundle.mainBundle.bundleIdentifier hasSuffix:@".beta"];
        _mic = [[TMTRemoteStatusSource alloc] init];
        _cam = [[TMTRemoteStatusSource alloc] init];
        _announcedIcon = [NSMutableDictionary dictionary];
        _pendingIcon = [NSMutableDictionary dictionary];
        _resent = [NSMutableSet set];
        [NSDistributedNotificationCenter.defaultCenter addObserver:self
                                                          selector:@selector(appAnnounced:)
                                                              name:HubName(HUB_MSG_ANNOUNCE, _beta)
                                                            object:nil];
        [NSWorkspace.sharedWorkspace.notificationCenter addObserver:self
                                                           selector:@selector(appTerminated:)
                                                               name:NSWorkspaceDidTerminateApplicationNotification
                                                             object:nil];
        [self requestAnnouncements];
    }
    return self;
}

- (void)dealloc
{
    [NSDistributedNotificationCenter.defaultCenter removeObserver:self];
    [NSWorkspace.sharedWorkspace.notificationCenter removeObserver:self];
}

- (id<TMTStatusSource>)micSource
{
    return _mic;
}

- (id<TMTStatusSource>)camSource
{
    return _cam;
}

static NSString *StoredKey(NSString *appId)
{
    return [@"hub.icon." stringByAppendingString:appId];
}

- (BOOL)wantsIconForApp:(NSString *)appId
{
    NSNumber *value = _pendingIcon[appId] ?: _announcedIcon[appId];
    if (value)
        return value.boolValue;
    id stored = [NSUserDefaults.standardUserDefaults objectForKey:StoredKey(appId)];
    if ([stored isKindOfClass:NSNumber.class])
        return [stored boolValue];
    // Nothing stored: what the app itself starts with, loaded from AppDefaults.plist.
    const HubAppDefaults *def = hub_defaults_app(HubDefaultsShared(), appId.UTF8String);
    return def ? def->show_icon != 0 : hub_app_icon_default(appId.UTF8String) != 0;
}

- (void)setWantsIcon:(BOOL)wants forApp:(NSString *)appId
{
    [NSUserDefaults.standardUserDefaults setBool:wants forKey:StoredKey(appId)];
    NSNumber *announced = _announcedIcon[appId];
    if (announced && announced.boolValue == wants) {
        [_pendingIcon removeObjectForKey:appId];
        [_resent removeObject:appId];
        return;
    }
    _pendingIcon[appId] = @(wants);   // sent now, and at most once more when the app announces
    [_resent removeObject:appId];
    [self sendIcon:wants toApp:appId];
}

- (void)sendIcon:(BOOL)visible toApp:(NSString *)appId
{
    [NSDistributedNotificationCenter.defaultCenter postNotificationName:HubName(HUB_MSG_SET_ICON, _beta)
                                                                 object:nil
                                                               userInfo:@{ @HUB_KEY_APP: appId,
                                                                           @HUB_KEY_ICON: @(visible) }
                                                     deliverImmediately:YES];
}

- (void)requestAnnouncements
{
    [NSDistributedNotificationCenter.defaultCenter postNotificationName:HubName(HUB_MSG_REQUEST, _beta)
                                                                 object:nil
                                                               userInfo:nil
                                                     deliverImmediately:YES];
}

- (void)collectDeferredLanguageFor:(NSTimeInterval)seconds then:(void (^)(NSArray<NSString *> *names))done
{
    NSMutableSet<NSString *> *names = [NSMutableSet set];
    __weak TMTHubRemote *weakSelf = self;
    id observer = [NSDistributedNotificationCenter.defaultCenter
        addObserverForName:HubName(HUB_MSG_LANGUAGE_DEFERRED, _beta) object:nil queue:NSOperationQueue.mainQueue
                usingBlock:^(NSNotification *note) {
        NSString *appId = note.userInfo[@HUB_KEY_APP];
        const HubApp *app = [appId isKindOfClass:NSString.class] ? hub_app_find(appId.UTF8String) : NULL;
        if (app && [weakSelf isRunning:appId])
            [names addObject:@(app->name)];
    }];
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(seconds * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
        [NSDistributedNotificationCenter.defaultCenter removeObserver:observer];
        done([names.allObjects sortedArrayUsingSelector:@selector(localizedStandardCompare:)]);
    });
}

- (void)appAnnounced:(NSNotification *)notification
{
    NSDictionary *info = notification.userInfo;
    NSString *appId = info[@HUB_KEY_APP];
    NSNumber *icon = info[@HUB_KEY_ICON];
    NSString *stateName = info[@HUB_KEY_STATE];
    if (![appId isKindOfClass:NSString.class] || !hub_app_find(appId.UTF8String) ||
        ![icon isKindOfClass:NSNumber.class])
        return;

    _announcedIcon[appId] = icon;
    NSNumber *pending = _pendingIcon[appId];
    if (pending && pending.boolValue != icon.boolValue && ![_resent containsObject:appId]) {
        [_resent addObject:appId];   // one retry (app was closed or missed it), never a loop
        [self sendIcon:pending.boolValue toApp:appId];
    } else {
        [_pendingIcon removeObjectForKey:appId];   // matched, or the app would not apply it
        [_resent removeObject:appId];
        [NSUserDefaults.standardUserDefaults setBool:icon.boolValue forKey:StoredKey(appId)];
    }

    // Mic/Cam dots are a privacy indicator: take them only from this channel's app that is
    // really running (any local process can post these notifications).
    HubAppState state = hub_state_parse([stateName isKindOfClass:NSString.class] ? stateName.UTF8String : NULL);
    if (![self isRunning:appId])
        state = HUB_STATE_NONE;
    if ([appId isEqualToString:@"mic"])
        _mic.state = state;
    else if ([appId isEqualToString:@"cam"])
        _cam.state = state;
    if (self.onChange)
        self.onChange();
}

- (BOOL)isRunning:(NSString *)appId
{
    char buf[64];
    if (hub_bundle_id(hub_app_find(appId.UTF8String), _beta ? 1 : 0, buf, sizeof buf) != 0)
        return NO;
    return [NSRunningApplication runningApplicationsWithBundleIdentifier:@(buf)].count > 0;
}

/// A module app of this Hub's channel quit: its robot dot goes away.
- (void)appTerminated:(NSNotification *)notification
{
    NSRunningApplication *app = notification.userInfo[NSWorkspaceApplicationKey];
    NSString *bundleId = app.bundleIdentifier;
    if (!bundleId)
        return;
    for (size_t i = 0; i < HUB_APP_COUNT; i++) {
        char buf[64];
        const HubApp *entry = hub_app_at(i);
        if (hub_bundle_id(entry, _beta ? 1 : 0, buf, sizeof buf) != 0 || ![bundleId isEqualToString:@(buf)])
            continue;
        NSString *appId = @(entry->id);
        [_announcedIcon removeObjectForKey:appId];
        [_resent removeObject:appId];
        if ([appId isEqualToString:@"mic"])
            _mic.state = HUB_STATE_NONE;
        else if ([appId isEqualToString:@"cam"])
            _cam.state = HUB_STATE_NONE;
        if (self.onChange)
            self.onChange();
        return;
    }
}

@end
