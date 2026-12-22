// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import "BreakScreenWindow.h"

#import <QuartzCore/QuartzCore.h>

#import "BreakBanner.h"
#import "BreakWindowSupport.h"
#import "TMTTheme.h"

#include "break_content.h"
#include "break_format.h"

static const CGFloat kRingSize = 200;
static const CGFloat kRingWidth = 8;
static const CGFloat kBreathSize = 200;
static const CGFloat kCardWidth = 300;
static const NSTimeInterval kDoneSeconds = 3.0;

/// Full-screen break window: takes key on the active screen so typing goes nowhere; Esc and
/// other keys do nothing (the break ends with End Break or its countdown).
@interface BreakScreenPanel : NSWindow
@end

@implementation BreakScreenPanel

- (BOOL)canBecomeKeyWindow { return YES; }
- (BOOL)canBecomeMainWindow { return NO; }

- (void)keyDown:(NSEvent *)event
{
    (void)event;
}

- (void)cancelOperation:(id)sender
{
    (void)sender;
}

@end

/// Countdown ring: track + progress stroke (strokeEnd = time left / length).
@interface BreakRingView : NSView
@property (nonatomic) CGFloat fraction;
@end

@implementation BreakRingView {
    CAShapeLayer *_track;
    CAShapeLayer *_progress;
}

- (instancetype)initWithFrame:(NSRect)frame
{
    if ((self = [super initWithFrame:frame])) {
        self.wantsLayer = YES;
        self.translatesAutoresizingMaskIntoConstraints = NO;
        [self.widthAnchor constraintEqualToConstant:kRingSize].active = YES;
        [self.heightAnchor constraintEqualToConstant:kRingSize].active = YES;
        CGRect box = CGRectInset(CGRectMake(0, 0, kRingSize, kRingSize), kRingWidth, kRingWidth);
        // Starts at 12 o'clock and runs clockwise.
        CGMutablePathRef path = CGPathCreateMutable();
        CGPathAddArc(path, NULL, CGRectGetMidX(box), CGRectGetMidY(box), CGRectGetWidth(box) / 2, M_PI_2,
                     M_PI_2 - 2 * M_PI, true);
        _track = [CAShapeLayer layer];
        _track.path = path;
        _track.fillColor = NSColor.clearColor.CGColor;
        _track.strokeColor = [TMTTheme.cardBorder colorWithAlphaComponent:0.6].CGColor;
        _track.lineWidth = kRingWidth;
        _progress = [CAShapeLayer layer];
        _progress.path = path;
        _progress.fillColor = NSColor.clearColor.CGColor;
        _progress.strokeColor = TMTTheme.accent.CGColor;
        _progress.lineWidth = kRingWidth;
        _progress.lineCap = kCALineCapRound;
        _progress.strokeEnd = 1;
        CGPathRelease(path);
        [self.layer addSublayer:_track];
        [self.layer addSublayer:_progress];
        _fraction = 1;
    }
    return self;
}

- (void)setFraction:(CGFloat)fraction
{
    _fraction = fraction;
    [CATransaction begin];
    [CATransaction setDisableActions:YES];
    _progress.strokeEnd = fraction;
    [CATransaction commit];
}

@end

/// Breathing guide: a circle that grows for BREAK_INHALE_MS and shrinks for BREAK_EXHALE_MS,
/// with "Breathe in" / "Breathe out" crossfading on the same key times. Reduce Motion: no
/// scaling (the labels still crossfade).
@interface BreakBreathView : NSView
- (void)startAnimating;
@end

@implementation BreakBreathView {
    CAShapeLayer *_circle;
    NSTextField *_inLabel;
    NSTextField *_outLabel;
}

