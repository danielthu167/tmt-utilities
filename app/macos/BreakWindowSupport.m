// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import "BreakWindowSupport.h"

static CGDirectDisplayID BreakDisplayID(NSScreen *screen)
{
    return (CGDirectDisplayID)[screen.deviceDescription[@"NSScreenNumber"] unsignedIntValue];
}

@implementation BreakWindowSupport {
    CGDirectDisplayID _displayID;
    BOOL _hasChoice;
}

- (NSScreen *)pickScreen
{
    NSPoint mouse = NSEvent.mouseLocation;
    NSScreen *picked = nil;
    for (NSScreen *screen in NSScreen.screens) {
        if (NSMouseInRect(mouse, screen.frame, NO)) {
            picked = screen;
            break;
        }
    }
    if (!picked)
        picked = NSScreen.mainScreen ?: NSScreen.screens.firstObject;
    _hasChoice = picked != nil;
    if (picked)
        _displayID = BreakDisplayID(picked);
    return picked;
}

- (NSScreen *)chosenScreen
{
    if (_hasChoice) {
        for (NSScreen *screen in NSScreen.screens) {
            if (BreakDisplayID(screen) == _displayID)
                return screen;
        }
    }
    return [self pickScreen];
}

+ (void)applyLevelAndSpacesToWindow:(NSWindow *)window
{
    window.level = NSScreenSaverWindowLevel;
    window.collectionBehavior = window.collectionBehavior | NSWindowCollectionBehaviorCanJoinAllSpaces;
}

@end
