// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import "WaveVisualizerWindow.h"

#import "AppSettings.h"
#import "WaveLevelMeterView.h"
#import "WaveVisualizerView.h"
#import <Carbon/Carbon.h>
#import <QuartzCore/QuartzCore.h>

#include <math.h>

#include "wave_capture.h"
#include "wave_level.h"

/// How long Esc must be held to close the visualizer. A hold (not a tap) so a stray Esc never
/// closes it by accident.
static const NSTimeInterval kEscHoldDuration = 1.0;
/// How long the "hold Esc" hint stays up after opening.
static const NSTimeInterval kHintDuration = 3.0;
/// Delay before checking whether activation took, and before giving up on it.
static const NSTimeInterval kActivationRetryDelay = 0.1;
static const NSTimeInterval kActivationGiveUpDelay = 0.3;
static const unsigned short kEscKeyCode = 53;
/// Safety net: stop swallowing Esc after a hold-close even if its key-up never arrives.
static const NSTimeInterval kEscReleaseTimeout = 2.0;
/// How often the output device name is re-read (a HAL call; cheap, but not every tick).
static const NSTimeInterval kDeviceRefreshInterval = 2.0;
/// HUD alpha while the tempo is unknown or still settling.
static const CGFloat kUnsteadyAlpha = 0.45;
/// Secondary readouts (dB numbers, device, timecode) sit back at this opacity.
static const CGFloat kSecondaryAlpha = 0.45;

/// Borderless fullscreen window. Overrides canBecomeKeyWindow: -keyDown:/keyUp never reach a
/// non-key borderless window, even with a local event monitor installed.
@interface WaveVisualizerWindowImpl : NSWindow
@end

@implementation WaveVisualizerWindowImpl
- (BOOL)canBecomeKeyWindow { return YES; }
- (BOOL)canBecomeMainWindow { return NO; }
@end

/// Hosts the Metal view and forwards double-clicks to the owner. Esc is handled by
/// WaveVisualizerWindow's event monitor (works even while this view isn't first responder).
@interface WaveVisualizerContentView : NSView
@property(nonatomic, copy, nullable) void (^onDismiss)(void);
@end

@implementation WaveVisualizerContentView

- (BOOL)acceptsFirstResponder { return YES; }

- (void)mouseDown:(NSEvent *)event
{
    if (event.clickCount == 2 && self.onDismiss)
        self.onDismiss();
    [super mouseDown:event];
}

@end

@implementation WaveVisualizerWindow {
    WaveVisualizerWindowImpl *_window;
    WaveVisualizerView *_metalView;
    WaveVisualizerContentView *_contentView;
    WaveLevelMeterView *_meterView;   /* top-left: LED meter (RMS + peak-hold + clip lamp) */
    NSTextField *_peakLabel;     /* under it, small: PEAK · RMS dBFS */
    NSTextField *_clipLabel;     /* beside the meter: red CLIP while clipping (never faded) */
    NSTextField *_bpmLabel;      /* top-right: large tempo number */
    NSTextField *_bpmUnitLabel;  /* "BPM" beside it */
    NSTextField *_dotsLabel;     /* under it: beat dots in the effect's accent colour */
    NSTextField *_sourceLabel;   /* bottom-left, secondary: output device · sample rate */
    NSTextField *_clockLabel;    /* bottom-right, secondary: session / recording timecode */
    NSTextField *_hintLabel;
    NSTextField *_closeHintLabel;   /* lazily: Esc cannot reach us (no Input Monitoring) */
    NSArray<NSView *> *_hudViews;     /* everything H hides */
    NSColor *_hudColor;
    NSString *_lastDotsText;
    CGFloat _lastAccentR, _lastAccentG, _lastAccentB;
    BOOL _recording;
    CFTimeInterval _recordStart;
    char _deviceName[128];
    CFTimeInterval _deviceCheckedAt;
    BOOL _cursorHidden;       /* NSCursor hidden while shown (balanced) */
    NSWindow *_recWindow;     /* "● REC" badge while Rec records this screen; never captured */
    NSTextField *_recLabel;   /* its text, carrying the recording time */
    NSString *_lastRecText;
    NSView *_ringView;
    CAShapeLayer *_ringLayer;
    BOOL _visible;
    NSTimeInterval _shownAt;

    /* The app is activated while shown so Esc goes only to this window: a local monitor can
     * consume it, unlike a global one, whose events the frontmost app also receives. */
    NSRunningApplication *_previousApp;
    id _escLocalMonitor;
    id _escFallbackMonitor;    /* global, only if activation was refused (Esc then also leaks) */
    id _resignObserver;
    id _spaceObserver;   /* on NSWorkspace's centre: re-takes focus when its desktop comes back */
    NSTimeInterval _escDownAt; /* 0 while Esc isn't held */
    /* After a hold-close the window is gone but Esc is still down: keep swallowing its repeats
     * until key-up, otherwise every repeat ends up unhandled and macOS beeps (or the app behind
     * receives it) -- unacceptable on a stage display. Focus goes back only after the release. */
    BOOL _awaitingEscRelease;

    /* Last displayed values, so -tickWithElapsedMs: only touches a label's -setStringValue:
     * when its computed value actually changed (avoids rewriting/relayout every tick). */
    BOOL _hasLastValues;
    NSString *_lastPeakText;
    NSString *_lastBpmText;
    NSString *_lastSourceText;
    NSString *_lastClockText;
    BOOL _lastClip;
    BOOL _lastSteady;
}