- (instancetype)initWithFrame:(NSRect)frame
{
    if ((self = [super initWithFrame:frame])) {
        self.wantsLayer = YES;
        self.translatesAutoresizingMaskIntoConstraints = NO;
        [self.widthAnchor constraintEqualToConstant:kBreathSize].active = YES;
        [self.heightAnchor constraintEqualToConstant:kBreathSize].active = YES;
        CGFloat d = kBreathSize - 8;
        _circle = [CAShapeLayer layer];
        _circle.bounds = CGRectMake(0, 0, d, d);
        _circle.anchorPoint = CGPointMake(0.5, 0.5);
        _circle.position = CGPointMake(kBreathSize / 2, kBreathSize / 2);
        CGPathRef path = CGPathCreateWithEllipseInRect(CGRectMake(0, 0, d, d), NULL);
        _circle.path = path;
        CGPathRelease(path);
        _circle.fillColor = [TMTTheme.accent colorWithAlphaComponent:0.18].CGColor;
        _circle.strokeColor = [TMTTheme.accent colorWithAlphaComponent:0.7].CGColor;
        _circle.lineWidth = 2;
        _circle.transform = CATransform3DMakeScale(0.6, 0.6, 1);
        [self.layer addSublayer:_circle];

        _inLabel = [self makeLabel:NSLocalizedString(@"break.screen.breatheIn", nil)];
        _outLabel = [self makeLabel:NSLocalizedString(@"break.screen.breatheOut", nil)];
        _outLabel.alphaValue = 0;
    }
    return self;
}

- (NSTextField *)makeLabel:(NSString *)text
{
    NSTextField *label = [NSTextField labelWithString:text];
    label.font = [NSFont systemFontOfSize:17 weight:NSFontWeightMedium];
    label.textColor = TMTTheme.textPrimary;
    label.alignment = NSTextAlignmentCenter;
    label.wantsLayer = YES;
    label.translatesAutoresizingMaskIntoConstraints = NO;
    [self addSubview:label];
    [NSLayoutConstraint activateConstraints:@[
        [label.centerXAnchor constraintEqualToAnchor:self.centerXAnchor],
        [label.centerYAnchor constraintEqualToAnchor:self.centerYAnchor],
    ]];
    return label;
}

- (void)startAnimating
{
    CFTimeInterval period = (BREAK_INHALE_MS + BREAK_EXHALE_MS) / 1000.0;
    double turn = (double)BREAK_INHALE_MS / (BREAK_INHALE_MS + BREAK_EXHALE_MS);   // 0.4
    CAMediaTimingFunction *ease = [CAMediaTimingFunction functionWithName:kCAMediaTimingFunctionEaseInEaseOut];
    if (!NSWorkspace.sharedWorkspace.accessibilityDisplayShouldReduceMotion) {
        CAKeyframeAnimation *scale = [CAKeyframeAnimation animationWithKeyPath:@"transform.scale"];
        scale.values = @[ @0.6, @1.0, @0.6 ];
        scale.keyTimes = @[ @0, @(turn), @1 ];
        scale.timingFunctions = @[ ease, ease ];
        scale.duration = period;
        scale.repeatCount = HUGE_VALF;
        [_circle addAnimation:scale forKey:@"breath"];
    }
    // Labels: "in" while inhaling, "out" while exhaling, a short crossfade at each turn.
    double fade = 0.04;
    NSArray *keyTimes = @[ @0, @(turn - fade), @(turn + fade), @(1 - fade), @1 ];
    CAKeyframeAnimation *inFade = [CAKeyframeAnimation animationWithKeyPath:@"opacity"];
    inFade.values = @[ @1, @1, @0, @0, @1 ];
    inFade.keyTimes = keyTimes;
    inFade.duration = period;
    inFade.repeatCount = HUGE_VALF;
    CAKeyframeAnimation *outFade = [CAKeyframeAnimation animationWithKeyPath:@"opacity"];
    outFade.values = @[ @0, @0, @1, @1, @0 ];
    outFade.keyTimes = keyTimes;
    outFade.duration = period;
    outFade.repeatCount = HUGE_VALF;
    _outLabel.alphaValue = 1;   // the animation drives the visible opacity
    [_inLabel.layer addAnimation:inFade forKey:@"breath"];
    [_outLabel.layer addAnimation:outFade forKey:@"breath"];
}

@end

