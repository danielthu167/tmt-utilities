// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import "WaveOverlay.h"

#import <QuartzCore/QuartzCore.h>

#include <string.h>

#include "wave_meter.h"

static NSString *const kOriginDefault = @"wave.overlay.origin";

static const unsigned kMaxBarHeight = 24;
static const CGFloat kPanelWidth = 60, kPanelHeight = 40;
static const CGFloat kBarWidth = 10, kBarGap = 6, kBarRadius = 2, kBarBottomMargin = 12;
static const CGFloat kScreenMargin = 20;

/// Borderless, non-activating panel: never becomes key/main, so it can float
/// above the app the user is typing in without stealing focus.
@interface WaveOverlayPanel : NSPanel
@end

@implementation WaveOverlayPanel
- (BOOL)canBecomeKeyWindow { return NO; }
- (BOOL)canBecomeMainWindow { return NO; }
@end

/// Draws the three bars and their L/M/H labels; also lets the whole window be
/// dragged by clicking anywhere in it (mouseDownCanMoveWindow).
@interface WaveBarsView : NSView
@property(nonatomic, assign) BOOL silent;
@property(nonatomic, copy, nullable) void (^onDoubleClick)(void);
- (void)setHeights:(const unsigned char *)heights;
@end

@implementation WaveBarsView {
    unsigned char _heights[WAVE_BANDS];
}

- (void)setHeights:(const unsigned char *)heights
{
    memcpy(_heights, heights, sizeof _heights);
}

- (BOOL)mouseDownCanMoveWindow { return YES; }
- (BOOL)isOpaque { return NO; }

- (void)mouseDown:(NSEvent *)event
{
    // A double-click still starts a potential drag (mouseDownCanMoveWindow handles that);
    // just also fire the double-click callback, then let the normal drag handling proceed.
    if (event.clickCount == 2 && self.onDoubleClick)
        self.onDoubleClick();
    [super mouseDown:event];
}

- (void)drawRect:(NSRect)dirtyRect
{
    (void)dirtyRect;
    CGFloat alpha = self.silent ? 0.35 : 1.0;
    NSColor *colors[WAVE_BANDS] = {
        [NSColor colorWithSRGBRed:1.0 green:0.231 blue:0.498 alpha:1.0],
        [NSColor colorWithSRGBRed:0.486 green:0.302 blue:1.0 alpha:1.0],
        [NSColor colorWithSRGBRed:0.0 green:0.898 blue:1.0 alpha:1.0],
    };
    NSString *keys[WAVE_BANDS] = {
        @"wave.overlay.low",
        @"wave.overlay.mid",
        @"wave.overlay.high",
    };

    CGFloat groupWidth = WAVE_BANDS * kBarWidth + (WAVE_BANDS - 1) * kBarGap;
    CGFloat x0 = (self.bounds.size.width - groupWidth) / 2;

    NSDictionary *labelAttrs = @{
        NSFontAttributeName: [NSFont systemFontOfSize:8 weight:NSFontWeightSemibold],
        NSForegroundColorAttributeName: [NSColor.secondaryLabelColor colorWithAlphaComponent:alpha],
    };

    for (int i = 0; i < WAVE_BANDS; i++) {
        CGFloat x = x0 + i * (kBarWidth + kBarGap);
        CGFloat h = _heights[i];
        NSRect barRect = NSMakeRect(x, kBarBottomMargin, kBarWidth, h);
        NSBezierPath *path = [NSBezierPath bezierPathWithRoundedRect:barRect
                                                              xRadius:kBarRadius
                                                              yRadius:kBarRadius];
        [[colors[i] colorWithAlphaComponent:alpha] setFill];
        [path fill];

        NSString *label = NSLocalizedString(keys[i], nil);
        NSSize labelSize = [label sizeWithAttributes:labelAttrs];
        NSPoint labelOrigin = NSMakePoint(x + (kBarWidth - labelSize.width) / 2, 0);
        [label drawAtPoint:labelOrigin withAttributes:labelAttrs];
    }
}

@end

@implementation WaveOverlay {
    NSUserDefaults *_defaults;
    WaveOverlayPanel *_panel;
    WaveBarsView *_barsView;
    BOOL _restoringPosition;
}

+ (unsigned)maxBarHeight
{
    return kMaxBarHeight;
}

- (instancetype)initWithDefaults:(NSUserDefaults *)defaults
{
    if ((self = [super init])) {
        _defaults = defaults;
        [self buildPanel];
    }
    return self;
}

