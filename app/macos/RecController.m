// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import "RecController.h"

#import <Carbon/Carbon.h>

#import "AppSettings.h"
#import "HotKeyCenter.h"
#import "RecAreaFrame.h"
#import "RecCountdownWindow.h"
#import "RecPanel.h"
#import "RecRecorder.h"
#import "SnapOverlayWindow.h"
#import "TMTPrivacy.h"
#import "TMTTheme.h"

#include "rec_filename.h"
#include "rec_session.h"
#include "rec_size.h"
#include "rec_time.h"
#include "snap_platform.h"

#include <math.h>
#include <string.h>
#include <time.h>

static NSString *const kEnabled = @"rec.enabled";
static NSString *const kShortcut = @"rec.shortcut";
static NSString *const kMode = @"rec.mode";
static NSString *const kSystemAudio = @"rec.systemAudio";
static NSString *const kMicrophone = @"rec.microphone";
static NSString *const kFormat = @"rec.format";
static NSString *const kFormatHEVC = @"hevc";
static NSString *const kFormatH264 = @"h264";
static NSString *const kFolder = @"rec.folder";

typedef struct {
    UInt32 key, modifiers;
    const char *label;
} RecShortcut;

static const RecShortcut kShortcuts[] = {
    { kVK_ANSI_5, cmdKey | shiftKey, "⌘⇧5" },
    { kVK_ANSI_R, optionKey | cmdKey, "⌥⌘R" },
};
static const NSInteger kShortcutCount = (NSInteger)(sizeof(kShortcuts) / sizeof(kShortcuts[0]));
static const NSInteger kShortcutTagBase = 500;
static const uint32_t kCountdownMs = 3000;
static const unsigned kMaxNameAttempts = 999;
static const NSTimeInterval kQuitWait = 3.0;
static const CGFloat kBorderWidth = 2;

static uint64_t now_ms(void)
{
    return clock_gettime_nsec_np(CLOCK_UPTIME_RAW) / 1000000u;
}

static uint32_t display_id(NSScreen *screen)
{
    return [screen.deviceDescription[@"NSScreenNumber"] unsignedIntValue];
}

@interface RecController ()
- (void)liveFrame:(void *)frame source:(SnapRect)source;
@end

/// ctx is the controller, which lives as long as the app.
static void rec_live_frame(void *frame, SnapRect source, void *ctx)
{
    [(__bridge RecController *)ctx liveFrame:frame source:source];
}

@implementation RecController {
    SnapLiveView *_liveView;           // Area loupe stream, one display at a time
    SnapOverlayWindow *_liveOverlay;   // overlay whose display _liveView streams
    NSUserDefaults *_defaults;
    UInt32 _openToken, _stopToken;
    RecSession _session;

    RecPanel *_panel;
    NSPoint _panelOrigin;              // last user-dragged position, this session
    BOOL _hasPanelOrigin;
    NSArray<SnapOverlayWindow *> *_overlays;
    NSArray<NSScreen *> *_overlayScreens;
    SnapWindowInfo *_globalWindows;    // global top-left frames, while overlays are up
    size_t _globalWindowCount;
    NSWindow *_border;
    RecTarget *_target;                // Window / Area pick; Screen is resolved at Record
    NSRunningApplication *_previousApp;

    RecCountdownWindow *_countdown;
    NSTimer *_countdownTimer;
    id _keyMonitor;

    RecRecorder *_recorder;
    BOOL _micThisRun;
    BOOL _systemThisRun;
    BOOL _quickRun;                    // started by toggleQuickRecordingOfScreen: (Wave)
    BOOL _suppressReveal;              // this stop saves without showing Finder
    NSArray<NSNumber *> *_extraExclude; // caller's own windows to keep out of the next recording
    NSStatusItem *_statusItem;
    NSMenuItem *_elapsedItem, *_openItem, *_stopItem;
    BOOL _statusRecording;             // status item shows the recording look
    BOOL _blinkOn;                     // red dot phase, flips every 0.5 s
    NSTimer *_elapsedTimer;
    char _lastElapsed[16];
    BOOL _finished;                    // stop completion ran
    BOOL _quitting;                    // no alerts or UI while the app quits

    NSStackView *_sectionView;
    NSButton *_enableBox, *_openButton, *_systemBox, *_micBox, *_chooseButton;
    NSPopUpButton *_shortcutPopup, *_formatPopup;
    NSTextField *_hintLabel, *_folderLabel;
}

- (instancetype)initWithDefaults:(NSUserDefaults *)defaults
{
    if ((self = [super init])) {
        _defaults = defaults;
        [_defaults registerDefaults:@{ kEnabled: @YES, kShortcut: @0, kMode: @0, kSystemAudio: @YES,
                                      kMicrophone: @NO, kFormat: kFormatHEVC }];
        rec_session_init(&_session, kCountdownMs);
    }
    return self;
}

- (void)dealloc
{
    [self unregisterOpenHotKey];
    [self unregisterStopHotKey];
    [self closeOverlays];
}

#pragma mark - Lifecycle / hotkeys

- (void)start
{
    if (snap_platform_supported() && [_defaults boolForKey:kEnabled])
        [self registerOpenHotKey];
    [self refreshSection];
}

- (NSInteger)shortcutIndex
{
    NSInteger value = [_defaults integerForKey:kShortcut];
    return value >= 0 && value < kShortcutCount ? value : 0;
}

- (void)unregisterOpenHotKey
{
    if (_openToken)
        [HotKeyCenter.shared unregisterToken:_openToken];
    _openToken = 0;
}

- (void)registerOpenHotKey
{
    [self unregisterOpenHotKey];
    const RecShortcut *shortcut = &kShortcuts[[self shortcutIndex]];
    __weak RecController *weakSelf = self;
    _openToken = [HotKeyCenter.shared registerKeyCode:shortcut->key carbonModifiers:shortcut->modifiers
                                              handler:^{ [weakSelf openPanel]; }];
    if (_openToken)
        return;
    NSString *label = @(shortcut->label);   // UTF-8 label: never %s
    // Asynchronous: this can run during app launch, and a modal alert must not block startup.
    dispatch_async(dispatch_get_main_queue(), ^{
        [self showAlertTitleKey:@"alert.rec.hotkey.title"
                        message:[NSString stringWithFormat:NSLocalizedString(@"alert.rec.hotkey.message", nil), label]];
    });
}