@implementation BreakScreenWindow {
    uint64_t _lengthMs;
    NSString *_tipKey;
    BOOL _showsMusic;
    dispatch_block_t _onEnd;
    dispatch_block_t _onMusic;

    BreakWindowSupport *_support;
    NSMutableArray<NSWindow *> *_windows;
    NSMutableArray<NSTextField *> *_clockLabels;
    BreakRingView *_ring;
    BreakBreathView *_breath;
    NSTextField *_eyeLabel;
    NSButton *_musicButton;
    NSButton *_endButton;
    NSStackView *_content;
    NSTextField *_doneLabel;
    NSString *_clockText;
    NSRunningApplication *_previousApp;
    BOOL _shown;
    uint64_t _leftMs;        // last time left shown, for a rebuild
    BOOL _musicHidden;
    BOOL _finishing;         // "Break done" is showing
    BOOL _kioskApplied;                                  // Cmd+Tab / Dock block is on
    NSApplicationPresentationOptions _savedPresentationOptions;   // what to put back
}

- (instancetype)initWithLengthMs:(uint64_t)lengthMs
                          tipKey:(NSString *)tipKey
                      showsMusic:(BOOL)showsMusic
                           onEnd:(dispatch_block_t)onEnd
                         onMusic:(dispatch_block_t)onMusic
{
    if ((self = [super init])) {
        _lengthMs = lengthMs > 0 ? lengthMs : 1;
        _leftMs = _lengthMs;
        _tipKey = [tipKey copy];
        _showsMusic = showsMusic;
        _onEnd = [onEnd copy];
        _onMusic = [onMusic copy];
        _support = [[BreakWindowSupport alloc] init];
        _windows = [NSMutableArray array];
        _clockLabels = [NSMutableArray array];
    }
    return self;
}

- (NSTextField *)clockLabelOfSize:(CGFloat)size
{
    NSTextField *label = [NSTextField labelWithString:@""];
    label.font = [NSFont monospacedDigitSystemFontOfSize:size weight:NSFontWeightLight];
    label.textColor = TMTTheme.textPrimary;
    label.alignment = NSTextAlignmentCenter;
    label.translatesAutoresizingMaskIntoConstraints = NO;
    [_clockLabels addObject:label];
    return label;
}

- (NSWindow *)windowForScreen:(NSScreen *)screen
{
    BreakScreenPanel *window = [[BreakScreenPanel alloc] initWithContentRect:screen.frame
                                                                   styleMask:NSWindowStyleMaskBorderless
                                                                     backing:NSBackingStoreBuffered
                                                                       defer:NO];
    window.collectionBehavior = NSWindowCollectionBehaviorFullScreenAuxiliary
        | NSWindowCollectionBehaviorStationary
        | NSWindowCollectionBehaviorIgnoresCycle;
    [BreakWindowSupport applyLevelAndSpacesToWindow:window];
    window.appearance = [NSAppearance appearanceNamed:NSAppearanceNameDarkAqua];
    window.opaque = NO;
    window.backgroundColor = [TMTTheme.background colorWithAlphaComponent:0.94];
    window.hasShadow = NO;
    window.hidesOnDeactivate = NO;
    window.releasedWhenClosed = NO;
    [window setFrame:screen.frame display:NO];
    return window;
}