- (instancetype)initWithScreen:(NSScreen *)screen
{
    if ((self = [super init])) {
        [self buildWindowOnScreen:screen];
    }
    return self;
}

- (void)dealloc
{
    [self removeEscMonitors];
}

- (void)buildWindowOnScreen:(NSScreen *)screen
{
    NSRect frame = screen.frame;   /* full screen, not visibleFrame: must cover menu bar/Dock */
    _window = [[WaveVisualizerWindowImpl alloc]
        initWithContentRect:frame
                  styleMask:NSWindowStyleMaskBorderless
                    backing:NSBackingStoreBuffered
                      defer:NO
                     screen:screen];
    _window.level = NSScreenSaverWindowLevel;
    _window.backgroundColor = NSColor.blackColor;
    _window.opaque = YES;
    _window.hidesOnDeactivate = NO;
    _window.collectionBehavior = NSWindowCollectionBehaviorMoveToActiveSpace
        | NSWindowCollectionBehaviorFullScreenAuxiliary
        | NSWindowCollectionBehaviorStationary
        | NSWindowCollectionBehaviorIgnoresCycle;
    _window.ignoresMouseEvents = NO;
    _window.releasedWhenClosed = NO;

    _contentView = [[WaveVisualizerContentView alloc] initWithFrame:frame];
    __weak typeof(self) weakSelf = self;
    _contentView.onDismiss = ^{
        [weakSelf dismiss];
    };
    _window.contentView = _contentView;

    _metalView = [[WaveVisualizerView alloc] initWithFrame:_contentView.bounds device:nil];
    _metalView.translatesAutoresizingMaskIntoConstraints = NO;
    [_contentView addSubview:_metalView];
    [NSLayoutConstraint activateConstraints:@[
        [_metalView.leadingAnchor constraintEqualToAnchor:_contentView.leadingAnchor],
        [_metalView.trailingAnchor constraintEqualToAnchor:_contentView.trailingAnchor],
        [_metalView.topAnchor constraintEqualToAnchor:_contentView.topAnchor],
        [_metalView.bottomAnchor constraintEqualToAnchor:_contentView.bottomAnchor],
    ]];

    [self buildHudInView:_contentView topInset:screen.safeAreaInsets.top];
}

- (NSTextField *)makeHudLabel
{
    return [self makeHudLabelSize:14 weight:NSFontWeightMedium];
}

- (NSTextField *)makeHudLabelSize:(CGFloat)size weight:(NSFontWeight)weight
{
    NSTextField *label = [NSTextField labelWithString:@""];
    label.font = [NSFont monospacedDigitSystemFontOfSize:size weight:weight];
    label.textColor = [NSColor colorWithSRGBRed:0.0 green:0.898 blue:1.0 alpha:1.0];
    label.translatesAutoresizingMaskIntoConstraints = NO;
    label.selectable = NO;
    label.editable = NO;
    label.bezeled = NO;
    label.drawsBackground = NO;
    return label;
}