/// ⌘⇧E exists only while recording, so it never shadows other apps otherwise.
- (void)registerStopHotKey
{
    [self unregisterStopHotKey];
    __weak RecController *weakSelf = self;
    _stopToken = [HotKeyCenter.shared registerKeyCode:kVK_ANSI_E carbonModifiers:cmdKey | shiftKey
                                              handler:^{ [weakSelf stopRecording]; }];
}

- (void)unregisterStopHotKey
{
    if (_stopToken)
        [HotKeyCenter.shared unregisterToken:_stopToken];
    _stopToken = 0;
}

- (BOOL)isBusy
{
    return _recorder != nil;
}

- (void)handleQuit
{
    _quitting = YES;
    if (_session.state == REC_COUNTDOWN) {
        [self cancelCountdown];
        return;
    }
    if (_session.state == REC_RECORDING)
        [self stopRecording];
    else if (_session.state != REC_FINISHING)
        return;
    // Recording or already finishing (stopped just before quit): wait for the file,
    // or the process exits before the movie header is written.
    NSDate *deadline = [NSDate dateWithTimeIntervalSinceNow:kQuitWait];
    while (!_finished && deadline.timeIntervalSinceNow > 0)
        [NSRunLoop.mainRunLoop runMode:NSDefaultRunLoopMode beforeDate:[NSDate dateWithTimeIntervalSinceNow:0.05]];
}

#pragma mark - Alerts

- (void)showAlertTitleKey:(NSString *)titleKey message:(NSString *)message
{
    if (_quitting)
        return;
    NSAlert *alert = [[NSAlert alloc] init];
    alert.messageText = NSLocalizedString(titleKey, nil);
    alert.informativeText = message;
    [alert addButtonWithTitle:NSLocalizedString(@"alert.ok", nil)];
    [NSApp activateIgnoringOtherApps:YES];
    [alert runModal];
}

- (void)showRecordingError:(nullable NSString *)detail
{
    [self showAlertTitleKey:@"alert.rec.error.title"
                    message:detail.length ? detail : NSLocalizedString(@"alert.rec.error.message", nil)];
}

/// One dialog at a time: the very first ask is the system's own prompt; every later blocked
/// start gets ours with a button to the pane.
- (BOOL)ensurePermission
{
    if (snap_permission_granted())
        return YES;
    if (TMTPrivacyFirstAsk(@"ScreenCapture"))
        return snap_permission_request() != 0;
    NSString *app = TMTAppDisplayName();
    TMTPrivacyAlert(NSLocalizedString(@"alert.rec.permission.title", nil),
                    [NSString stringWithFormat:NSLocalizedString(@"alert.rec.permission.message", nil), app],
                    app, TMTPrivacyPaneScreenCapture);
    return NO;
}

#pragma mark - Panel

- (NSScreen *)screenUnderMouse
{
    NSPoint mouse = NSEvent.mouseLocation;
    for (NSScreen *screen in NSScreen.screens) {
        if (NSMouseInRect(mouse, screen.frame, NO))
            return screen;
    }
    return NSScreen.mainScreen ?: NSScreen.screens.firstObject;
}

- (void)openPanel
{
    if (!snap_platform_supported() || _session.state != REC_IDLE)
        return;
    if (_panel) {
        [NSApp activateIgnoringOtherApps:YES];
        [_panel makeKeyAndOrderFront:nil];
        return;
    }
    if (![self ensurePermission])
        return;
    // Up from the moment Rec opens (00:00), so it can be ⌘-dragged into place first.
    [self showStatusItem];
    NSRunningApplication *front = NSWorkspace.sharedWorkspace.frontmostApplication;
    _previousApp = [front.bundleIdentifier isEqualToString:NSBundle.mainBundle.bundleIdentifier] ? nil : front;

    NSInteger storedMode = [_defaults integerForKey:kMode];
    RecMode mode = storedMode >= RecModeScreen && storedMode <= RecModeArea ? (RecMode)storedMode : RecModeScreen;
    RecPanel *panel = [[RecPanel alloc] initWithMode:mode
                                         systemAudio:[_defaults boolForKey:kSystemAudio]
                                          microphone:[_defaults boolForKey:kMicrophone]];
    __weak RecController *weakSelf = self;
    panel.onModeChange = ^(RecMode newMode) { [weakSelf applyMode:newMode]; };
    panel.onAudioChange = ^(BOOL systemAudio, BOOL microphone) {
        RecController *strongSelf = weakSelf;
        if (!strongSelf)
            return;
        [strongSelf->_defaults setBool:systemAudio forKey:kSystemAudio];
        [strongSelf->_defaults setBool:microphone forKey:kMicrophone];
        [strongSelf refreshSection];
    };
    panel.onRecord = ^{ [weakSelf record]; };
    // Over the panel the overlays get no mouse events, so their loupe would freeze at
    // the panel's edge: hand them the pointer; the excluded rect then hides it.
    panel.onHover = ^{
        RecController *strongSelf = weakSelf;
        NSPoint mouse = NSEvent.mouseLocation;
        for (SnapOverlayWindow *overlay in strongSelf ? strongSelf->_overlays : nil) {
            if (NSMouseInRect(mouse, overlay.screenFrame, NO))
                [overlay pointerAtGlobal:mouse];
        }
    };
    panel.onClose = ^{
        RecController *strongSelf = weakSelf;
        if (!strongSelf)
            return;
        [strongSelf closePanel];   // Esc closes everything, overlays included
        [strongSelf restorePreviousApp];
    };
    _panel = panel;

    // Where the user last dragged it this session, if that spot is still on a screen.
    NSSize size = panel.frame.size;
    NSRect remembered = { _panelOrigin, size };
    BOOL onScreen = NO;
    for (NSScreen *screen in NSScreen.screens)
        onScreen = onScreen || NSContainsRect(screen.visibleFrame, remembered);
    if (_hasPanelOrigin && onScreen) {
        [panel setFrameOrigin:_panelOrigin];
    } else {
        NSRect visible = [self screenUnderMouse].visibleFrame;
        [panel setFrameOrigin:NSMakePoint(NSMidX(visible) - size.width / 2, NSMinY(visible) + 80)];
    }
    [NSNotificationCenter.defaultCenter addObserver:self
                                           selector:@selector(panelDidMove:)
                                               name:NSWindowDidMoveNotification
                                             object:panel];
    [NSApp activateIgnoringOtherApps:YES];
    [panel makeKeyAndOrderFront:nil];
    [self applyMode:mode];
}