/// The active screen's content: title, ring + breathing, eye and tip cards, buttons.
- (void)buildMainContentIn:(NSView *)root
{
    NSTextField *title = [NSTextField labelWithString:NSLocalizedString(@"break.screen.title", nil)];
    title.font = [NSFont systemFontOfSize:30 weight:NSFontWeightSemibold];
    title.textColor = TMTTheme.textPrimary;

    _ring = [[BreakRingView alloc] initWithFrame:NSMakeRect(0, 0, kRingSize, kRingSize)];
    NSTextField *clock = [self clockLabelOfSize:40];
    [_ring addSubview:clock];
    [NSLayoutConstraint activateConstraints:@[
        [clock.centerXAnchor constraintEqualToAnchor:_ring.centerXAnchor],
        [clock.centerYAnchor constraintEqualToAnchor:_ring.centerYAnchor],
    ]];
    _breath = [[BreakBreathView alloc] initWithFrame:NSMakeRect(0, 0, kBreathSize, kBreathSize)];
    NSStackView *visuals = [NSStackView stackViewWithViews:@[ _ring, _breath ]];
    visuals.orientation = NSUserInterfaceLayoutOrientationHorizontal;
    visuals.spacing = 64;

    _eyeLabel = TMTThemeLabel(@"", 20, NSFontWeightMedium, TMTTheme.accent);
    _eyeLabel.font = [NSFont monospacedDigitSystemFontOfSize:20 weight:NSFontWeightMedium];
    NSTextField *eyeBody = TMTThemeNote(NSLocalizedString(@"break.screen.eyes.body", nil));
    TMTCardView *eyeCard = TMTThemeCard(@[
        TMTThemeCardTitle(NSLocalizedString(@"break.screen.eyes.title", nil)), eyeBody, _eyeLabel,
    ]);
    NSTextField *tip = TMTThemeNote(NSLocalizedString(_tipKey, nil));
    tip.font = [NSFont systemFontOfSize:14];
    tip.textColor = TMTTheme.textPrimary;
    TMTCardView *tipCard = TMTThemeCard(@[
        TMTThemeCardTitle(NSLocalizedString(@"break.screen.move.title", nil)), tip,
    ]);
    for (NSView *card in @[ eyeCard, tipCard ]) {
        card.translatesAutoresizingMaskIntoConstraints = NO;
        [card.widthAnchor constraintEqualToConstant:kCardWidth].active = YES;
    }
    NSStackView *cards = [NSStackView stackViewWithViews:@[ eyeCard, tipCard ]];
    cards.orientation = NSUserInterfaceLayoutOrientationHorizontal;
    cards.alignment = NSLayoutAttributeTop;
    cards.spacing = 20;

    _musicButton = [TMTButton ghostButtonWithTitle:NSLocalizedString(@"break.screen.music", nil)
                                            target:self action:@selector(playMusic:)];
    _musicButton.hidden = !_showsMusic;
    _endButton = [TMTButton primaryButtonWithTitle:NSLocalizedString(@"break.screen.end", nil)
                                            target:self action:@selector(endBreak:)];
    for (NSButton *button in @[ _musicButton, _endButton ])
        button.keyEquivalent = @"";
    NSStackView *buttons = [NSStackView stackViewWithViews:@[ _musicButton, _endButton ]];
    buttons.orientation = NSUserInterfaceLayoutOrientationHorizontal;
    buttons.spacing = 12;

    _content = [NSStackView stackViewWithViews:@[ title, visuals, cards, buttons ]];
    _content.orientation = NSUserInterfaceLayoutOrientationVertical;
    _content.alignment = NSLayoutAttributeCenterX;
    _content.spacing = 32;
    _content.translatesAutoresizingMaskIntoConstraints = NO;
    [root addSubview:_content];

    _doneLabel = [NSTextField labelWithString:NSLocalizedString(@"break.screen.done", nil)];
    _doneLabel.font = [NSFont systemFontOfSize:30 weight:NSFontWeightSemibold];
    _doneLabel.textColor = TMTTheme.textPrimary;
    _doneLabel.translatesAutoresizingMaskIntoConstraints = NO;
    _doneLabel.hidden = YES;
    [root addSubview:_doneLabel];

    [NSLayoutConstraint activateConstraints:@[
        [_content.centerXAnchor constraintEqualToAnchor:root.centerXAnchor],
        [_content.centerYAnchor constraintEqualToAnchor:root.centerYAnchor],
        [_doneLabel.centerXAnchor constraintEqualToAnchor:root.centerXAnchor],
        [_doneLabel.centerYAnchor constraintEqualToAnchor:root.centerYAnchor],
    ]];
}