/// topInset: height of the notch strip (0 without one). The top corners sit below it so
/// they are readable and stay inside a Rec recording, which leaves that strip out.
- (void)buildHudInView:(NSView *)parent topInset:(CGFloat)topInset
{
    /* Hierarchy: tempo is the hero, the meter reads at a glance, the rest is secondary text. */
    _meterView = [[WaveLevelMeterView alloc] initWithFrame:NSZeroRect];
    _meterView.translatesAutoresizingMaskIntoConstraints = NO;
    _peakLabel = [self makeHudLabelSize:11 weight:NSFontWeightRegular];
    _peakLabel.alphaValue = kSecondaryAlpha;
    _clipLabel = [self makeHudLabelSize:12 weight:NSFontWeightBold];
    _bpmLabel = [self makeHudLabelSize:40 weight:NSFontWeightLight];
    _bpmUnitLabel = [self makeHudLabelSize:12 weight:NSFontWeightMedium];
    _bpmUnitLabel.alphaValue = kSecondaryAlpha;
    _dotsLabel = [self makeHudLabelSize:16 weight:NSFontWeightRegular];
    _sourceLabel = [self makeHudLabelSize:12 weight:NSFontWeightRegular];
    _sourceLabel.alphaValue = kSecondaryAlpha;
    _clockLabel = [self makeHudLabelSize:12 weight:NSFontWeightRegular];
    _clockLabel.alphaValue = kSecondaryAlpha;
    _hintLabel = [self makeHudLabel];      // bottom-centre: "hold Esc" hint
    _hintLabel.alphaValue = 0.7;
    _hudColor = _peakLabel.textColor;

    _bpmUnitLabel.stringValue = NSLocalizedString(@"wave.visualizer.bpm", nil);
    _clipLabel.stringValue = NSLocalizedString(@"wave.visualizer.clip", nil);
    _clipLabel.textColor = NSColor.systemRedColor;
    _clipLabel.hidden = YES;
    _hintLabel.stringValue = [NSString stringWithFormat:@"%@  ·  %@  ·  %@",
                              NSLocalizedString(@"wave.visualizer.holdEsc", nil),
                              NSLocalizedString(@"wave.visualizer.recHint", nil),
                              NSLocalizedString(@"wave.visualizer.hudHint", nil)];

    /* Esc-hold progress ring, just above the hint. */
    const CGFloat ringSize = 28;
    _ringView = [[NSView alloc] initWithFrame:NSMakeRect(0, 0, ringSize, ringSize)];
    _ringView.translatesAutoresizingMaskIntoConstraints = NO;
    _ringView.wantsLayer = YES;
    _ringLayer = [CAShapeLayer layer];
    /* Starts at 12 o'clock and runs clockwise (layer y points up, so clockwise=YES). */
    CGMutablePathRef path = CGPathCreateMutable();
    CGPathAddArc(path, NULL, ringSize / 2, ringSize / 2, ringSize / 2 - 2,
                 M_PI_2, M_PI_2 - 2 * M_PI, true);
    _ringLayer.path = path;
    CGPathRelease(path);
    /* No implicit animation: resetting to 0 on a new press must not visibly run backwards. */
    _ringLayer.actions = @{ @"strokeEnd": NSNull.null, @"hidden": NSNull.null };
    _ringLayer.fillColor = NSColor.clearColor.CGColor;
    _ringLayer.strokeColor = _hintLabel.textColor.CGColor;
    _ringLayer.lineWidth = 3;
    _ringLayer.strokeEnd = 0;
    [_ringView.layer addSublayer:_ringLayer];
    _ringView.hidden = YES;

    _hudViews = @[ _meterView, _peakLabel, _bpmLabel, _bpmUnitLabel, _dotsLabel, _sourceLabel, _clockLabel ];
    for (NSView *v in _hudViews)
        [parent addSubview:v];
    for (NSView *v in @[ _clipLabel, _hintLabel, _ringView ])
        [parent addSubview:v];

    const CGFloat margin = 28;
    [NSLayoutConstraint activateConstraints:@[
        /* Top edge of the meter lines up with the top of the BPM digits (baseline - cap height),
         * so both top corners sit on one line whatever the font size. */
        [_meterView.topAnchor constraintEqualToAnchor:_bpmLabel.firstBaselineAnchor
                                             constant:-_bpmLabel.font.capHeight],
        [_meterView.leadingAnchor constraintEqualToAnchor:parent.leadingAnchor constant:margin],
        [_meterView.widthAnchor constraintEqualToConstant:240],
        [_meterView.heightAnchor constraintEqualToConstant:8],

        [_peakLabel.topAnchor constraintEqualToAnchor:_meterView.bottomAnchor constant:8],
        [_peakLabel.leadingAnchor constraintEqualToAnchor:_meterView.leadingAnchor],

        [_clipLabel.centerYAnchor constraintEqualToAnchor:_meterView.centerYAnchor],
        [_clipLabel.leadingAnchor constraintEqualToAnchor:_meterView.trailingAnchor constant:10],

        [_bpmLabel.topAnchor constraintEqualToAnchor:parent.topAnchor constant:margin + topInset - 8],
        [_bpmLabel.trailingAnchor constraintEqualToAnchor:_bpmUnitLabel.leadingAnchor constant:-6],
        [_bpmUnitLabel.firstBaselineAnchor constraintEqualToAnchor:_bpmLabel.firstBaselineAnchor],
        [_bpmUnitLabel.trailingAnchor constraintEqualToAnchor:parent.trailingAnchor constant:-margin],
        [_dotsLabel.topAnchor constraintEqualToAnchor:_bpmLabel.bottomAnchor constant:2],
        [_dotsLabel.trailingAnchor constraintEqualToAnchor:parent.trailingAnchor constant:-margin],

        [_sourceLabel.bottomAnchor constraintEqualToAnchor:parent.bottomAnchor constant:-margin],
        [_sourceLabel.leadingAnchor constraintEqualToAnchor:parent.leadingAnchor constant:margin],

        [_clockLabel.bottomAnchor constraintEqualToAnchor:parent.bottomAnchor constant:-margin],
        [_clockLabel.trailingAnchor constraintEqualToAnchor:parent.trailingAnchor constant:-margin],

        [_hintLabel.bottomAnchor constraintEqualToAnchor:parent.bottomAnchor constant:-margin],
        [_hintLabel.centerXAnchor constraintEqualToAnchor:parent.centerXAnchor],

        [_ringView.bottomAnchor constraintEqualToAnchor:_hintLabel.topAnchor constant:-8],
        [_ringView.centerXAnchor constraintEqualToAnchor:parent.centerXAnchor],
        [_ringView.widthAnchor constraintEqualToConstant:ringSize],
        [_ringView.heightAnchor constraintEqualToConstant:ringSize],
    ]];
}

