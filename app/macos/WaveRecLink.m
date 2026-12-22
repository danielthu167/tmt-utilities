// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import "WaveRecLink.h"

#import "TMTAppPeers.h"
#import "WaveController.h"

static NSString *const kRecAppId = @"rec";
static const NSTimeInterval kLaunchTimeout = 10.0;  // Rec launched cold: wait for its announce
static const NSTimeInterval kReplyTimeout = 3.0;    // no REC_STATE by then: nothing started

@implementation TMTWaveRecLink {
    __weak WaveController *_wave;
    NSDictionary *_pendingToggle;   // posted once a freshly launched Rec announces itself
    NSUInteger _requestSerial;      // invalidates older timeouts
    BOOL _recording;
}

- (instancetype)initWithWave:(WaveController *)wave
{
    if ((self = [super init])) {
        _wave = wave;
        NSDistributedNotificationCenter *center = NSDistributedNotificationCenter.defaultCenter;
        [center addObserver:self selector:@selector(recStateChanged:)
                       name:TMTPeerMessageName(HUB_MSG_REC_STATE) object:nil];
        [center addObserver:self selector:@selector(appAnnounced:)
                       name:TMTPeerMessageName(HUB_MSG_ANNOUNCE) object:nil];
        // Rec quit or crashed mid-recording: no REC_STATE will come, so clear the badge here.
        [NSWorkspace.sharedWorkspace.notificationCenter addObserver:self
                                                           selector:@selector(appTerminated:)
                                                               name:NSWorkspaceDidTerminateApplicationNotification
                                                             object:nil];

        __weak typeof(self) weakSelf = self;
        wave.onRecordScreen = ^(NSScreen *screen, NSArray<NSNumber *> *exclude) {
            [weakSelf toggleScreen:screen exclude:exclude];
        };
        wave.onVisualizerClosed = ^{ [weakSelf stop]; };
    }
    return self;
}

- (void)dealloc
{
    [NSDistributedNotificationCenter.defaultCenter removeObserver:self];
    [NSWorkspace.sharedWorkspace.notificationCenter removeObserver:self];
}

- (void)appTerminated:(NSNotification *)notification
{
    NSRunningApplication *app = notification.userInfo[NSWorkspaceApplicationKey];
    if (!_recording || ![app.bundleIdentifier isEqualToString:TMTPeerBundleId(kRecAppId)])
        return;
    _recording = NO;
    [_wave setRecording:NO];
}

- (void)toggleScreen:(NSScreen *)screen exclude:(NSArray<NSNumber *> *)exclude
{
    if (!TMTPeerInstalled(kRecAppId)) {
        [_wave setRecording:NO];   // drops the early badge; R does nothing without Rec
        return;
    }
    NSNumber *display = screen.deviceDescription[@"NSScreenNumber"];
    if (![display isKindOfClass:NSNumber.class]) {
        [_wave setRecording:NO];
        return;
    }
    if (exclude.count > HUB_EXCLUDE_MAX)
        exclude = [exclude subarrayWithRange:NSMakeRange(0, HUB_EXCLUDE_MAX)];
    NSDictionary *info = @{ @HUB_KEY_DISPLAY: display, @HUB_KEY_EXCLUDE: exclude };
    NSUInteger serial = ++_requestSerial;

    if (TMTPeerRunning(kRecAppId)) {
        [self post:info serial:serial];
        return;
    }
    _pendingToggle = info;
    __weak typeof(self) weakSelf = self;
    TMTPeerLaunch(kRecAppId, ^(BOOL launched) {
        if (!launched)
            [weakSelf giveUp:serial];
    });
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(kLaunchTimeout * NSEC_PER_SEC)),
                   dispatch_get_main_queue(), ^{
        typeof(self) strongSelf = weakSelf;
        if (strongSelf && strongSelf->_pendingToggle && strongSelf->_requestSerial == serial)
            [strongSelf giveUp:serial];
    });
}

- (void)post:(NSDictionary *)info serial:(NSUInteger)serial
{
    [NSDistributedNotificationCenter.defaultCenter postNotificationName:TMTPeerMessageName(HUB_MSG_REC_TOGGLE)
                                                                 object:nil
                                                               userInfo:info
                                                     deliverImmediately:YES];
    // Starting shows the badge early; if Rec never confirms (permission refused, disabled),
    // take it down again. A later REC_STATE still wins.
    __weak typeof(self) weakSelf = self;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(kReplyTimeout * NSEC_PER_SEC)),
                   dispatch_get_main_queue(), ^{
        typeof(self) strongSelf = weakSelf;
        if (strongSelf && strongSelf->_requestSerial == serial && !strongSelf->_recording)
            [strongSelf->_wave setRecording:NO];
    });
}

- (void)giveUp:(NSUInteger)serial
{
    if (_requestSerial != serial)
        return;
    _pendingToggle = nil;
    if (!_recording)
        [_wave setRecording:NO];
}

- (void)stop
{
    _pendingToggle = nil;
    if (!TMTPeerRunning(kRecAppId))
        return;
    [NSDistributedNotificationCenter.defaultCenter postNotificationName:TMTPeerMessageName(HUB_MSG_REC_STOP)
                                                                 object:nil
                                                               userInfo:nil
                                                     deliverImmediately:YES];
}

- (void)appAnnounced:(NSNotification *)notification
{
    if (!_pendingToggle || ![notification.userInfo[@HUB_KEY_APP] isEqual:kRecAppId])
        return;
    NSDictionary *info = _pendingToggle;
    _pendingToggle = nil;
    [self post:info serial:_requestSerial];
}

- (void)recStateChanged:(NSNotification *)notification
{
    NSNumber *recording = notification.userInfo[@HUB_KEY_RECORDING];
    if (![recording isKindOfClass:NSNumber.class])
        return;
    _recording = recording.boolValue;
    [_wave setRecording:_recording];
}

@end