- (void)buildPanel
{
    NSRect contentRect = NSMakeRect(0, 0, kPanelWidth, kPanelHeight);
    _panel = [[WaveOverlayPanel alloc]
        initWithContentRect:contentRect
                  styleMask:NSWindowStyleMaskBorderless | NSWindowStyleMaskNonactivatingPanel
                    backing:NSBackingStoreBuffered
                      defer:NO];
    _panel.level = NSStatusWindowLevel;
    _panel.collectionBehavior = NSWindowCollectionBehaviorCanJoinAllSpaces
        | NSWindowCollectionBehaviorFullScreenAuxiliary
        | NSWindowCollectionBehaviorStationary
        | NSWindowCollectionBehaviorIgnoresCycle;
    _panel.opaque = NO;
    _panel.backgroundColor = NSColor.clearColor;
    _panel.hasShadow = YES;
    _panel.movableByWindowBackground = YES;
    _panel.hidesOnDeactivate = NO;
    _panel.ignoresMouseEvents = NO;
    _panel.releasedWhenClosed = NO;
    _panel.delegate = self;

    NSVisualEffectView *effectView = [[NSVisualEffectView alloc] initWithFrame:contentRect];
    effectView.material = NSVisualEffectMaterialHUDWindow;
    effectView.state = NSVisualEffectStateActive;
    effectView.wantsLayer = YES;
    effectView.layer.cornerRadius = 10;
    effectView.layer.masksToBounds = YES;
    effectView.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;

    _barsView = [[WaveBarsView alloc] initWithFrame:effectView.bounds];
    _barsView.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
    _barsView.accessibilityLabel = NSLocalizedString(@"menu.wave.accessibility", nil);
    _barsView.accessibilityRole = NSAccessibilityImageRole;
    [effectView addSubview:_barsView];

    _panel.contentView = effectView;
}

#pragma mark - Show / hide

- (void)show
{
    [self restorePosition];
    [_panel orderFrontRegardless];
}

- (void)hide
{
    [_panel orderOut:nil];
}

- (void)restorePosition
{
    NSString *originString = [_defaults stringForKey:kOriginDefault];
    if (originString) {
        NSPoint origin = NSPointFromString(originString);
        NSRect frame = _panel.frame;
        frame.origin = origin;

        NSScreen *bestScreen = nil;
        CGFloat bestArea = 0;
        for (NSScreen *screen in NSScreen.screens) {
            NSRect intersection = NSIntersectionRect(screen.visibleFrame, frame);
            CGFloat area = intersection.size.width * intersection.size.height;
            if (area > bestArea) {
                bestArea = area;
                bestScreen = screen;
            }
        }

        if (bestScreen && bestArea > 0) {
            NSRect visible = bestScreen.visibleFrame;
            NSPoint clamped = origin;
            clamped.x = MIN(clamped.x, NSMaxX(visible) - frame.size.width);
            clamped.x = MAX(clamped.x, NSMinX(visible));
            clamped.y = MIN(clamped.y, NSMaxY(visible) - frame.size.height);
            clamped.y = MAX(clamped.y, NSMinY(visible));

            _restoringPosition = YES;
            [_panel setFrameOrigin:clamped];
            _restoringPosition = NO;
            return;
        }
    }

    NSScreen *fallbackScreen = NSScreen.screens.firstObject;
    if (!fallbackScreen) {
        return;
    }

    NSRect visible = fallbackScreen.visibleFrame;
    NSRect frame = _panel.frame;
    NSPoint origin = NSMakePoint(
        NSMaxX(visible) - frame.size.width - kScreenMargin,
        NSMaxY(visible) - frame.size.height - kScreenMargin);

    _restoringPosition = YES;
    [_panel setFrameOrigin:origin];
    _restoringPosition = NO;
}

#pragma mark - Drawing

- (void)setHeights:(const unsigned char *)heights silent:(BOOL)silent
{
    [_barsView setHeights:heights];
    _barsView.silent = silent;
    [_barsView setNeedsDisplay:YES];
}

- (NSScreen *)currentScreen
{
    return _panel.screen;
}

#pragma mark - Double-click

- (void)setOnDoubleClick:(void (^)(void))onDoubleClick
{
    _barsView.onDoubleClick = onDoubleClick;
}

- (void (^)(void))onDoubleClick
{
    return _barsView.onDoubleClick;
}

#pragma mark - NSWindowDelegate

- (void)windowDidMove:(NSNotification *)notification
{
    (void)notification;
    if (_restoringPosition) {
        // Programmatic move during restore, not a user drag: don't re-persist.
        return;
    }
    [_defaults setObject:NSStringFromPoint(_panel.frame.origin) forKey:kOriginDefault];
}

@end