#pragma mark - Show / hide

- (void)show
{
    if (_visible)
        return;
    if (_awaitingEscRelease)
        [self finishCloseRestoringFocus:NO];
    _visible = YES;
    _shownAt = CACurrentMediaTime();
    _hasLastValues = NO;   /* force every label to redraw on the first tick after showing */
    [self refreshDeviceName];
    self.hudHidden = _hudHidden;   /* re-apply the owner's saved choice */
    [self applyHudAlpha];
    _escDownAt = 0;
    _ringView.hidden = YES;
    _hintLabel.hidden = NO;
    _closeHintLabel.hidden = YES;   /* only once activation is refused again */
    [_metalView prepareForShow];

    NSRunningApplication *front = NSWorkspace.sharedWorkspace.frontmostApplication;
    _previousApp = [front isEqual:NSRunningApplication.currentApplication] ? nil : front;

    [_window orderFrontRegardless];
    [self takeFocus];
    [self installEscMonitor];
    [self ensureActivation];
    [self setCursorHidden:YES];   /* nothing to point at on a stage display */
}

/// Balanced NSCursor hide/unhide (the calls nest, so never hide twice).
- (void)setCursorHidden:(BOOL)hidden
{
    if (hidden == _cursorHidden)
        return;
    _cursorHidden = hidden;
    if (hidden)
        [NSCursor hide];
    else
        [NSCursor unhide];
}

/// Activation requested while the desktop-switch animation is still running is ignored, so
/// retry a few times after it settles until focus actually lands.
- (void)refocusAfterSpaceChange
{
    static const double kDelays[] = { 0.15, 0.4, 0.8, 1.5 };
    __weak typeof(self) weakSelf = self;
    for (size_t i = 0; i < sizeof(kDelays) / sizeof(kDelays[0]); i++) {
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(kDelays[i] * NSEC_PER_SEC)),
                       dispatch_get_main_queue(), ^{
            typeof(self) strongSelf = weakSelf;
            if (!strongSelf || !strongSelf->_visible || !strongSelf->_window.isOnActiveSpace)
                return;
            if (NSApp.isActive && strongSelf->_window.isKeyWindow)
                return;
            [strongSelf takeFocus];
        });
    }
}

- (void)takeFocus
{
    [NSApp activateIgnoringOtherApps:YES];
    [_window makeKeyWindow];
    [_window makeFirstResponder:_contentView];
}