- (void)closePanel
{
    [self closeOverlays];
    [self hideBorder];
    if (_panel)
        [NSNotificationCenter.defaultCenter removeObserver:self name:NSWindowDidMoveNotification object:_panel];
    [_panel orderOut:nil];
    _panel = nil;
    _target = nil;
    if (_session.state == REC_IDLE)
        [self removeStatusItem];   // Rec closed without recording
}

- (void)panelDidMove:(NSNotification *)notification
{
    NSWindow *panel = notification.object;
    _panelOrigin = panel.frame.origin;
    for (SnapOverlayWindow *overlay in _overlays)
        [overlay setExcludedGlobalRect:panel.frame];
    _hasPanelOrigin = YES;
}

- (void)restorePreviousApp
{
    [_previousApp activateWithOptions:0];
    _previousApp = nil;
}

- (void)applyMode:(RecMode)mode
{
    [_defaults setInteger:mode forKey:kMode];
    [self closeOverlays];
    [self hideBorder];
    _target = nil;
    if (mode == RecModeScreen) {
        NSScreen *screen = [self screenUnderMouse];
        [_panel setTargetSummary:[self pixelSummaryFor:screen.frame.size scale:screen.backingScaleFactor]];
        [_panel setRecordEnabled:YES];
        return;
    }
    [_panel setTargetSummary:nil];
    [_panel setRecordEnabled:NO];
    [self showOverlaysForMode:mode];
}

- (NSString *)pixelSummaryFor:(NSSize)points scale:(CGFloat)scale
{
    RecSize fit = rec_fit_size((uint32_t)llround(points.width * scale), (uint32_t)llround(points.height * scale),
                               [self hevc] ? REC_MAX_SIDE_HEVC : REC_MAX_SIDE_H264);
    return [NSString stringWithFormat:@"%u × %u", fit.width, fit.height];
}

#pragma mark - Selection overlays

- (void)showOverlaysForMode:(RecMode)mode
{
    NSArray<NSScreen *> *screens = NSScreen.screens;
    if (screens.count == 0)
        return;
    NSMutableArray<SnapOverlayWindow *> *overlays = [NSMutableArray arrayWithCapacity:screens.count];
    __weak RecController *weakSelf = self;
    for (NSScreen *screen in screens) {
        SnapOverlayWindow *overlay = [[SnapOverlayWindow alloc]
            initWithScreen:screen
                     image:NULL
                  onSelect:^(SnapRect rect) { [weakSelf selectArea:rect screen:screen]; }
                  onCancel:^{
                      // Deferred: called from the overlay's own keyDown:/mouseUp:.
                      dispatch_async(dispatch_get_main_queue(), ^{ [weakSelf closeOverlays]; });
                  }];
        if (mode == RecModeWindow)
            overlay.onPick = ^(uint32_t windowID) { [weakSelf pickWindow:windowID]; };
        // Window mode needs no pixel precision; Area gets Snap's live loupe.
        if (mode == RecModeArea) {
            __weak SnapOverlayWindow *weakOverlay = overlay;
            uint32_t displayID = display_id(screen);
            overlay.onLoupeSource = ^(SnapRect source, SnapPixelRect pixels) {
                [weakSelf loupeOverlay:weakOverlay display:displayID source:source pixels:pixels];
            };
        } else {
            overlay.showsLoupe = NO;
        }
        // The overlay forces the crosshair on every move (it tracks even under
        // the panel); runs right after that, so the panel gets the normal arrow.
        overlay.onPointer = ^(NSPoint global) {
            (void)global;
            RecController *strongSelf = weakSelf;
            if (strongSelf && NSMouseInRect(NSEvent.mouseLocation, strongSelf->_panel.frame, NO))
                [NSCursor.arrowCursor set];
        };
        [overlays addObject:overlay];
    }
    _overlays = overlays;
    _overlayScreens = screens;
    if (mode == RecModeWindow)
        [self listWindows];
    // The panel stays key so it keeps its active (bright) look; the overlays track
    // the mouse without key status, and the panel's Esc cancels picking first.
    for (SnapOverlayWindow *overlay in overlays) {
        [overlay setExcludedGlobalRect:_panel.frame];   // no loupe/highlight under the panel
        [overlay orderFrontRegardless];
    }
    [_panel makeKeyWindow];
}

/// Same conversion as SnapController: global top-left frames become each
/// overlay's display-local frames.
- (void)listWindows
{
    enum { kMaxWindows = 256 };
    SnapWindowInfo *global = malloc(kMaxWindows * sizeof(*global));
    SnapWindowInfo *local = malloc(kMaxWindows * sizeof(*local));
    if (!global || !local) {
        free(global);
        free(local);
        return;   // no highlight; nothing to pick
    }
    uint32_t ownIDs[18];
    size_t ownCount = 0;
    for (SnapOverlayWindow *overlay in _overlays) {
        if (ownCount < 16 && overlay.windowNumber > 0)
            ownIDs[ownCount++] = (uint32_t)overlay.windowNumber;
    }
    if (_panel.windowNumber > 0)
        ownIDs[ownCount++] = (uint32_t)_panel.windowNumber;
    size_t count = snap_list_windows(global, kMaxWindows, ownIDs, ownCount, NULL, 0);
    for (NSUInteger i = 0; i < _overlays.count; i++) {
        NSNumber *number = _overlayScreens[i].deviceDescription[@"NSScreenNumber"];
        if (!number)
            continue;
        CGRect display = CGDisplayBounds(number.unsignedIntValue);
        for (size_t w = 0; w < count; w++) {
            local[w] = global[w];
            local[w].frame.x -= display.origin.x;
            local[w].frame.y -= display.origin.y;
        }
        [_overlays[i] setWindows:local count:count];
    }
    free(local);
    free(_globalWindows);
    _globalWindows = global;
    _globalWindowCount = count;
}

