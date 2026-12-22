// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import "RecCountdownWindow.h"

static const CGFloat kBubble = 160;

@implementation RecCountdownWindow {
    NSTextField *_number;
}

- (instancetype)initOnScreen:(NSScreen *)screen
{
    NSRect frame = screen.frame;
    NSRect rect = NSMakeRect(NSMidX(frame) - kBubble / 2, NSMidY(frame) - kBubble / 2, kBubble, kBubble);
    self = [super initWithContentRect:rect
                            styleMask:NSWindowStyleMaskBorderless | NSWindowStyleMaskNonactivatingPanel
                              backing:NSBackingStoreBuffered
                                defer:NO];
    if (!self)
        return nil;
    self.opaque = NO;
    self.backgroundColor = NSColor.clearColor;
    self.hasShadow = NO;
    self.ignoresMouseEvents = YES;
    self.level = NSScreenSaverWindowLevel;
    self.releasedWhenClosed = NO;
    self.hidesOnDeactivate = NO;
    self.collectionBehavior = NSWindowCollectionBehaviorCanJoinAllSpaces | NSWindowCollectionBehaviorFullScreenAuxiliary;

    NSView *bubble = [[NSView alloc] initWithFrame:NSMakeRect(0, 0, kBubble, kBubble)];
    bubble.wantsLayer = YES;
    bubble.layer.backgroundColor = [NSColor colorWithWhite:0 alpha:0.7].CGColor;
    bubble.layer.cornerRadius = 28;
    self.contentView = bubble;

    _number = [NSTextField labelWithString:@""];
    _number.font = [NSFont monospacedDigitSystemFontOfSize:96 weight:NSFontWeightSemibold];
    _number.textColor = NSColor.whiteColor;
    _number.alignment = NSTextAlignmentCenter;
    _number.translatesAutoresizingMaskIntoConstraints = NO;
    [bubble addSubview:_number];
    [NSLayoutConstraint activateConstraints:@[
        [_number.centerXAnchor constraintEqualToAnchor:bubble.centerXAnchor],
        [_number.centerYAnchor constraintEqualToAnchor:bubble.centerYAnchor],
    ]];
    return self;
}

/// Key so the controller's local monitor sees Esc; the panel stays non-activating.
- (BOOL)canBecomeKeyWindow
{
    return YES;
}

- (void)showNumber:(unsigned)n
{
    NSString *text = n ? [NSString stringWithFormat:@"%u", n] : @"";
    if (![_number.stringValue isEqualToString:text])
        _number.stringValue = text;
}

@end