/// Activation can be refused (cooperative activation on macOS 14+). Retry once, then fall back
/// to a global monitor so the visualizer can always be closed, at the cost of Esc leaking.
- (void)ensureActivation
{
    __weak typeof(self) weakSelf = self;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(kActivationRetryDelay * NSEC_PER_SEC)),
                   dispatch_get_main_queue(), ^{
        typeof(self) strongSelf = weakSelf;
        if (!strongSelf || !strongSelf->_visible || NSApp.isActive)
            return;
        [NSApp activateIgnoringOtherApps:YES];
        [strongSelf->_window makeKeyWindow];
    });
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(kActivationGiveUpDelay * NSEC_PER_SEC)),
                   dispatch_get_main_queue(), ^{
        typeof(self) strongSelf = weakSelf;
        if (!strongSelf || !strongSelf->_visible || NSApp.isActive || strongSelf->_escFallbackMonitor)
            return;
        /* Last resort: a global monitor can't consume Esc (the app behind also gets it) and
         * receives nothing without Input Monitoring permission. Double-click or the Wave
         * shortcut still close the visualizer in that case. */
        NSLog(@"Wave visualizer: app activation refused; falling back to a global Esc monitor");
        strongSelf->_escFallbackMonitor = [NSEvent
            addGlobalMonitorForEventsMatchingMask:NSEventMaskKeyDown | NSEventMaskKeyUp
                                          handler:^(NSEvent *event) {
                [weakSelf handleEscEvent:event];
            }];
        /* Without Input Monitoring that monitor hears nothing: say how to close instead
         * (never prompted for; Wave works without it). */
        if (!CGPreflightListenEventAccess())
            [strongSelf showCloseHint];
    });
}

/// Top-centre "Double-click to close", while Esc cannot reach the visualizer.
- (void)showCloseHint
{
    if (!_closeHintLabel) {
        _closeHintLabel = [self makeHudLabel];
        _closeHintLabel.alphaValue = 0.7;
        _closeHintLabel.stringValue = NSLocalizedString(@"wave.visualizer.closeHint", nil);
        _closeHintLabel.translatesAutoresizingMaskIntoConstraints = NO;
        [_contentView addSubview:_closeHintLabel];
        [NSLayoutConstraint activateConstraints:@[
            [_closeHintLabel.topAnchor constraintEqualToAnchor:_contentView.safeAreaLayoutGuide.topAnchor constant:24],
            [_closeHintLabel.centerXAnchor constraintEqualToAnchor:_contentView.centerXAnchor],
        ]];
    }
    _closeHintLabel.hidden = NO;
}

- (void)hide
{
    [self hideRestoringFocus:YES];
}

- (void)hideRestoringFocus:(BOOL)restoreFocus
{
    if (_awaitingEscRelease) {
        [self finishCloseRestoringFocus:restoreFocus];
        return;
    }
    if (!_visible)
        return;
    _visible = NO;
    _escDownAt = 0;
    [self setRecording:NO];
    [self setCursorHidden:NO];
    [_window orderOut:nil];
    [self removeEscMonitors];
    /* Only hand focus back if we still hold it: the user may have switched apps meanwhile. */
    if (restoreFocus && NSApp.isActive && _previousApp && !_previousApp.terminated)
        [_previousApp activateWithOptions:0];
    _previousApp = nil;
}

/// Hold-complete close: hide now, but keep the monitors (and focus) until Esc is released.
- (void)dismissAwaitingEscRelease
{
    _visible = NO;
    _escDownAt = 0;
    _awaitingEscRelease = YES;
    [self setRecording:NO];
    [self setCursorHidden:NO];
    [_window orderOut:nil];
    __weak typeof(self) weakSelf = self;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(kEscReleaseTimeout * NSEC_PER_SEC)),
                   dispatch_get_main_queue(), ^{
        typeof(self) strongSelf = weakSelf;
        if (strongSelf && strongSelf->_awaitingEscRelease)
            [strongSelf finishCloseRestoringFocus:YES];
    });
    if (self.onClose)
        self.onClose();
}

- (void)finishCloseRestoringFocus:(BOOL)restoreFocus
{
    _awaitingEscRelease = NO;
    [self removeEscMonitors];
    if (restoreFocus && NSApp.isActive && _previousApp && !_previousApp.terminated)
        [_previousApp activateWithOptions:0];
    _previousApp = nil;
}

/// R (no modifiers) toggles a recording of this screen through onRecordKey.
- (BOOL)handleRecordEvent:(NSEvent *)event
{
    if (!self.onRecordKey || !_visible || event.keyCode != kVK_ANSI_R)
        return NO;
    NSEventModifierFlags mods = event.modifierFlags & NSEventModifierFlagDeviceIndependentFlagsMask
        & (NSEventModifierFlagCommand | NSEventModifierFlagOption | NSEventModifierFlagControl | NSEventModifierFlagShift);
    if (mods != 0)
        return NO;
    if (event.type == NSEventTypeKeyDown && !event.isARepeat)
        self.onRecordKey(_window.screen ?: NSScreen.mainScreen);
    return YES;
}

