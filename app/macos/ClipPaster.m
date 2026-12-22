// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import "ClipPaster.h"

#import <ApplicationServices/ApplicationServices.h>
#import <Carbon/Carbon.h>

@implementation ClipPaster

+ (BOOL)canSynthesizePaste
{
    return AXIsProcessTrusted();
}

static void post_key(CGKeyCode key, bool down)
{
    CGEventRef event = CGEventCreateKeyboardEvent(NULL, key, down);
    if (!event)
        return;
    CGEventSetFlags(event, kCGEventFlagMaskCommand);
    CGEventPost(kCGSessionEventTap, event);
    CFRelease(event);
}

+ (BOOL)pasteIntoApplication:(NSRunningApplication *)app
{
    if (!AXIsProcessTrusted())
        return NO;
    [app activateWithOptions:0];
    // Give the target a moment to become key before the keystroke lands.
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 50 * NSEC_PER_MSEC), dispatch_get_main_queue(), ^{
        post_key((CGKeyCode)kVK_ANSI_V, true);
        post_key((CGKeyCode)kVK_ANSI_V, false);
    });
    return YES;
}

@end