- (void)show
{
    if (_shown)
        return;
    _shown = YES;
    NSRunningApplication *front = NSWorkspace.sharedWorkspace.frontmostApplication;
    _previousApp = [front isEqual:NSRunningApplication.currentApplication] ? nil : front;
    [NSNotificationCenter.defaultCenter addObserver:self
                                           selector:@selector(screensChanged:)
                                               name:NSApplicationDidChangeScreenParametersNotification
                                             object:nil];
    [NSWorkspace.sharedWorkspace.notificationCenter addObserver:self
                                                       selector:@selector(screensChanged:)
                                                           name:NSWorkspaceDidWakeNotification
                                                         object:nil];
    [NSNotificationCenter.defaultCenter addObserver:self
                                           selector:@selector(appDidBecomeActive:)
                                               name:NSApplicationDidBecomeActiveNotification
                                             object:nil];
    [_support pickScreen];
    [self buildWindowsFading:YES];
}

- (void)dealloc
{
    [self restorePresentationOptions];
    [NSNotificationCenter.defaultCenter removeObserver:self];
    [NSWorkspace.sharedWorkspace.notificationCenter removeObserver:self];
}

/// Blocks Cmd+Tab and the Dock while the break shows. Needs a shown window and an active app;
/// the previous options are saved once, so a rebuild never saves the kiosk value as "previous".
- (void)applyPresentationOptions
{
    if (!_shown || _windows.count == 0 || !NSApp.isActive)
        return;
    NSApplicationPresentationOptions kiosk = NSApplicationPresentationDisableProcessSwitching
        | NSApplicationPresentationHideDock
        | NSApplicationPresentationDisableHideApplication;
    if (!_kioskApplied) {
        _savedPresentationOptions = NSApp.presentationOptions;
        _kioskApplied = YES;
    }
    // Set again only if the options were lost.
    if ((NSApp.presentationOptions & kiosk) != kiosk)
        NSApp.presentationOptions = _savedPresentationOptions | kiosk;
}

/// The single restore point: close, controller cancel/skip, quit and dealloc all reach it. The
/// system drops these options by itself when the process dies; this covers a quit that is still
/// running its termination handlers and a relaunch.
- (void)restorePresentationOptions
{
    if (!_kioskApplied)
        return;
    _kioskApplied = NO;
    NSApp.presentationOptions = _savedPresentationOptions;
}

- (void)appDidBecomeActive:(NSNotification *)note
{
    (void)note;
    [self applyPresentationOptions];
}

/// Displays were added, removed or rearranged, or the Mac woke: rebuild on the new layout, in the same state.
- (void)screensChanged:(NSNotification *)note
{
    (void)note;
    if (!_shown)
        return;
    [self removeWindows];
    [self buildWindowsFading:NO];
}

- (void)removeWindows
{
    for (NSWindow *window in _windows)
        [window orderOut:nil];
    [_windows removeAllObjects];
    [_clockLabels removeAllObjects];
    _clockText = nil;
}

- (void)buildWindowsFading:(BOOL)fadeIn
{
    NSScreen *contentScreen = [_support chosenScreen];
    NSWindow *mainWindow = nil;
    for (NSScreen *screen in NSScreen.screens) {
        NSWindow *window = [self windowForScreen:screen];
        NSView *root = [[NSView alloc] initWithFrame:NSMakeRect(0, 0, NSWidth(screen.frame), NSHeight(screen.frame))];
        window.contentView = root;
        if (screen == contentScreen) {
            [self buildMainContentIn:root];
            mainWindow = window;
        } else {
            NSTextField *clock = [self clockLabelOfSize:64];
            [root addSubview:clock];
            [NSLayoutConstraint activateConstraints:@[
                [clock.centerXAnchor constraintEqualToAnchor:root.centerXAnchor],
                [clock.centerYAnchor constraintEqualToAnchor:root.centerYAnchor],
            ]];
        }
        [_windows addObject:window];
    }
    // A rebuild keeps what the old windows showed: time left, music button, "Break done".
    if (_musicHidden)
        _musicButton.hidden = YES;
    [self updateLeftMs:_leftMs];
    if (_finishing)
        [self showDone];
    NSTimeInterval fade = fadeIn ? BreakFadeDuration(0.5) : 0;
    for (NSWindow *window in _windows) {
        window.alphaValue = fade > 0 ? 0 : 1;
        [window orderFrontRegardless];
    }
    [NSApp activateIgnoringOtherApps:YES];
    [mainWindow makeKeyWindow];
    [self applyPresentationOptions];   // else on becoming active
    [_breath startAnimating];
    if (fade > 0) {
        NSArray<NSWindow *> *windows = [_windows copy];
        [NSAnimationContext runAnimationGroup:^(NSAnimationContext *context) {
            context.duration = fade;
            for (NSWindow *window in windows)
                window.animator.alphaValue = 1;
        }];
    }
}