/// Same live loupe as SnapController: one stream, restarted when the pointer
/// changes display, without the overlays and the panel in the picture.
- (void)loupeOverlay:(SnapOverlayWindow *)overlay
             display:(uint32_t)displayID
              source:(SnapRect)source
              pixels:(SnapPixelRect)pixels
{
    if (!overlay || !_overlays)
        return;
    if (_liveView && overlay == _liveOverlay && !snap_live_view_failed(_liveView)) {
        snap_live_view_move(_liveView, source);
        return;
    }
    snap_live_view_stop(_liveView);
    uint32_t ids[18];
    size_t count = 0;
    for (SnapOverlayWindow *each in _overlays) {
        if (count < 16 && each.windowNumber > 0)
            ids[count++] = (uint32_t)each.windowNumber;
    }
    if (_panel.windowNumber > 0)
        ids[count++] = (uint32_t)_panel.windowNumber;
    _liveOverlay = overlay;
    _liveView = snap_live_view_start(displayID, source, (uint32_t)pixels.w, (uint32_t)pixels.h,
                                     ids, count, rec_live_frame, (__bridge void *)self);
}

- (void)liveFrame:(void *)frame source:(SnapRect)source
{
    [_liveOverlay showLiveFrame:frame source:source];
}

- (void)closeOverlays
{
    snap_live_view_stop(_liveView);
    _liveView = NULL;
    _liveOverlay = nil;
    for (SnapOverlayWindow *overlay in _overlays)
        [overlay orderOut:nil];
    if (_overlays)
        [NSCursor.arrowCursor set];
    _overlays = nil;
    _overlayScreens = nil;
    free(_globalWindows);
    _globalWindows = NULL;
    _globalWindowCount = 0;
    if (_panel.visible)
        [_panel makeKeyWindow];
}

/// Runs inside the overlay's mouseUp:, so the work is deferred.
- (void)selectArea:(SnapRect)rect screen:(NSScreen *)screen
{
    dispatch_async(dispatch_get_main_queue(), ^{
        [self closeOverlays];
        if (!self->_panel)
            return;
        RecTarget *target = [[RecTarget alloc] init];
        target.kind = RecTargetArea;
        target.displayID = display_id(screen);
        target.areaPoints = CGRectMake(rect.x, rect.y, rect.w, rect.h);
        target.scale = screen.backingScaleFactor;
        self->_target = target;
        NSRect frame = screen.frame;
        [self showAreaFrame:NSMakeRect(NSMinX(frame) + rect.x, NSMaxY(frame) - rect.y - rect.h, rect.w, rect.h)
                     screen:screen target:target];
        [self->_panel setTargetSummary:[self pixelSummaryFor:NSMakeSize(rect.w, rect.h) scale:target.scale]];
        [self->_panel setRecordEnabled:YES];
    });
}

- (void)pickWindow:(uint32_t)windowID
{
    if (windowID == 0)
        return;   // bare desktop: keep picking
    SnapRect frame = { 0, 0, 0, 0 };
    pid_t pid = 0;
    BOOL found = NO;
    for (size_t i = 0; i < _globalWindowCount; i++) {
        if (_globalWindows[i].id == windowID) {
            frame = _globalWindows[i].frame;
            pid = _globalWindows[i].pid;
            found = YES;
            break;
        }
    }
    if (!found)
        return;
    dispatch_async(dispatch_get_main_queue(), ^{
        [self closeOverlays];
        if (!self->_panel)
            return;
        // Scale of the display holding the window's centre.
        CGPoint centre = CGPointMake(frame.x + frame.w / 2, frame.y + frame.h / 2);
        CGFloat scale = NSScreen.mainScreen.backingScaleFactor;
        for (NSScreen *each in NSScreen.screens) {
            if (CGRectContainsPoint(CGDisplayBounds(display_id(each)), centre))
                scale = each.backingScaleFactor;
        }
        RecTarget *target = [[RecTarget alloc] init];
        target.kind = RecTargetWindow;
        target.windowID = windowID;
        target.scale = scale;
        self->_target = target;
        CGFloat primaryHeight = NSScreen.screens.firstObject.frame.size.height;
        [self showBorderAround:NSMakeRect(frame.x, primaryHeight - frame.y - frame.h, frame.w, frame.h)];
        NSString *name = pid > 0 ? [NSRunningApplication runningApplicationWithProcessIdentifier:pid].localizedName : nil;
        [self->_panel setTargetSummary:name.length ? name
                                                   : [self pixelSummaryFor:NSMakeSize(frame.w, frame.h) scale:scale]];
        [self->_panel setRecordEnabled:YES];
    });
}

#pragma mark - Border

/// rect: AppKit global frame of the target; the border sits just outside it.
- (void)showBorderAround:(NSRect)rect
{
    [self hideBorder];
    NSRect frame = NSInsetRect(rect, -kBorderWidth, -kBorderWidth);
    NSWindow *border = [[NSWindow alloc] initWithContentRect:frame
                                                   styleMask:NSWindowStyleMaskBorderless
                                                     backing:NSBackingStoreBuffered
                                                       defer:NO];
    border.opaque = NO;
    border.backgroundColor = NSColor.clearColor;
    border.hasShadow = NO;
    border.ignoresMouseEvents = YES;
    border.releasedWhenClosed = NO;
    border.level = NSStatusWindowLevel;
    border.collectionBehavior = NSWindowCollectionBehaviorCanJoinAllSpaces | NSWindowCollectionBehaviorFullScreenAuxiliary;
    border.sharingType = NSWindowSharingNone;   // never in a capture
    NSView *view = [[NSView alloc] initWithFrame:NSMakeRect(0, 0, frame.size.width, frame.size.height)];
    view.wantsLayer = YES;
    view.layer.borderWidth = kBorderWidth;
    view.layer.borderColor = NSColor.controlAccentColor.CGColor;
    border.contentView = view;
    [border orderFrontRegardless];
    _border = border;
}