- (NSInteger)recordingBadgeWindowNumber
{
    return _recWindow.windowNumber > 0 ? _recWindow.windowNumber : 0;
}

- (NSInteger)visualizerWindowNumber
{
    return _window.isVisible && _window.windowNumber > 0 ? _window.windowNumber : 0;
}

- (NSString *)recordingTextFor:(NSString *)timecode
{
    return [NSString stringWithFormat:NSLocalizedString(@"wave.visualizer.recording", nil), timecode];
}

/// "● REC 00:01:23" badge at the top centre, in its own window kept out of screen captures
/// (sharingType none) so it never ends up in the recording of this screen.
- (void)setRecording:(BOOL)recording
{
    /* Before any early return: the recording clock and the hidden timecode corner follow the
     * recording even without a badge. */
    if (recording && !_recording)
        _recordStart = CACurrentMediaTime();
    _recording = recording;
    _clockLabel.hidden = recording || _hudHidden;   /* it would only be burnt into the video */
    if (!recording) {
        [_recWindow orderOut:nil];
        _recWindow = nil;
        _recLabel = nil;
        _lastRecText = nil;
        return;
    }
    if (_recWindow || !_window)
        return;
    /* Size the pill for the widest time so it never resizes while the clock runs. */
    NSTextField *label = [NSTextField labelWithString:[self recordingTextFor:@"00:00:00"]];
    label.font = [NSFont monospacedDigitSystemFontOfSize:13 weight:NSFontWeightSemibold];
    label.textColor = NSColor.whiteColor;
    NSSize size = label.fittingSize;
    _recLabel = label;
    NSRect screen = _window.frame;
    // Below the camera housing (notch) on MacBooks that have one.
    CGFloat notch = _window.screen.safeAreaInsets.top;
    NSRect frame = NSMakeRect(NSMidX(screen) - (size.width + 24) / 2, NSMaxY(screen) - notch - 24 - (size.height + 10),
                              size.width + 24, size.height + 10);
    NSWindow *badge = [[NSWindow alloc] initWithContentRect:frame styleMask:NSWindowStyleMaskBorderless
                                                    backing:NSBackingStoreBuffered defer:NO];
    badge.opaque = NO;
    badge.backgroundColor = NSColor.clearColor;
    badge.hasShadow = NO;
    badge.ignoresMouseEvents = YES;
    badge.releasedWhenClosed = NO;
    badge.level = _window.level + 1;
    badge.sharingType = NSWindowSharingNone;
    badge.collectionBehavior = _window.collectionBehavior;
    NSView *pill = [[NSView alloc] initWithFrame:NSMakeRect(0, 0, frame.size.width, frame.size.height)];
    pill.wantsLayer = YES;
    pill.layer.backgroundColor = [NSColor.systemRedColor colorWithAlphaComponent:0.85].CGColor;
    pill.layer.cornerRadius = frame.size.height / 2;
    label.frame = NSMakeRect(12, 5, size.width, size.height);
    [pill addSubview:label];
    badge.contentView = pill;
    [badge orderFrontRegardless];
    _recWindow = badge;
}

/// Returns YES when the event was an Esc press/release (consumed by the caller).
- (BOOL)handleEscEvent:(NSEvent *)event
{
    if (event.keyCode != kEscKeyCode)
        return NO;
    if (_awaitingEscRelease) {
        if (event.type == NSEventTypeKeyUp)
            [self finishCloseRestoringFocus:YES];
        return YES;   /* swallow the remaining repeats */
    }
    if (event.type == NSEventTypeKeyDown) {
        if (!event.isARepeat && _escDownAt == 0) {
            _escDownAt = CACurrentMediaTime();
            _ringLayer.strokeEnd = 0;
            _ringView.hidden = NO;
            _hintLabel.hidden = NO;
        }
    } else if (event.type == NSEventTypeKeyUp) {
        _escDownAt = 0;   /* released too early: cancel */
        _ringView.hidden = YES;
    }
    return YES;
}

