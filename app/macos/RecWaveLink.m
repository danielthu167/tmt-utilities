// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import "RecWaveLink.h"

#import <AppKit/AppKit.h>

#import "RecController.h"
#import "TMTAppPeers.h"

@implementation TMTRecWaveLink {
    __weak RecController *_rec;
}

- (instancetype)initWithRec:(RecController *)rec
{
    if ((self = [super init])) {
        _rec = rec;
        NSDistributedNotificationCenter *center = NSDistributedNotificationCenter.defaultCenter;
        [center addObserver:self selector:@selector(toggleRequested:)
                       name:TMTPeerMessageName(HUB_MSG_REC_TOGGLE) object:nil];
        [center addObserver:self selector:@selector(stopRequested:)
                       name:TMTPeerMessageName(HUB_MSG_REC_STOP) object:nil];
        rec.onRecordingChanged = ^(BOOL recording) {
            [NSDistributedNotificationCenter.defaultCenter postNotificationName:TMTPeerMessageName(HUB_MSG_REC_STATE)
                                                                         object:nil
                                                                       userInfo:@{ @HUB_KEY_RECORDING: @(recording) }
                                                             deliverImmediately:YES];
        };
    }
    return self;
}

- (void)dealloc
{
    [NSDistributedNotificationCenter.defaultCenter removeObserver:self];
}

- (void)toggleRequested:(NSNotification *)notification
{
    // Wave takes the focus while its fullscreen view is up, so the request must come from there.
    if (!TMTPeerIsFrontmost(@"wave"))
        return;
    NSDictionary *info = notification.userInfo;
    NSNumber *display = info[@HUB_KEY_DISPLAY];
    NSArray *exclude = info[@HUB_KEY_EXCLUDE];
    if (![display isKindOfClass:NSNumber.class] || ![exclude isKindOfClass:NSArray.class])
        return;
    NSMutableArray<NSNumber *> *windowIDs = [NSMutableArray array];
    for (id windowID in exclude) {
        if (windowIDs.count >= HUB_EXCLUDE_MAX)
            break;
        if ([windowID isKindOfClass:NSNumber.class])
            [windowIDs addObject:windowID];
    }
    NSScreen *screen = nil;   // display gone since the key press: record nothing
    for (NSScreen *candidate in NSScreen.screens) {
        if ([candidate.deviceDescription[@"NSScreenNumber"] isEqual:display]) {
            screen = candidate;
            break;
        }
    }
    if (screen)
        [_rec toggleQuickRecordingOfScreen:screen excludingWindows:windowIDs];
}

- (void)stopRequested:(NSNotification *)notification
{
    (void)notification;
    [_rec stopQuickRecording];
}

@end