/// Area mode: an editable frame (drag edges/corners to resize, inside to move);
/// every change rewrites the target's display-local top-left rect.
- (void)showAreaFrame:(NSRect)rect screen:(NSScreen *)screen target:(RecTarget *)target
{
    [self hideBorder];
    RecAreaFrame *areaFrame = [[RecAreaFrame alloc] initWithArea:rect screen:screen];
    NSRect screenFrame = screen.frame;
    __weak RecController *weakSelf = self;
    __weak RecTarget *weakTarget = target;
    areaFrame.onChange = ^(NSRect area) {
        RecController *strongSelf = weakSelf;
        RecTarget *strongTarget = weakTarget;
        if (!strongSelf || !strongTarget || strongSelf->_target != strongTarget)
            return;
        strongTarget.areaPoints = CGRectMake(NSMinX(area) - NSMinX(screenFrame), NSMaxY(screenFrame) - NSMaxY(area),
                                             area.size.width, area.size.height);
        [strongSelf->_panel setTargetSummary:[strongSelf pixelSummaryFor:area.size scale:strongTarget.scale]];
    };
    [areaFrame orderFrontRegardless];
    _border = areaFrame;
}

- (void)hideBorder
{
    [_border orderOut:nil];
    _border = nil;
}

#pragma mark - Record + countdown

- (BOOL)hevc
{
    return ![[_defaults stringForKey:kFormat] isEqualToString:kFormatH264];
}

- (void)record
{
    if (!_panel || _session.state != REC_IDLE)
        return;
    RecMode mode = _panel.mode;
    if (mode != RecModeScreen && !_target)
        return;
    if (mode == RecModeScreen) {
        NSScreen *screen = [self screenUnderMouse];
        RecTarget *target = [[RecTarget alloc] init];
        target.kind = RecTargetDisplay;
        target.displayID = display_id(screen);
        target.scale = screen.backingScaleFactor;
        _target = target;
    }
    _systemThisRun = _panel.systemAudio;
    if (!_panel.microphone) {
        _micThisRun = NO;
        [self beginCountdown];
        return;
    }
    [RecRecorder requestMicrophoneAccess:^(BOOL granted) {
        self->_micThisRun = granted;
        if (!granted && !self->_quitting) {
            // The recording goes on without the microphone; the button leads to the fix.
            NSAlert *alert = [[NSAlert alloc] init];
            alert.messageText = NSLocalizedString(@"alert.rec.mic.denied", nil);
            [alert addButtonWithTitle:NSLocalizedString(@"alert.ok", nil)];
            [alert addButtonWithTitle:NSLocalizedString(@"alert.privacy.open", nil)];
            [NSApp activateIgnoringOtherApps:YES];
            if ([alert runModal] == NSAlertSecondButtonReturn)
                TMTPrivacyOpenPane(TMTPrivacyPaneMicrophone);
        }
        [self beginCountdown];
    }];
}

- (BOOL)isRecording
{
    return _session.state != REC_IDLE;
}

- (void)stopQuickRecording
{
    if (_quickRun && _session.state == REC_RECORDING)
        [self stopRecording];
}

- (void)toggleQuickRecordingOfScreen:(NSScreen *)screen excludingWindows:(NSArray<NSNumber *> *)windowIDs
{
    if (_session.state == REC_RECORDING) {
        if (!_quickRun)
            return;   // a recording started from the Rec panel is not the fullscreen view's to stop
        // Stopped from inside the fullscreen view: keep it in front (no Finder reveal).
        _suppressReveal = YES;
        [self stopRecording];
        return;
    }
    if (_session.state != REC_IDLE || !snap_platform_supported() || ![_defaults boolForKey:kEnabled])
        return;
    if (!snap_permission_granted() && ![self ensurePermission])
        return;
    [self closePanel];
    _previousApp = nil;   // the fullscreen view keeps the focus; nothing to hand back
    _extraExclude = [windowIDs copy];
    RecTarget *target = [[RecTarget alloc] init];
    target.kind = RecTargetDisplay;
    target.displayID = display_id(screen);
    target.scale = screen.backingScaleFactor;
    // Notch screens: leave out the strip beside the camera housing. macOS draws its
    // privacy dots (e.g. purple = system audio in use) there, above every window, so
    // no filter can hide them; the rest is a clean 16:10 frame.
    CGFloat notch = screen.safeAreaInsets.top;
    if (notch > 0) {
        target.kind = RecTargetArea;
        target.areaPoints = CGRectMake(0, notch, screen.frame.size.width, screen.frame.size.height - notch);
    }
    _target = target;
    _quickRun = YES;
    _systemThisRun = YES;   // the point is the music: system audio on, mic off
    _micThisRun = NO;
    // No countdown: the caller's fullscreen window keeps the key focus (its Esc handling).
    if (rec_session_arm_now(&_session, now_ms()) != 0)
        return;
    [self showStatusItem];
    [self startRecorder];
}

- (nullable NSScreen *)screenForTarget:(RecTarget *)target
{
    if (target.kind != RecTargetWindow) {
        for (NSScreen *screen in NSScreen.screens) {
            if (display_id(screen) == target.displayID)
                return screen;
        }
    }
    return [self screenUnderMouse];
}

- (void)beginCountdown
{
    if (!_panel || !_target || _session.state != REC_IDLE)
        return;
    [_panel orderOut:nil];
    [_border orderOut:nil];
    if (rec_session_arm(&_session, now_ms()) != 0)
        return;
    _countdown = [[RecCountdownWindow alloc] initOnScreen:[self screenForTarget:_target]];
    [_countdown showNumber:rec_session_countdown_left(&_session, now_ms())];
    [NSApp activateIgnoringOtherApps:YES];
    [_countdown makeKeyAndOrderFront:nil];
    __weak RecController *weakSelf = self;
    _keyMonitor = [NSEvent addLocalMonitorForEventsMatchingMask:NSEventMaskKeyDown handler:^NSEvent *(NSEvent *event) {
        if (event.keyCode == kVK_Escape) {
            [weakSelf cancelCountdown];
            return nil;
        }
        return event;
    }];
    _countdownTimer = [NSTimer scheduledTimerWithTimeInterval:0.1 repeats:YES block:^(NSTimer *timer) {
        (void)timer;
        [weakSelf countdownTick];
    }];
}

- (void)endCountdownUI
{
    [_countdownTimer invalidate];
    _countdownTimer = nil;
    if (_keyMonitor)
        [NSEvent removeMonitor:_keyMonitor];
    _keyMonitor = nil;
    [_countdown orderOut:nil];
    _countdown = nil;
}

- (void)cancelCountdown
{
    if (rec_session_stop(&_session) != 0)
        return;
    [self endCountdownUI];
    [self closePanel];
    [self restorePreviousApp];
}