- (void)installEscMonitor
{
    __weak typeof(self) weakSelf = self;
    _escLocalMonitor = [NSEvent addLocalMonitorForEventsMatchingMask:NSEventMaskKeyDown | NSEventMaskKeyUp
        handler:^NSEvent *(NSEvent *event) {
            if ([weakSelf handleRecordEvent:event] || [weakSelf handleHudEvent:event])
                return nil;
            return [weakSelf handleEscEvent:event] ? nil : event;
        }];
    /* Losing focus (another desktop, Cmd-Tab) keeps the visualizer up. Only a pending
     * hold-close is finished, since its Esc release can no longer reach us. */
    _resignObserver = [NSNotificationCenter.defaultCenter
        addObserverForName:NSApplicationDidResignActiveNotification
                    object:nil
                     queue:NSOperationQueue.mainQueue
                usingBlock:^(NSNotification *note) {
        (void)note;
        typeof(self) strongSelf = weakSelf;
        if (strongSelf && strongSelf->_awaitingEscRelease)
            [strongSelf finishCloseRestoringFocus:NO];
    }];
    /* Coming back to the visualizer's desktop: take focus again so a held Esc still works and
     * never reaches the app behind. */
    _spaceObserver = [NSWorkspace.sharedWorkspace.notificationCenter
        addObserverForName:NSWorkspaceActiveSpaceDidChangeNotification
                    object:nil
                     queue:NSOperationQueue.mainQueue
                usingBlock:^(NSNotification *note) {
        (void)note;
        [weakSelf refocusAfterSpaceChange];
    }];
}

- (void)removeEscMonitors
{
    if (_escLocalMonitor) {
        [NSEvent removeMonitor:_escLocalMonitor];
        _escLocalMonitor = nil;
    }
    if (_escFallbackMonitor) {
        [NSEvent removeMonitor:_escFallbackMonitor];
        _escFallbackMonitor = nil;
    }
    if (_resignObserver) {
        [NSNotificationCenter.defaultCenter removeObserver:_resignObserver];
        _resignObserver = nil;
    }
    if (_spaceObserver) {
        [NSWorkspace.sharedWorkspace.notificationCenter removeObserver:_spaceObserver];
        _spaceObserver = nil;
    }
}

- (void)dismiss
{
    [self hide];
    if (self.onClose)
        self.onClose();
}

- (BOOL)sparklesEnabled
{
    return _metalView.sparklesEnabled;
}

- (void)setSparklesEnabled:(BOOL)enabled
{
    _metalView.sparklesEnabled = enabled;
}

- (BOOL)isVisible
{
    return _visible;
}

#pragma mark - Tick

- (void)tickWithElapsedMs:(unsigned)elapsedMs
{
    if (!_visible)
        return;
    [_metalView tickWithElapsedMs:elapsedMs];

    NSTimeInterval now = CACurrentMediaTime();
    if (_escDownAt > 0) {
        double progress = (now - _escDownAt) / kEscHoldDuration;
        if (progress >= 1.0) {
            [self dismissAwaitingEscRelease];
            return;
        }
        [CATransaction begin];
        [CATransaction setDisableActions:YES];
        _ringLayer.strokeEnd = (CGFloat)progress;
        [CATransaction commit];
    } else if (!_hintLabel.hidden && now - _shownAt > kHintDuration) {
        _hintLabel.hidden = YES;
    }

    if (now - _deviceCheckedAt >= kDeviceRefreshInterval)
        [self refreshDeviceName];
    [self updateHudAt:now];
    _hasLastValues = YES;
}

- (void)refreshDeviceName
{
    if (wave_capture_output_name(_deviceName, sizeof _deviceName) != 0)
        _deviceName[0] = '\0';
    _deviceCheckedAt = CACurrentMediaTime();
}

/// Sets a label's text only when it changed (no relayout per tick).
static void set_text(NSTextField *label, NSString *text, NSString *__strong *last, BOOL force)
{
    if (force || ![text isEqualToString:*last]) {
        label.stringValue = text;
        *last = text;
    }
}