- (void)updateLeftMs:(uint64_t)leftMs
{
    if (leftMs > _lengthMs)
        leftMs = _lengthMs;
    _leftMs = leftMs;
    char clock[16];
    if (break_format_clock(leftMs, clock, sizeof(clock)) == 0) {
        NSString *text = @(clock);
        if (![text isEqualToString:_clockText]) {
            _clockText = text;
            for (NSTextField *label in _clockLabels)
                label.stringValue = text;
        }
    }
    _ring.fraction = (CGFloat)leftMs / (CGFloat)_lengthMs;

    uint64_t eyeLeft = break_eye_rest_left_ms(_lengthMs - leftMs);
    NSString *eye;
    if (eyeLeft > 0 && break_format_clock(eyeLeft, clock, sizeof(clock)) == 0)
        eye = @(clock);
    else
        eye = NSLocalizedString(@"break.screen.eyes.done", nil);
    if (![_eyeLabel.stringValue isEqualToString:eye])
        _eyeLabel.stringValue = eye;
}

- (void)hideMusicButton
{
    _musicHidden = YES;
    _musicButton.hidden = YES;
}

- (void)playMusic:(id)sender
{
    (void)sender;
    [self hideMusicButton];
    if (_onMusic)
        _onMusic();
}

- (void)endBreak:(id)sender
{
    (void)sender;
    // The handler closes and releases these windows: run it after the button's action returns.
    dispatch_block_t onEnd = _onEnd;
    if (onEnd)
        dispatch_async(dispatch_get_main_queue(), onEnd);
}

- (void)finishThenClose
{
    if (!_shown || _finishing)
        return;
    _finishing = YES;
    [self showDone];
    // Keeps self alive until the close.
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(kDoneSeconds * NSEC_PER_SEC)),
                   dispatch_get_main_queue(), ^{
        NSTimeInterval fade = BreakFadeDuration(0.5);
        if (fade <= 0 || !self->_shown) {
            [self close];
            return;
        }
        NSArray<NSWindow *> *windows = [self->_windows copy];
        [NSAnimationContext runAnimationGroup:^(NSAnimationContext *context) {
            context.duration = fade;
            for (NSWindow *window in windows)
                window.animator.alphaValue = 0;
        } completionHandler:^{
            [self close];
        }];
    });
}

- (void)showDone
{
    _content.hidden = YES;
    _doneLabel.hidden = NO;
    _clockText = @"00:00";
    for (NSTextField *label in _clockLabels)
        label.stringValue = _clockText;
}

- (void)close
{
    if (!_shown)
        return;
    _shown = NO;
    [NSNotificationCenter.defaultCenter removeObserver:self
                                                  name:NSApplicationDidChangeScreenParametersNotification
                                                object:nil];
    [NSWorkspace.sharedWorkspace.notificationCenter removeObserver:self
                                                              name:NSWorkspaceDidWakeNotification
                                                            object:nil];
    [NSNotificationCenter.defaultCenter removeObserver:self
                                                  name:NSApplicationDidBecomeActiveNotification
                                                object:nil];
    [self removeWindows];
    [self restorePresentationOptions];
    // Hand focus back only if we still hold it: the user may have switched apps meanwhile.
    if (NSApp.isActive && _previousApp && !_previousApp.terminated)
        [_previousApp activateWithOptions:0];
    _previousApp = nil;
}

@end