- (void)countdownTick
{
    uint64_t now = now_ms();
    [_countdown showNumber:rec_session_countdown_left(&_session, now)];
    if (rec_session_tick(&_session, now) != 1)
        return;
    [self endCountdownUI];
    [self startRecorder];
}

#pragma mark - Recording

- (NSURL *)folderURL
{
    NSString *desktop = NSSearchPathForDirectoriesInDomains(NSDesktopDirectory, NSUserDomainMask, YES).firstObject;
    NSURL *fallback = [NSURL fileURLWithPath:desktop ?: NSHomeDirectory() isDirectory:YES];
    NSString *path = [_defaults stringForKey:kFolder];
    NSURL *url = path.length ? [NSURL fileURLWithPath:path isDirectory:YES] : fallback;
    if ([NSFileManager.defaultManager createDirectoryAtURL:url withIntermediateDirectories:YES attributes:nil error:NULL])
        return url;
    [NSFileManager.defaultManager createDirectoryAtURL:fallback withIntermediateDirectories:YES attributes:nil error:NULL];
    return fallback;
}

- (nullable NSURL *)nextRecordingURL
{
    NSURL *folder = [self folderURL];
    time_t now = time(NULL);
    struct tm local;
    localtime_r(&now, &local);
    const char *prefix = NSLocalizedString(@"rec.file.prefix", nil).UTF8String;
    const char *joiner = NSLocalizedString(@"rec.file.joiner", nil).UTF8String;
    const char *ext = [self hevc] ? "mov" : "mp4";
    char name[512];
    for (unsigned n = 1; n <= kMaxNameAttempts; n++) {
        if (rec_format_filename(&local, prefix, joiner, n, ext, name, sizeof(name)) != 0)
            return nil;
        NSURL *url = [folder URLByAppendingPathComponent:@(name) isDirectory:NO];
        if (![NSFileManager.defaultManager fileExistsAtPath:url.path])
            return url;
    }
    return nil;
}

- (void)startRecorder
{
    NSURL *url = [self nextRecordingURL];
    if (!url) {
        rec_session_stop(&_session);
        rec_session_finished(&_session);
        [self closePanel];
        [self showRecordingError:nil];
        return;
    }
    NSMutableArray<NSNumber *> *exclude = [NSMutableArray array];
    for (NSWindow *window in @[ _panel ?: NSNull.null, _border ?: NSNull.null ]) {
        if ([window isKindOfClass:NSWindow.class] && window.windowNumber > 0)
            [exclude addObject:@(window.windowNumber)];
    }
    if (_extraExclude)
        [exclude addObjectsFromArray:_extraExclude];
    _extraExclude = nil;
    RecRecorder *recorder = [[RecRecorder alloc] initWithTarget:_target
                                                            url:url
                                                           hevc:[self hevc]
                                                    systemAudio:_systemThisRun
                                                     microphone:_micThisRun
                                                 excludeWindows:exclude];
    [self closePanel];
    __weak RecController *weakSelf = self;
    recorder.onFirstFrame = ^{
        RecController *strongSelf = weakSelf;
        if (strongSelf)
            rec_session_started(&strongSelf->_session, now_ms());
    };
    recorder.onFailure = ^(NSString *detail) { [weakSelf stopRecordingWithFailure:detail]; };
    _recorder = recorder;
    _finished = NO;
    [self registerStopHotKey];
    [self showStatusItem];   // no-op when Rec's item is already up
    [self setStatusRecording:YES];
    [self restorePreviousApp];
    [recorder start];
}

- (void)stopRecording
{
    [self stopRecordingWithFailure:nil];
}

- (void)stopRecordingWithFailure:(nullable NSString *)failure
{
    int result = rec_session_stop(&_session);
    if (result == 0) {   // still counting down
        [self endCountdownUI];
        [self closePanel];
        [self restorePreviousApp];
        return;
    }
    if (result != 1)
        return;
    [self unregisterStopHotKey];
    [self removeStatusItem];
    _quickRun = NO;
    BOOL reveal = !_suppressReveal;
    _suppressReveal = NO;
    BOOL failed = failure != nil;
    [_recorder stopWithCompletion:^(NSURL *savedURL, NSString *error) {
        rec_session_finished(&self->_session);
        self->_recorder = nil;
        self->_finished = YES;
        if (savedURL && reveal && !self->_quitting)
            [NSWorkspace.sharedWorkspace activateFileViewerSelectingURLs:@[ savedURL ]];
        if (failed || (!savedURL && error))
            [self showRecordingError:failure.length ? failure : error];
    }];
}

#pragma mark - Status item

/// Rec's own menu bar item, up whenever Rec is enabled so the user can
/// ⌘-drag it where they want (macOS keeps the spot via autosaveName). Two
/// compact lines: "● REC" over the elapsed time; the dot blinks red while
/// recording.
- (void)showStatusItem
{
    if (_statusItem)
        return;
    NSStatusItem *item = [NSStatusBar.systemStatusBar statusItemWithLength:NSVariableStatusItemLength];
    item.autosaveName = @"rec";
    NSMenu *menu = [[NSMenu alloc] init];
    _elapsedItem = [[NSMenuItem alloc] initWithTitle:@"" action:nil keyEquivalent:@""];
    _elapsedItem.enabled = NO;
    [menu addItem:_elapsedItem];
    [menu addItem:NSMenuItem.separatorItem];
    _openItem = [[NSMenuItem alloc] initWithTitle:NSLocalizedString(@"menu.rec.open", nil)
                                           action:@selector(openFromSettings:)
                                    keyEquivalent:@""];
    _openItem.target = self;
    [menu addItem:_openItem];
    _stopItem = [[NSMenuItem alloc] initWithTitle:NSLocalizedString(@"menu.rec.stop", nil)
                                           action:@selector(stopFromMenu:)
                                    keyEquivalent:@"e"];
    _stopItem.keyEquivalentModifierMask = NSEventModifierFlagCommand | NSEventModifierFlagShift;
    _stopItem.target = self;
    [menu addItem:_stopItem];
    item.menu = menu;
    _statusItem = item;
    [self setStatusRecording:_session.state == REC_RECORDING];
}