- (void)updateHudAt:(CFTimeInterval)now
{
    BOOL force = !_hasLastValues;
    char hold[16], rms[16], tc[24];

    /* Top-left: LED meter, small PEAK · RMS numbers under it, red CLIP beside it. */
    float holdDb = [_metalView holdDb], rmsDb = [_metalView rmsDb];
    BOOL clip = [_metalView clipping];
    [_meterView setRmsDb:rmsDb holdDb:holdDb clipping:clip];
    wave_level_format_db(holdDb, hold, sizeof hold);
    wave_level_format_db(rmsDb, rms, sizeof rms);
    NSString *peak = [NSString stringWithFormat:@"%@ %5s   %@ %5s  %@",
        NSLocalizedString(@"wave.visualizer.peak", nil), hold,
        NSLocalizedString(@"wave.visualizer.rms", nil), rms,
        NSLocalizedString(@"wave.visualizer.dbfs", nil)];
    set_text(_peakLabel, peak, &_lastPeakText, force);
    if (force || clip != _lastClip) {
        _clipLabel.hidden = !clip || _hudHidden;
        _lastClip = clip;
    }

    /* Top-right: large tempo, beat dots in the effect's accent colour; dim until steady. */
    unsigned bpm = [_metalView bpm];
    NSString *dots = @"○ ○ ○ ○";
    if (bpm) {
        unichar c[7] = { 0x25CB, ' ', 0x25CB, ' ', 0x25CB, ' ', 0x25CB };   /* ○ */
        c[([_metalView beatPhase] % 4) * 2] = 0x25CF;                         /* ● */
        dots = [NSString stringWithCharacters:c length:7];
    }
    /* Fixed 3-character value field so the label never shifts as the number changes. */
    set_text(_bpmLabel, bpm ? [NSString stringWithFormat:@"%3u", bpm] : @"---", &_lastBpmText, force);
    set_text(_dotsLabel, dots, &_lastDotsText, force);
    CGFloat ar, ag, ab;
    [_metalView getAccentRed:&ar green:&ag blue:&ab];
    if (force || fabs(ar - _lastAccentR) + fabs(ag - _lastAccentG) + fabs(ab - _lastAccentB) > 0.03) {
        _dotsLabel.textColor = [NSColor colorWithSRGBRed:ar green:ag blue:ab alpha:1.0];
        _lastAccentR = ar;
        _lastAccentG = ag;
        _lastAccentB = ab;
    }
    BOOL steady = bpm && [_metalView beatStable];
    if (force || steady != _lastSteady) {
        _lastSteady = steady;
        [self applyHudAlpha];
    }

    /* Bottom-left: output device · sample rate. */
    double rate = wave_capture_sample_rate();
    NSString *rateText = @"";
    if (rate > 0.0) {
        double khz = rate / 1000.0;
        rateText = fabs(khz - round(khz)) < 0.05 ? [NSString stringWithFormat:@"%.0f kHz", khz]
                                                  : [NSString stringWithFormat:@"%.1f kHz", khz];
    }
    NSString *device = _deviceName[0] ? @(_deviceName) : @"";
    NSString *source = device.length && rateText.length ? [NSString stringWithFormat:@"%@ · %@", device, rateText]
                                                        : (device.length ? device : rateText);
    set_text(_sourceLabel, source, &_lastSourceText, force);

    /* Bottom-right: time since opening. While recording it is hidden (it would be burnt into
     * the video) and the recording time runs in the REC badge, which captures leave out. */
    if (_recording) {
        wave_format_timecode((now - _recordStart) * 1000.0, tc, sizeof tc);
        if (_recLabel) {
            NSString *rec = [self recordingTextFor:@(tc)];
            if (![rec isEqualToString:_lastRecText]) {
                _recLabel.stringValue = rec;
                _lastRecText = rec;
            }
        }
    } else {
        wave_format_timecode((now - _shownAt) * 1000.0, tc, sizeof tc);
        set_text(_clockLabel, @(tc), &_lastClockText, force);
    }
}

/// Per-view opacity by role: primary, secondary, or tempo still settling.
- (void)applyHudAlpha
{
    CGFloat tempo = _lastSteady ? 1.0 : kUnsteadyAlpha;
    _meterView.alphaValue = 1.0;
    _peakLabel.alphaValue = kSecondaryAlpha;
    _bpmLabel.alphaValue = tempo;
    _bpmUnitLabel.alphaValue = kSecondaryAlpha;
    _dotsLabel.alphaValue = tempo;
    _sourceLabel.alphaValue = kSecondaryAlpha;
    _clockLabel.alphaValue = kSecondaryAlpha;
}

- (void)setHudHidden:(BOOL)hidden
{
    _hudHidden = hidden;
    for (NSView *v in _hudViews)
        v.hidden = hidden;
    _clockLabel.hidden = hidden || _recording;
    _clipLabel.hidden = hidden || !_lastClip;
}

/// H (no modifiers) hides/shows the corner readouts; the owner persists the choice.
- (BOOL)handleHudEvent:(NSEvent *)event
{
    if (!_visible || event.keyCode != kVK_ANSI_H)
        return NO;
    NSEventModifierFlags mods = event.modifierFlags & NSEventModifierFlagDeviceIndependentFlagsMask
        & (NSEventModifierFlagCommand | NSEventModifierFlagOption | NSEventModifierFlagControl | NSEventModifierFlagShift);
    if (mods != 0)
        return NO;
    if (event.type == NSEventTypeKeyDown && !event.isARepeat) {
        self.hudHidden = !_hudHidden;
        if (self.onHudHiddenChanged)
            self.onHudHiddenChanged(_hudHidden);
    }
    return YES;
}

@end
