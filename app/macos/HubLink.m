// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import "HubLink.h"

#import "TMTLanguage.h"

NSString *const TMTHubMenuBarIconKey = @"hub.menuBarIcon";

static NSString *HubName(HubMessage msg, BOOL beta)
{
    char buf[64];
    return hub_message_name(msg, beta ? 1 : 0, buf, sizeof buf) == 0 ? @(buf) : nil;
}

@implementation TMTHubLink {
    NSString *_appId;
    BOOL (^_iconVisible)(void);
    void (^_setIconVisible)(BOOL);
    id<TMTStatusSource, TMTHubStateSource> _source;
    dispatch_block_t _previousStatusChanged;
    BOOL _beta;
    BOOL _announcedIcon;   // last value sent, so a change is announced once
}

- (instancetype)initWithAppId:(NSString *)appId
                  iconVisible:(BOOL (^)(void))iconVisible
               setIconVisible:(void (^)(BOOL))setIconVisible
                       source:(id<TMTStatusSource, TMTHubStateSource>)source
{
    if ((self = [super init])) {
        _appId = [appId copy];
        _iconVisible = [iconVisible copy];
        _setIconVisible = [setIconVisible copy];
        _source = source;
        _beta = [NSBundle.mainBundle.bundleIdentifier hasSuffix:@".beta"];

        NSDistributedNotificationCenter *center = NSDistributedNotificationCenter.defaultCenter;
        [center addObserver:self selector:@selector(hubRequested:)
                       name:HubName(HUB_MSG_REQUEST, _beta) object:nil];
        [center addObserver:self selector:@selector(hubSetIcon:)
                       name:HubName(HUB_MSG_SET_ICON, _beta) object:nil];
        [center addObserver:self selector:@selector(hubSetLanguage:)
                       name:HubName(HUB_MSG_SET_LANGUAGE, _beta) object:nil];

        // Chain onto the source's single statusChanged block (the menu bar icon owns it).
        if (_source) {
            _previousStatusChanged = _source.statusChanged;
            dispatch_block_t previous = _previousStatusChanged;
            __weak TMTHubLink *weakSelf = self;
            _source.statusChanged = ^{
                if (previous)
                    previous();
                [weakSelf announce];
            };
        }
        [self announce];
    }
    return self;
}

- (void)dealloc
{
    [NSDistributedNotificationCenter.defaultCenter removeObserver:self];
    if (_source)
        _source.statusChanged = _previousStatusChanged;
}

- (void)announce
{
    _announcedIcon = _iconVisible();
    HubAppState state = _source ? [_source hubState] : HUB_STATE_NONE;
    NSDictionary *info = @{
        @HUB_KEY_APP: _appId,
        @HUB_KEY_ICON: @(_announcedIcon),
        @HUB_KEY_STATE: @(hub_state_name(state)),
    };
    [NSDistributedNotificationCenter.defaultCenter postNotificationName:HubName(HUB_MSG_ANNOUNCE, _beta)
                                                                 object:nil
                                                               userInfo:info
                                                     deliverImmediately:YES];
}

- (void)iconChanged
{
    BOOL visible = _iconVisible();
    [NSUserDefaults.standardUserDefaults setBool:visible forKey:TMTHubMenuBarIconKey];
    if (visible != _announcedIcon)
        [self announce];
}

- (void)hubRequested:(NSNotification *)notification
{
    (void)notification;
    [self announce];
}

- (void)hubSetIcon:(NSNotification *)notification
{
    NSDictionary *info = notification.userInfo;
    if (![info[@HUB_KEY_APP] isEqual:_appId])
        return;
    NSNumber *icon = info[@HUB_KEY_ICON];
    if (![icon isKindOfClass:NSNumber.class])
        return;
    if (icon.boolValue != _iconVisible()) {
        _setIconVisible(icon.boolValue);
        [self iconChanged];   // no-op if a KVO path already announced it
    } else {
        [self announce];      // already there: confirm so the Hub clears its request
    }
}

/// The Hub already wrote this app's language (apply is then a no-op, kept for an app the Hub's
/// write missed). Restart when the user chose Restart Now in the Hub, unless this app is busy:
/// then the language changes on its next launch, and the Hub is told so it can say which apps.
- (void)hubSetLanguage:(NSNotification *)notification
{
    NSDictionary *info = notification.userInfo;
    NSString *code = info[@HUB_KEY_LANGUAGE];
    int language = hub_language_parse([code isKindOfClass:NSString.class] ? code.UTF8String : NULL);
    if (language < 0)
        return;
    [TMTLanguage apply:(HubLanguage)language];
    NSNumber *relaunch = info[@HUB_KEY_RELAUNCH];
    if ([relaunch isKindOfClass:NSNumber.class] && relaunch.boolValue && ![TMTLanguage relaunch])
        [NSDistributedNotificationCenter.defaultCenter postNotificationName:HubName(HUB_MSG_LANGUAGE_DEFERRED, _beta)
                                                                     object:nil
                                                                   userInfo:@{ @HUB_KEY_APP: _appId }
                                                         deliverImmediately:YES];
}

@end