- (void)setStatusRecording:(BOOL)recording
{
    if (recording != _statusRecording && self.onRecordingChanged)
        self.onRecordingChanged(recording);
    _statusRecording = recording;
    _blinkOn = YES;
    _lastElapsed[0] = '\0';
    _openItem.hidden = recording;
    _stopItem.hidden = !recording;
    _elapsedItem.hidden = !recording;
    [_elapsedTimer invalidate];
    _elapsedTimer = nil;
    if (recording) {
        __weak RecController *weakSelf = self;
        _elapsedTimer = [NSTimer scheduledTimerWithTimeInterval:0.5 repeats:YES block:^(NSTimer *timer) {
            (void)timer;
            [weakSelf tickStatus];
        }];
    }
    [self redrawStatus];
}

- (void)tickStatus
{
    _blinkOn = !_blinkOn;
    [self redrawStatus];
}

- (void)redrawStatus
{
    if (!_statusItem)
        return;
    char text[16];
    uint64_t ms = _statusRecording ? rec_session_elapsed_ms(&_session, now_ms()) : 0;
    if (rec_format_elapsed(ms, text, sizeof(text)) != 0)
        return;
    if (strcmp(text, _lastElapsed) != 0) {
        memcpy(_lastElapsed, text, sizeof(_lastElapsed));
        _elapsedItem.title = [NSString stringWithFormat:NSLocalizedString(@"menu.rec.elapsed", nil), @(text)];
    }
    NSString *time = @(text);
    NSString *label = NSLocalizedString(@"rec.status.label", nil);
    BOOL recording = _statusRecording;
    BOOL dotOn = recording && _blinkOn;
    NSFont *labelFont = [NSFont monospacedDigitSystemFontOfSize:9 weight:NSFontWeightMedium];
    NSFont *timeFont = [NSFont monospacedDigitSystemFontOfSize:9 weight:NSFontWeightBold];
    CGFloat dot = 6, gap = 3;
    CGFloat labelW = ceil([label sizeWithAttributes:@{ NSFontAttributeName: labelFont }].width);
    // Width fixed per format ("00:00" vs "0:00:00") so the item never jitters while counting.
    NSString *widest = time.length > 5 ? @"0:00:00" : @"00:00";
    CGFloat timeW = ceil([widest sizeWithAttributes:@{ NSFontAttributeName: timeFont }].width);
    CGFloat width = MAX(dot + gap + labelW, timeW) + 4;
    CGFloat height = NSStatusBar.systemStatusBar.thickness;
    NSImage *image = [NSImage imageWithSize:NSMakeSize(width, height) flipped:NO drawingHandler:^BOOL(NSRect rect) {
        (void)rect;
        // Drawn at display time, so labelColor follows the menu bar appearance.
        NSColor *ink = NSColor.labelColor;   // white on a dark menu bar
        CGFloat lineH = ceil(timeFont.ascender - timeFont.descender);
        CGFloat top = floor(height / 2);
        CGFloat left = floor((width - (dot + gap + labelW)) / 2);
        CGFloat labelY = top - 1;
        // Dot centred on the capitals of "REC" (drawAtPoint's y is the line bottom, below the baseline).
        CGFloat capMid = labelY - labelFont.descender + labelFont.capHeight / 2;
        NSRect dotRect = NSMakeRect(left, capMid - dot / 2, dot, dot);
        NSColor *dotColor = !recording || dotOn ? NSColor.systemRedColor
                                                : [NSColor.systemRedColor colorWithAlphaComponent:0.25];
        [dotColor setFill];
        [[NSBezierPath bezierPathWithOvalInRect:dotRect] fill];
        [label drawAtPoint:NSMakePoint(left + dot + gap, labelY)
            withAttributes:@{ NSFontAttributeName: labelFont, NSForegroundColorAttributeName: ink }];
        CGFloat timeX = floor((width - [time sizeWithAttributes:@{ NSFontAttributeName: timeFont }].width) / 2);
        [time drawAtPoint:NSMakePoint(timeX, top - lineH)
           withAttributes:@{ NSFontAttributeName: timeFont, NSForegroundColorAttributeName: ink }];
        return YES;
    }];
    _statusItem.button.image = image;
    _statusItem.button.imagePosition = NSImageOnly;
    _statusItem.button.toolTip = recording ? _elapsedItem.title : NSLocalizedString(@"window.section.rec", nil);
}

- (void)removeStatusItem
{
    [_elapsedTimer invalidate];
    _elapsedTimer = nil;
    if (_statusItem)
        [NSStatusBar.systemStatusBar removeStatusItem:_statusItem];
    _statusItem = nil;
    _elapsedItem = nil;
    _openItem = nil;
    _stopItem = nil;
    if (_statusRecording) {
        _statusRecording = NO;
        if (self.onRecordingChanged)
            self.onRecordingChanged(NO);
    }
}

- (void)stopFromMenu:(id)sender
{
    (void)sender;
    // Deferred: the menu is still closing.
    dispatch_async(dispatch_get_main_queue(), ^{ [self stopRecording]; });
}

#pragma mark - Settings section

- (NSString *)sectionTitle
{
    return NSLocalizedString(@"window.section.rec", nil);
}

- (NSImage *)sectionIcon
{
    return [NSImage imageWithSystemSymbolName:@"record.circle" accessibilityDescription:nil];
}

- (BOOL)sectionFillsWidth
{
    return YES;
}

- (NSView *)sectionView
{
    if (_sectionView)
        return _sectionView;
    NSStackView *stack = TMTSectionStack();
    stack.spacing = 16;
    stack.alignment = NSLayoutAttributeWidth;
    _sectionView = stack;
    TMTStackAddFullWidth(stack, TMTThemeSectionHeader(@"record.circle", NSLocalizedString(@"window.section.rec", nil), nil));
    if (!snap_platform_supported()) {
        TMTStackAddFullWidth(stack, TMTThemeCard(@[ TMTThemeNote(NSLocalizedString(@"menu.rec.unsupported", nil)) ]));
        return _sectionView;
    }

    _enableBox = [NSButton checkboxWithTitle:NSLocalizedString(@"menu.rec.enable", nil)
                                      target:self action:@selector(toggleEnabled:)];
    _openButton = [TMTButton primaryButtonWithTitle:NSLocalizedString(@"menu.rec.open", nil)
                                             target:self action:@selector(openFromSettings:)];

    _shortcutPopup = [[NSPopUpButton alloc] initWithFrame:NSZeroRect pullsDown:NO];
    for (NSInteger i = 0; i < kShortcutCount; i++) {
        [_shortcutPopup addItemWithTitle:@(kShortcuts[i].label)];
        _shortcutPopup.lastItem.tag = kShortcutTagBase + i;
    }
    _shortcutPopup.target = self;
    _shortcutPopup.action = @selector(selectShortcut:);

    _hintLabel = TMTThemeNote(NSLocalizedString(@"menu.rec.shortcut.hint", nil));

    _formatPopup = [[NSPopUpButton alloc] initWithFrame:NSZeroRect pullsDown:NO];
    for (NSString *format in @[ kFormatHEVC, kFormatH264 ]) {
        [_formatPopup addItemWithTitle:NSLocalizedString([@"menu.rec.format." stringByAppendingString:format], nil)];
        _formatPopup.lastItem.representedObject = format;
    }
    _formatPopup.target = self;
    _formatPopup.action = @selector(selectFormat:);

    _folderLabel = [NSTextField labelWithString:@""];
    _folderLabel.lineBreakMode = NSLineBreakByTruncatingMiddle;
    _folderLabel.textColor = TMTTheme.textSecondary;
    [_folderLabel.widthAnchor constraintLessThanOrEqualToConstant:300].active = YES;
    _chooseButton = [TMTButton ghostButtonWithTitle:NSLocalizedString(@"menu.rec.folder.choose", nil)
                                             target:self action:@selector(chooseFolder:)];
    NSStackView *folderControls = [NSStackView stackViewWithViews:@[ _folderLabel, _chooseButton ]];
    folderControls.orientation = NSUserInterfaceLayoutOrientationHorizontal;
    folderControls.spacing = 8;

    _systemBox = [NSButton checkboxWithTitle:NSLocalizedString(@"menu.rec.systemAudio", nil)
                                      target:self action:@selector(toggleSystemAudio:)];
    _micBox = [NSButton checkboxWithTitle:NSLocalizedString(@"menu.rec.microphone", nil)
                                   target:self action:@selector(toggleMicrophone:)];

    // Natural width: the card stack would otherwise stretch the button.
    NSStackView *openRow = [NSStackView stackViewWithViews:@[ _openButton ]];
    TMTStackAddFullWidth(stack, TMTThemeCard(@[ _enableBox, openRow ]));
    TMTStackAddFullWidth(stack, TMTThemeCard(@[
        TMTThemeRow(NSLocalizedString(@"menu.rec.shortcut", nil), _shortcutPopup),
        _hintLabel,
        TMTThemeRow(NSLocalizedString(@"menu.rec.format", nil), _formatPopup),
        TMTThemeRow(NSLocalizedString(@"menu.rec.folder", nil), folderControls),
    ]));
    TMTStackAddFullWidth(stack, TMTThemeCard(@[ _systemBox, _micBox ]));

    [self refreshSection];
    return _sectionView;
}

- (void)refreshSection
{
    if (!_enableBox)
        return;   // unsupported OS or section not built yet
    BOOL enabled = [_defaults boolForKey:kEnabled];
    NSInteger index = [self shortcutIndex];
    _enableBox.state = enabled ? NSControlStateValueOn : NSControlStateValueOff;
    _openButton.enabled = enabled;
    _openButton.title = [NSString stringWithFormat:@"%@ (%@)", NSLocalizedString(@"menu.rec.open", nil),
                                                   @(kShortcuts[index].label)];
    _shortcutPopup.enabled = enabled;
    // A shortcut that failed to register shows no selection; disabled shows the saved one.
    if (_openToken != 0 || !enabled)
        [_shortcutPopup selectItemWithTag:kShortcutTagBase + index];
    else
        [_shortcutPopup selectItem:nil];
    _hintLabel.hidden = index != 0;
    [_formatPopup selectItemAtIndex:[self hevc] ? 0 : 1];
    NSString *folder = [_defaults stringForKey:kFolder];
    if (!folder.length)
        folder = NSSearchPathForDirectoriesInDomains(NSDesktopDirectory, NSUserDomainMask, YES).firstObject ?: @"";
    _folderLabel.stringValue = folder.stringByAbbreviatingWithTildeInPath;
    _systemBox.state = [_defaults boolForKey:kSystemAudio] ? NSControlStateValueOn : NSControlStateValueOff;
    _micBox.state = [_defaults boolForKey:kMicrophone] ? NSControlStateValueOn : NSControlStateValueOff;
    for (NSButton *box in @[ _enableBox, _systemBox, _micBox ])
        TMTThemeTint(box);
}

- (void)toggleEnabled:(id)sender
{
    (void)sender;
    BOOL enabled = ![_defaults boolForKey:kEnabled];
    [_defaults setBool:enabled forKey:kEnabled];
    if (enabled)
        [self registerOpenHotKey];
    else
        [self unregisterOpenHotKey];
    [self refreshSection];
}

- (void)openFromSettings:(id)sender
{
    (void)sender;
    [self openPanel];
}

- (void)selectShortcut:(NSPopUpButton *)sender
{
    [_defaults setInteger:sender.selectedTag - kShortcutTagBase forKey:kShortcut];
    if ([_defaults boolForKey:kEnabled])
        [self registerOpenHotKey];
    [self refreshSection];
}

- (void)selectFormat:(NSPopUpButton *)sender
{
    NSString *format = sender.selectedItem.representedObject;
    if (format)
        [_defaults setObject:format forKey:kFormat];
    [self refreshSection];
}

- (void)chooseFolder:(id)sender
{
    (void)sender;
    NSOpenPanel *open = [NSOpenPanel openPanel];
    open.canChooseDirectories = YES;
    open.canChooseFiles = NO;
    open.canCreateDirectories = YES;
    open.allowsMultipleSelection = NO;
    open.directoryURL = [self folderURL];
    if ([open runModal] == NSModalResponseOK && open.URL)
        [_defaults setObject:open.URL.path forKey:kFolder];
    [self refreshSection];
}

- (void)toggleSystemAudio:(id)sender
{
    (void)sender;
    [_defaults setBool:![_defaults boolForKey:kSystemAudio] forKey:kSystemAudio];
    [self refreshSection];
}

- (void)toggleMicrophone:(id)sender
{
    (void)sender;
    [_defaults setBool:![_defaults boolForKey:kMicrophone] forKey:kMicrophone];
    [self refreshSection];
}

@end
