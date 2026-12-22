// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import "SnapController.h"

#import <Carbon/Carbon.h>

#import "AppSettings.h"
#import "HotKeyCenter.h"
#import "SnapMouseTap.h"
#import "SnapOverlayWindow.h"
#import "SnapReceipt.h"
#import "TMTPrivacy.h"
#import "TMTTheme.h"
#import "tmt_product.h"

#include "snap_cli.h"
#include "snap_macos.h"
#include "snap_platform.h"

#include <math.h>

static NSString *const kEnabled = @"snap.enabled";
static NSString *const kShortcuts = @"snap.shortcuts";
static NSString *const kMode = @"snap.mode";
static NSString *const kModeDynamic = @"dynamic";
static NSString *const kModeStatic = @"static";
static NSString *const kOutputSize = @"snap.outputSize";

typedef struct {
    UInt32 areaKey, screenKey, modifiers;
    const char *areaLabel, *screenLabel;
} SnapShortcutPair;

static const SnapShortcutPair kPairs[] = {
    { kVK_ANSI_S, kVK_ANSI_F, cmdKey | shiftKey, "⌘⇧S", "⌘⇧F" },
    { kVK_ANSI_4, kVK_ANSI_3, cmdKey | shiftKey, "⌘⇧4", "⌘⇧3" },
    { kVK_ANSI_S, kVK_ANSI_F, optionKey | cmdKey, "⌥⌘S", "⌥⌘F" },
};
static const NSInteger kPairCount = (NSInteger)(sizeof(kPairs) / sizeof(kPairs[0]));
static const NSInteger kPairTagBase = 300;

/// Carries an ObjC completion through the C capture callback's void *ctx.
@interface SnapCaptureRequest : NSObject
@property (nonatomic, copy) void (^completion)(SnapImage *_Nullable image, int status, NSString *_Nullable detail);
@end

@implementation SnapCaptureRequest
@end

static void capture_done(SnapImage *image, int status, const char *detail, void *ctx)
{
    SnapCaptureRequest *request = (__bridge_transfer SnapCaptureRequest *)ctx;
    request.completion(image, status, detail ? @(detail) : nil);
}

@interface SnapController ()
- (void)liveFrame:(void *)frame source:(SnapRect)source;
@end

/// ctx is the controller, which lives as long as the app.
static void live_frame(void *frame, SnapRect source, void *ctx)
{
    [(__bridge SnapController *)ctx liveFrame:frame source:source];
}

@implementation SnapController {
    NSUserDefaults *_defaults;
    UInt32 _areaToken, _screenToken;
    BOOL _busy;
    NSArray<SnapOverlayWindow *> *_overlays;
    NSArray<NSValue *> *_frozen;          // SnapImage *, one per overlay
    NSRunningApplication *_previousApp;
    __weak NSWindow *_previousKeyWindow;
    SnapMouseTap *_mouseTap;           // dynamic selection driven by an event tap
    SnapOverlayWindow *_tapOverlay;    // overlay the current tap drag started on
    SnapLiveView *_liveView;           // dynamic loupe stream, one display at a time
    SnapOverlayWindow *_liveOverlay;   // overlay whose display _liveView streams
    BOOL _tapFailExplained;            // tap failure explained this launch
    BOOL _pendingTapFailExplain;       // explain it when the selection closes

    // Region detection (Accessibility), one selection at a time.
    SnapWindowInfo *_globalWindows;    // global top-left frames, front to back
    size_t _globalWindowCount;
    CGPoint _displayOrigins[16];       // per overlay: CGDisplayBounds origin
    NSPoint _regionPointer;            // latest pointer, AppKit global
    int _regionWindow;                 // _globalWindows index the region belongs to
    uint64_t _regionGeneration;        // drops answers for an older pointer
    dispatch_queue_t _elementQueue;
    BOOL _regionInFlight;              // one Accessibility query at a time
    BOOL _regionDirty;                 // pointer moved meanwhile: ask again once

    double _lastReceiptURL;            // systemUptime of the last receipt link run, < 0: none
    BOOL _receiptAlertOpen;            // a receipt error alert is on screen

    NSStackView *_sectionView;
    NSButton *_areaButton, *_screenButton, *_enableBox;
    NSPopUpButton *_pairPopup, *_modePopup, *_sizePopup;
}

- (BOOL)liveMode
{
    return ![[_defaults stringForKey:kMode] isEqualToString:kModeStatic];
}

- (instancetype)initWithDefaults:(NSUserDefaults *)defaults
{
    if ((self = [super init])) {
        _defaults = defaults;
        _lastReceiptURL = -1;
        [_defaults registerDefaults:@{ kEnabled: @YES, kShortcuts: @0, kMode: kModeDynamic,
                                      kOutputSize: @(snap_output_key(SNAP_OUTPUT_NATIVE)) }];
    }
    return self;
}

- (void)dealloc
{
    [self unregisterHotKeys];
    [self closeOverlays];
}

#pragma mark - Lifecycle / hotkeys

- (void)start
{
    if (snap_platform_supported() && [_defaults boolForKey:kEnabled])
        [self registerHotKeys];
    [self refreshSection];
}

- (NSInteger)pairIndex
{
    NSInteger value = [_defaults integerForKey:kShortcuts];
    return value >= 0 && value < kPairCount ? value : 0;
}

- (void)unregisterHotKeys
{
    if (_areaToken)
        [HotKeyCenter.shared unregisterToken:_areaToken];
    if (_screenToken)
        [HotKeyCenter.shared unregisterToken:_screenToken];
    _areaToken = _screenToken = 0;
}

- (void)registerHotKeys
{
    [self unregisterHotKeys];
    const SnapShortcutPair *pair = &kPairs[[self pairIndex]];
    __weak SnapController *weakSelf = self;
    _areaToken = [HotKeyCenter.shared registerKeyCode:pair->areaKey carbonModifiers:pair->modifiers
                                              handler:^{ [weakSelf captureArea]; }];
    _screenToken = [HotKeyCenter.shared registerKeyCode:pair->screenKey carbonModifiers:pair->modifiers
                                                handler:^{ [weakSelf captureFullScreen]; }];
    if (_areaToken && _screenToken) {
        // Pressed while our own status menu is open: keep the menu so it is
        // in the capture. Full screen needs no mouse; an area selection needs
        // the event tap, since the open menu otherwise takes the mouse.
        [HotKeyCenter.shared setKeepsMenuOpen:^BOOL { return YES; } forToken:_screenToken];
        [HotKeyCenter.shared setKeepsMenuOpen:^BOOL { return [SnapMouseTap available]; } forToken:_areaToken];
        return;
    }
    // All or nothing: a half-registered pair would be confusing.
    [self unregisterHotKeys];
    NSString *labels = [NSString stringWithFormat:@"%@ / %@", @(pair->areaLabel), @(pair->screenLabel)];   // UTF-8 labels: never %s
    // Asynchronous: this can run during app launch, and a modal alert must not block startup.
    dispatch_async(dispatch_get_main_queue(), ^{
        [self showAlertTitleKey:@"alert.snap.hotkey.title"
                        message:[NSString stringWithFormat:NSLocalizedString(@"alert.snap.hotkey.message", nil), labels]];
    });
}

#pragma mark - Alerts

- (void)showAlertTitleKey:(NSString *)titleKey message:(NSString *)message
{
    NSAlert *alert = [[NSAlert alloc] init];
    alert.messageText = NSLocalizedString(titleKey, nil);
    alert.informativeText = message;
    [alert addButtonWithTitle:NSLocalizedString(@"alert.ok", nil)];
    [NSApp activateIgnoringOtherApps:YES];
    [alert runModal];
}

- (void)showCaptureError:(nullable NSString *)detail
{
    [self showAlertTitleKey:@"alert.snap.error.title"
                    message:detail.length ? detail : NSLocalizedString(@"alert.snap.error.message", nil)];
}

/// One dialog at a time: the very first ask is the system's own prompt; every later blocked
/// capture gets ours (with a button to the pane), so a press never ends in nothing.
- (BOOL)ensurePermission
{
    if (snap_permission_granted())
        return YES;
    if (TMTPrivacyFirstAsk(@"ScreenCapture"))
        return snap_permission_request() != 0;
    NSString *app = TMTAppDisplayName();
    TMTPrivacyAlert(NSLocalizedString(@"alert.snap.permission.title", nil),
                    [NSString stringWithFormat:NSLocalizedString(@"alert.snap.permission.message", nil), app],
                    app, TMTPrivacyPaneScreenCapture);
    return NO;
}

#pragma mark - Capture

/// Busy guard + support + permission. YES means the caller now owns _busy.
- (BOOL)beginCapture
{
    if (_busy || !snap_platform_supported())
        return NO;
    _busy = YES;   // set before any modal so a second hotkey press is ignored
    if (![self ensurePermission]) {
        _busy = NO;
        return NO;
    }
    return YES;
}

- (NSScreen *)screenUnderMouse
{
    NSPoint mouse = NSEvent.mouseLocation;
    for (NSScreen *screen in NSScreen.screens) {
        if (NSMouseInRect(mouse, screen.frame, NO))
            return screen;
    }
    return NSScreen.mainScreen ?: NSScreen.screens.firstObject;
}

- (void)captureScreen:(NSScreen *)screen
           completion:(void (^)(SnapImage *_Nullable image, int status, NSString *_Nullable detail))completion
{
    SnapCaptureRequest *request = [[SnapCaptureRequest alloc] init];
    request.completion = completion;
    uint32_t displayID = [screen.deviceDescription[@"NSScreenNumber"] unsignedIntValue];
    CGFloat scale = screen.backingScaleFactor;
    snap_capture_display(displayID,
                         (uint32_t)llround(screen.frame.size.width * scale),
                         (uint32_t)llround(screen.frame.size.height * scale),
                         capture_done, (__bridge_retained void *)request);
}

- (void)captureFullScreen
{
    if (![self beginCapture])
        return;
    NSScreen *screen = [self screenUnderMouse];
    CGFloat scale = screen.backingScaleFactor;
    [self captureScreen:screen completion:^(SnapImage *image, int status, NSString *detail) {
        (void)status;
        if (image)
            [self deliverImage:image scale:scale];
        else
            [self showCaptureError:detail];
        snap_image_release(image);
        self->_busy = NO;
    }];
}

- (void)captureArea
{
    if (![self beginCapture])
        return;
    NSRunningApplication *front = NSWorkspace.sharedWorkspace.frontmostApplication;
    _previousApp = [front.bundleIdentifier isEqualToString:NSBundle.mainBundle.bundleIdentifier] ? nil : front;

    NSArray<NSScreen *> *screens = NSScreen.screens;
    if (screens.count == 0) {
        // No completion would ever fire: release the busy guard now.
        _busy = NO;
        return;
    }
    // Dynamic needs the tap (Accessibility); without it this capture is frozen, after
    // asking macOS the first time and explaining on every later capture.
    // Going to System Settings cancels the capture: it would freeze that window instead.
    if ([self liveMode] && ![SnapMouseTap available] && [self explainAccessibility]) {
        _previousApp = nil;
        _busy = NO;
        return;
    }
    if ([self liveMode] && [SnapMouseTap available]) {
        // Dynamic: nothing is captured until mouse-up; the screen keeps running
        // and the frontmost app stays active (non-activating overlays).
        _previousApp = nil;
        [self showOverlaysOnScreens:screens images:nil];
        return;
    }
    if ([self liveMode])
        _previousApp = nil;   // forced freeze: nothing is activated, nothing to restore
    NSMutableArray<NSValue *> *images = [NSMutableArray arrayWithCapacity:screens.count];
    for (NSUInteger i = 0; i < screens.count; i++)
        [images addObject:[NSValue valueWithPointer:NULL]];
    __block NSUInteger pending = screens.count;
    __block NSString *failure = nil;
    __block BOOL failed = NO;

    // Freeze first: every display is captured before any overlay appears.
    for (NSUInteger i = 0; i < screens.count; i++) {
        [self captureScreen:screens[i] completion:^(SnapImage *image, int status, NSString *detail) {
            (void)status;
            if (image) {
                images[i] = [NSValue valueWithPointer:image];
            } else {
                failed = YES;
                failure = detail;
            }
            if (--pending > 0)
                return;
            if (failed) {
                for (NSValue *value in images)
                    snap_image_release(value.pointerValue);
                [self showCaptureError:failure];
                self->_busy = NO;
                return;
            }
            [self showOverlaysOnScreens:screens images:images];
        }];
    }
}

/// images == nil: live (dynamic) overlays, captured at mouse-up.
- (void)showOverlaysOnScreens:(NSArray<NSScreen *> *)screens images:(nullable NSArray<NSValue *> *)images
{
    NSMutableArray<SnapOverlayWindow *> *overlays = [NSMutableArray arrayWithCapacity:screens.count];
    __weak SnapController *weakSelf = self;
    for (NSUInteger i = 0; i < screens.count; i++) {
        NSScreen *screen = screens[i];
        CGFloat scale = screen.backingScaleFactor;
        SnapImage *frozen = images ? images[i].pointerValue : NULL;
        SnapOverlaySelect onSelect = frozen
            ? ^(SnapRect rect) { [weakSelf finishArea:frozen rect:rect scale:scale]; }
            : ^(SnapRect rect) { [weakSelf finishLiveArea:screen rect:rect]; };
        SnapOverlayWindow *overlay = [[SnapOverlayWindow alloc]
            initWithScreen:screen
                     image:snap_image_cgimage(frozen)
                  onSelect:onSelect
                  onCancel:^{ [weakSelf cancelArea]; }];
        overlay.onPointer = ^(NSPoint global) { [weakSelf pointerAtGlobal:global]; };
        overlay.onPick = ^(uint32_t windowID) {
            [weakSelf finishPick:windowID screen:screen frozen:frozen];
        };
        [overlays addObject:overlay];
    }
    _overlays = overlays;
    // Before the event-tap branch below returns: both paths need the list.
    [self listWindowsOnScreens:screens];
    _frozen = images;
    _previousKeyWindow = NSApp.keyWindow;   // e.g. the Clip picker: handed focus back afterwards
    // Only an explicit Static mode activates: a freeze forced by an open menu stays
    // non-activating like Dynamic, so focus (and the menu under the overlay) do not jump.
    if (images && ![self liveMode])
        [NSApp activateIgnoringOtherApps:YES];
    if (!images && [self startMouseTap]) {
        // Tap-driven: the overlays only draw; they never take a click or the key
        // focus, so menus of other apps stay open over the live screen.
        for (SnapOverlayWindow *overlay in overlays) {
            overlay.ignoresMouseEvents = YES;
            [overlay orderFrontRegardless];
        }
        [self startLiveLoupeOnScreens:screens];
        return;
    }
    NSScreen *mouseScreen = [self screenUnderMouse];
    for (NSUInteger i = 0; i < overlays.count; i++) {
        if (screens[i] == mouseScreen)
            [overlays[i] makeKeyAndOrderFront:nil];
        else
            [overlays[i] orderFrontRegardless];
    }
    if (!images)
        [self startLiveLoupeOnScreens:screens];
}

/// Ids of the selection overlays, left out of every capture and window list.
- (size_t)overlayWindowIDs:(uint32_t *)ids capacity:(size_t)capacity
{
    size_t count = 0;
    for (SnapOverlayWindow *overlay in _overlays) {
        if (count < capacity && overlay.windowNumber > 0)
            ids[count++] = (uint32_t)overlay.windowNumber;
    }
    return count;
}

/// Window picking: one metadata read per selection (menus opened before the
/// shortcut are still there), converted to each overlay's display once.
- (void)listWindowsOnScreens:(NSArray<NSScreen *> *)screens
{
    enum { kMaxWindows = 256 };
    SnapWindowInfo *global = malloc(kMaxWindows * sizeof(*global));
    SnapWindowInfo *local = malloc(kMaxWindows * sizeof(*local));
    if (!global || !local) {
        free(global);
        free(local);
        return;   // no highlight; area selection still works
    }
    uint32_t overlayIDs[16];
    size_t overlayCount = [self overlayWindowIDs:overlayIDs capacity:16];
    uint32_t pinnedIDs[16];
    size_t pinnedCount = 0;
    for (NSNumber *number in self.pickableWindowIDs ? self.pickableWindowIDs() : @[]) {
        if (pinnedCount < 16 && number.integerValue > 0)
            pinnedIDs[pinnedCount++] = (uint32_t)number.integerValue;
    }
    size_t count = snap_list_windows(global, kMaxWindows, overlayIDs, overlayCount, pinnedIDs, pinnedCount);
    for (NSUInteger i = 0; i < _overlays.count; i++) {
        NSNumber *number = screens[i].deviceDescription[@"NSScreenNumber"];
        if (!number)
            continue;
        // Window bounds and display bounds share the global top-left space.
        CGRect display = CGDisplayBounds(number.unsignedIntValue);
        if (i < 16)
            _displayOrigins[i] = display.origin;
        for (size_t w = 0; w < count; w++) {
            local[w] = global[w];
            local[w].frame.x -= display.origin.x;
            local[w].frame.y -= display.origin.y;
        }
        [_overlays[i] setWindows:local count:count];
    }
    free(local);
    // Kept for region detection until the overlays close.
    free(_globalWindows);
    _globalWindows = global;
    _globalWindowCount = count;
    _regionWindow = -1;
    // The region under the starting pointer, before any move.
    _regionPointer = NSEvent.mouseLocation;
    [self scheduleRegionQuery];
}

/// Region detection follows the pointer right away, one query at a time: a
/// move during a query only marks it dirty, and the answer triggers one more
/// query at the latest pointer. No allocation per move.
- (void)scheduleRegionQuery
{
    if (!_globalWindows)
        return;
    if (_regionInFlight) {
        _regionDirty = YES;
        return;
    }
    [self queryRegion];
}

/// AppKit global (bottom-left) → CoreGraphics / Accessibility global (top-left).
static SnapPoint global_top_left(NSPoint p)
{
    CGFloat primaryHeight = NSScreen.screens.firstObject.frame.size.height;
    return (SnapPoint){ p.x, primaryHeight - p.y };
}

- (void)clearRegions
{
    _regionGeneration++;
    for (SnapOverlayWindow *overlay in _overlays)
        [overlay setRegion:(SnapRect){ 0, 0, 0, 0 } valid:NO];
}

- (void)queryRegion
{
    if (!_globalWindows || !_overlays)
        return;
    SnapPoint point = global_top_left(_regionPointer);
    int hit = snap_window_hit(_globalWindows, _globalWindowCount, point);
    if (hit < 0)
        return;
    SnapWindowInfo window = _globalWindows[hit];
    if (snap_window_in_header(&window, point)) {
        [self clearRegions];   // tab strip / toolbar windows: the whole window
        return;
    }
    uint64_t generation = ++_regionGeneration;
    _elementQueue = _elementQueue ?: dispatch_queue_create("com.tmt.utilities.snap.element", DISPATCH_QUEUE_SERIAL);
    _regionInFlight = YES;
    _regionDirty = NO;
    __weak SnapController *weakSelf = self;
    dispatch_async(_elementQueue, ^{
        SnapRect region = { 0, 0, 0, 0 };
        int found = snap_element_at(window.pid, point, window.frame, (window.flags & SNAP_WINDOW_FLOATING) != 0,
                                    &region);
        dispatch_async(dispatch_get_main_queue(), ^{
            SnapController *strongSelf = weakSelf;
            if (!strongSelf)
                return;
            strongSelf->_regionInFlight = NO;
            if (strongSelf->_regionDirty && strongSelf->_overlays) {
                [strongSelf queryRegion];   // the pointer moved meanwhile: its answer wins
                return;
            }
            if (generation != strongSelf->_regionGeneration || !strongSelf->_overlays)
                return;   // another window, or the selection ended
            NSArray<SnapOverlayWindow *> *overlays = strongSelf->_overlays;
            for (NSUInteger i = 0; i < overlays.count && i < 16; i++) {
                CGPoint o = strongSelf->_displayOrigins[i];
                SnapRect local = { region.x - o.x, region.y - o.y, region.w, region.h };
                [overlays[i] setRegion:local valid:found != 0];
            }
        });
    });
}

/// Click without drag: that window on its own, or the whole display for the
/// bare desktop. Deferred like finishArea: this runs inside the overlay's mouseUp:.
/// Backing scale of the display holding most of that window (its centre), so a
/// window on a 1x display next to a Retina one keeps its own pixel size.
- (CGFloat)scaleForWindowID:(uint32_t)windowID fallback:(CGFloat)fallback
{
    for (size_t i = 0; i < _globalWindowCount; i++) {
        if (_globalWindows[i].id != windowID)
            continue;
        SnapRect f = _globalWindows[i].frame;
        CGPoint centre = CGPointMake(f.x + f.w / 2, f.y + f.h / 2);
        for (NSScreen *each in NSScreen.screens) {
            NSNumber *number = each.deviceDescription[@"NSScreenNumber"];
            if (number && CGRectContainsPoint(CGDisplayBounds(number.unsignedIntValue), centre))
                return each.backingScaleFactor;
        }
    }
    return fallback;
}

- (void)finishPick:(uint32_t)windowID screen:(NSScreen *)screen frozen:(nullable SnapImage *)frozen
{
    CGFloat displayScale = screen.backingScaleFactor;
    // Read now: the window list is freed with the overlays.
    CGFloat scale = windowID ? [self scaleForWindowID:windowID fallback:displayScale] : displayScale;
    // Static desktop pick: the frozen frame is that display; crop it now,
    // while it is still alive.
    SnapImage *whole = (!windowID && frozen)
        ? snap_image_crop(frozen, (SnapPixelRect){ 0, 0, (int32_t)snap_image_width(frozen),
                                                   (int32_t)snap_image_height(frozen) })
        : NULL;
    uint32_t displayID = [screen.deviceDescription[@"NSScreenNumber"] unsignedIntValue];
    NSSize size = screen.frame.size;
    dispatch_async(dispatch_get_main_queue(), ^{
        // Collected before closing, in case the window server still shows them.
        uint32_t overlayIDs[16];
        size_t overlayCount = [self overlayWindowIDs:overlayIDs capacity:16];
        [self closeOverlays];
        [self restorePreviousApp];
        if (whole) {
            [self deliverImage:whole scale:scale];
            snap_image_release(whole);
            self->_busy = NO;
            return;
        }
        SnapCaptureRequest *request = [[SnapCaptureRequest alloc] init];
        request.completion = ^(SnapImage *image, int status, NSString *detail) {
            (void)status;
            if (image)
                [self deliverImage:image scale:scale];
            else
                [self showCaptureError:detail];
            snap_image_release(image);
            self->_busy = NO;
        };
        if (windowID) {
            snap_capture_window(windowID, scale, capture_done, (__bridge_retained void *)request);
        } else {
            SnapRect all = { 0, 0, size.width, size.height };
            snap_capture_display_rect(displayID, all, (uint32_t)llround(size.width * scale),
                                      (uint32_t)llround(size.height * scale), overlayIDs, overlayCount,
                                      capture_done, (__bridge_retained void *)request);
        }
    });
}

/// Dynamic loupe: stream the small region the overlay under the pointer asks
/// for. Only once the overlays are on screen, so the stream can leave them out.
- (void)startLiveLoupeOnScreens:(NSArray<NSScreen *> *)screens
{
    __weak SnapController *weakSelf = self;
    for (NSUInteger i = 0; i < _overlays.count; i++) {
        __weak SnapOverlayWindow *weakOverlay = _overlays[i];
        NSNumber *number = screens[i].deviceDescription[@"NSScreenNumber"];
        if (!number)
            continue;   // never expected; that display simply has no live loupe
        uint32_t displayID = number.unsignedIntValue;
        _overlays[i].onLoupeSource = ^(SnapRect source, SnapPixelRect pixels) {
            [weakSelf loupeOverlay:weakOverlay display:displayID source:source pixels:pixels];
        };
    }
}

- (BOOL)startMouseTap
{
    if (![SnapMouseTap available])
        return NO;
    SnapMouseTap *tap = [[SnapMouseTap alloc] init];
    __weak SnapController *weakSelf = self;
    tap.onMove = ^(NSPoint point) { [weakSelf pointerAtGlobal:point]; };
    tap.onDown = ^(NSPoint point) {
        SnapController *strongSelf = weakSelf;
        if (!strongSelf)
            return;
        strongSelf->_tapOverlay = nil;
        for (SnapOverlayWindow *overlay in strongSelf->_overlays) {
            if (NSPointInRect(point, overlay.screenFrame))
                strongSelf->_tapOverlay = overlay;
        }
        if (!strongSelf->_tapOverlay)   // never expected; keeps the drag usable
            strongSelf->_tapOverlay = strongSelf->_overlays.firstObject;
        [strongSelf->_tapOverlay tapDownAtGlobal:point];
    };
    tap.onDrag = ^(NSPoint point, BOOL square) {
        SnapController *strongSelf = weakSelf;
        if (strongSelf)
            [strongSelf->_tapOverlay tapDragToGlobal:point square:square];
    };
    tap.onUp = ^{
        SnapController *strongSelf = weakSelf;
        if (!strongSelf)
            return;
        // An up without our down (button already held when the hotkey fired)
        // is ignored rather than cancelling the selection.
        SnapOverlayWindow *overlay = strongSelf->_tapOverlay;
        strongSelf->_tapOverlay = nil;
        [overlay tapUp];
    };
    tap.onEscape = ^{ [weakSelf cancelArea]; };
    if (![tap start]) {
        // Granted but the tap still failed: say so once the selection is over.
        _pendingTapFailExplain = !_tapFailExplained;
        return NO;
    }
    _mouseTap = tap;
    [NSCursor.crosshairCursor set];   // before the first move
    return YES;
}

- (void)pointerAtGlobal:(NSPoint)global
{
    for (SnapOverlayWindow *overlay in _overlays)
        [overlay pointerAtGlobal:global];
    _regionPointer = global;
    if (_globalWindows) {
        // A different window under the pointer: its old region no longer applies.
        int hit = snap_window_hit(_globalWindows, _globalWindowCount, global_top_left(global));
        if (hit != _regionWindow) {
            _regionWindow = hit;
            [self clearRegions];
        }
    }
    [self scheduleRegionQuery];
}

- (void)loupeOverlay:(SnapOverlayWindow *)overlay
             display:(uint32_t)displayID
              source:(SnapRect)source
              pixels:(SnapPixelRect)pixels
{
    if (!overlay || !_overlays)
        return;
    // A stream that died (display gone, permission revoked) restarts below.
    if (_liveView && overlay == _liveOverlay && !snap_live_view_failed(_liveView)) {
        snap_live_view_move(_liveView, source);
        return;
    }
    // Pointer moved to another display (or first request): restart there.
    snap_live_view_stop(_liveView);
    uint32_t overlayIDs[16];
    size_t overlayCount = [self overlayWindowIDs:overlayIDs capacity:16];
    _liveOverlay = overlay;
    _liveView = snap_live_view_start(displayID, source, (uint32_t)pixels.w, (uint32_t)pixels.h,
                                     overlayIDs, overlayCount, live_frame, (__bridge void *)self);
}

- (void)liveFrame:(void *)frame source:(SnapRect)source
{
    [_liveOverlay showLiveFrame:frame source:source];
}

- (void)closeOverlays
{
    _regionDirty = NO;
    _regionInFlight = NO;  // the next selection must not wait on this one's answer
    _regionGeneration++;   // late Accessibility answers are dropped
    free(_globalWindows);
    _globalWindows = NULL;
    _globalWindowCount = 0;
    snap_live_view_stop(_liveView);
    _liveView = NULL;
    _liveOverlay = nil;
    [_mouseTap stop];
    _mouseTap = nil;
    _tapOverlay = nil;
    for (SnapOverlayWindow *overlay in _overlays)
        [overlay orderOut:nil];
    if (_overlays)
        [NSCursor.arrowCursor set];   // the overlay's crosshair must not outlive it
    _overlays = nil;
    if (_previousKeyWindow.visible)
        [_previousKeyWindow makeKeyWindow];
    _previousKeyWindow = nil;
    for (NSValue *value in _frozen)
        snap_image_release(value.pointerValue);
    _frozen = nil;
    if (_pendingTapFailExplain) {
        _pendingTapFailExplain = NO;
        _tapFailExplained = YES;
        // After the current event: every selection exit ends here, alerts must not nest in it.
        dispatch_async(dispatch_get_main_queue(), ^{
            NSString *app = TMTAppDisplayName();
            TMTPrivacyExplain(NSLocalizedString(@"alert.snap.tapFailed.title", nil),
                              [NSString stringWithFormat:NSLocalizedString(@"alert.snap.tapFailed.message", nil), app],
                              TMTPrivacyPaneAccessibility);
        });
    }
}

/// Why dynamic selection needs Accessibility: macOS's own prompt the first time, then ours with a
/// button to its pane on every capture that falls back to frozen. YES cancels this capture:
/// the user went to System Settings, or macOS shows its prompt (a full-screen overlay must not
/// cover it).
- (BOOL)explainAccessibility
{
    if (TMTPrivacyFirstAsk(@"Accessibility")) {
        TMTPrivacyRequestAccessibility();
        return YES;
    }
    NSString *app = TMTAppDisplayName();
    return TMTPrivacyAlert([NSString stringWithFormat:NSLocalizedString(@"alert.snap.accessibility.title", nil), app],
                           [NSString stringWithFormat:NSLocalizedString(@"alert.snap.accessibility.message", nil), app],
                           app, TMTPrivacyPaneAccessibility);
}

- (void)restorePreviousApp
{
    [_previousApp activateWithOptions:0];
    _previousApp = nil;
}

- (void)finishArea:(SnapImage *)frozen rect:(SnapRect)rect scale:(CGFloat)scale
{
    // Crop synchronously while the frozen images are still alive (this runs
    // inside the overlay's own mouseUp:), then defer closing/restoring/
    // delivering to the next run-loop turn, same as cancelArea.
    SnapImage *crop = snap_image_crop(frozen, snap_rect_to_pixels(rect, scale));
    dispatch_async(dispatch_get_main_queue(), ^{
        [self closeOverlays];
        [self restorePreviousApp];
        if (crop)
            [self deliverImage:crop scale:scale];
        else
            [self showCaptureError:nil];
        snap_image_release(crop);
        self->_busy = NO;
    });
}

- (void)finishLiveArea:(NSScreen *)screen rect:(SnapRect)rect
{
    CGFloat scale = screen.backingScaleFactor;
    SnapRect bounds = { 0, 0, screen.frame.size.width, screen.frame.size.height };
    SnapRect source;
    SnapPixelRect pixels;
    int valid = snap_capture_rect_for(rect, bounds, scale, &source, &pixels);
    uint32_t displayID = [screen.deviceDescription[@"NSScreenNumber"] unsignedIntValue];
    // Deferred like finishArea: this runs inside the overlay's own mouseUp:.
    dispatch_async(dispatch_get_main_queue(), ^{
        // Only the overlays are excluded (by window id, in case the window
        // server has not dropped them yet); everything else on screen stays.
        uint32_t overlayIDs[16];
        size_t overlayCount = [self overlayWindowIDs:overlayIDs capacity:16];
        [self closeOverlays];
        if (!valid) {
            self->_busy = NO;
            return;
        }
        SnapCaptureRequest *request = [[SnapCaptureRequest alloc] init];
        request.completion = ^(SnapImage *image, int status, NSString *detail) {
            (void)status;
            if (image)
                [self deliverImage:image scale:scale];
            else
                [self showCaptureError:detail];
            snap_image_release(image);
            self->_busy = NO;
        };
        snap_capture_display_rect(displayID, source, (uint32_t)pixels.w, (uint32_t)pixels.h,
                                  overlayIDs, overlayCount, capture_done, (__bridge_retained void *)request);
    });
}

- (void)cancelArea
{
    // Deferred: called from the overlay's own keyDown:/mouseUp:.
    dispatch_async(dispatch_get_main_queue(), ^{
        [self closeOverlays];
        [self restorePreviousApp];
        self->_busy = NO;
    });
}

#pragma mark - Save + copy

- (nullable NSString *)nextScreenshotPath
{
    return SnapNewDesktopPath();
}

#pragma mark - Receipt (URL)

- (BOOL)handleURL:(NSURL *)url
{
    if (snap_url_action(url.absoluteString.UTF8String, TMT_URL_SCHEME) != SNAP_URL_RECEIPT)
        return NO;
    // Any web page may open the link: one run per interval, never a second alert over the first.
    if (_receiptAlertOpen || !snap_url_accept(NSProcessInfo.processInfo.systemUptime, &_lastReceiptURL))
        return YES;
    NSString *error = nil;
    if (SnapReceiptFromClipboard(&error)) {
        [[NSSound soundNamed:@"Grab"] play];   // nil when the system sound is missing: silent
        return YES;
    }
    _receiptAlertOpen = YES;
    [self showAlertTitleKey:@"alert.snap.receipt.title" message:error ?: @""];
    _receiptAlertOpen = NO;
    return YES;
}

- (SnapOutputSize)outputSize
{
    return snap_output_from_key([_defaults stringForKey:kOutputSize].UTF8String);
}

/// image stays owned by the caller.
- (void)deliverImage:(SnapImage *)image scale:(CGFloat)scale
{
    // An invalid plan or a failed resample falls back to the native capture on purpose.
    SnapImage *output = image;
    CGFloat outScale = scale;
    SnapOutputPlan plan;
    if (snap_output_plan(snap_image_width(image), snap_image_height(image), scale, [self outputSize], &plan)) {
        SnapImage *scaled = plan.resample ? snap_image_scale(image, plan.width, plan.height) : NULL;
        if (!plan.resample || scaled) {
            output = scaled ? scaled : image;
            outScale = plan.scale;
        } else {
            NSLog(@"Snap: scaling to %ux%u failed; saving native size", plan.width, plan.height);
        }
    }
    NSString *path = [self nextScreenshotPath];
    BOOL saved = path && snap_image_write_png(output, path.fileSystemRepresentation, outScale) == SNAP_OK;
    BOOL copied = snap_image_copy_to_clipboard(output, outScale, saved ? path.fileSystemRepresentation : NULL) == SNAP_OK;
    if (output != image)
        snap_image_release(output);
    if (saved || copied)
        [[NSSound soundNamed:@"Grab"] play];   // nil when the system sound is missing: silent
    if (!saved && copied)
        [self showAlertTitleKey:@"alert.snap.clipboardOnly.title"
                        message:NSLocalizedString(@"alert.snap.clipboardOnly.message", nil)];
    else if (!saved)
        [self showCaptureError:nil];
}

#pragma mark - Settings section

- (NSString *)sectionTitle
{
    return NSLocalizedString(@"window.section.snap", nil);
}

- (NSImage *)sectionIcon
{
    return [NSImage imageWithSystemSymbolName:@"camera.viewfinder" accessibilityDescription:nil];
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
    TMTStackAddFullWidth(stack, TMTThemeSectionHeader(@"camera.viewfinder", NSLocalizedString(@"window.section.snap", nil), nil));
    if (!snap_platform_supported()) {
        TMTStackAddFullWidth(stack, TMTThemeCard(@[ TMTThemeNote(NSLocalizedString(@"menu.snap.unsupported", nil)) ]));
        return _sectionView;
    }

    _enableBox = [NSButton checkboxWithTitle:NSLocalizedString(@"menu.snap.enable", nil)
                                      target:self action:@selector(toggleEnabled:)];
    // The window stays visible during a capture (it is part of the screenshot);
    // the Snap overlay floats above it.
    _areaButton = [TMTButton primaryButtonWithTitle:NSLocalizedString(@"menu.snap.area", nil)
                                             target:self action:@selector(areaFromSettings:)];
    _screenButton = [TMTButton primaryButtonWithTitle:NSLocalizedString(@"menu.snap.screen", nil)
                                               target:self action:@selector(screenFromSettings:)];

    _pairPopup = [[NSPopUpButton alloc] initWithFrame:NSZeroRect pullsDown:NO];
    for (NSInteger i = 0; i < kPairCount; i++) {
        [_pairPopup addItemWithTitle:[NSString stringWithFormat:@"%@ + %@", @(kPairs[i].areaLabel), @(kPairs[i].screenLabel)]];
        _pairPopup.lastItem.tag = kPairTagBase + i;
    }
    _pairPopup.target = self;
    _pairPopup.action = @selector(selectPair:);

    _modePopup = [[NSPopUpButton alloc] initWithFrame:NSZeroRect pullsDown:NO];
    for (NSString *mode in @[ kModeDynamic, kModeStatic ]) {
        [_modePopup addItemWithTitle:NSLocalizedString([@"menu.snap.mode." stringByAppendingString:mode], nil)];
        _modePopup.lastItem.representedObject = mode;
    }
    _modePopup.target = self;
    _modePopup.action = @selector(selectMode:);

    _sizePopup = [[NSPopUpButton alloc] initWithFrame:NSZeroRect pullsDown:NO];
    for (int size = SNAP_OUTPUT_NATIVE; size <= SNAP_OUTPUT_2X; size++) {
        NSString *key = @(snap_output_key((SnapOutputSize)size));
        [_sizePopup addItemWithTitle:NSLocalizedString([@"menu.snap.size." stringByAppendingString:key], nil)];
        _sizePopup.lastItem.representedObject = key;
    }
    _sizePopup.target = self;
    _sizePopup.action = @selector(selectOutputSize:);

    NSStackView *captures = [NSStackView stackViewWithViews:@[ _areaButton, _screenButton ]];
    captures.spacing = 8;
    TMTStackAddFullWidth(stack, TMTThemeCard(@[ _enableBox, captures ]));
    TMTStackAddFullWidth(stack, TMTThemeCard(@[
        TMTThemeRow(NSLocalizedString(@"menu.snap.shortcuts", nil), _pairPopup),
        TMTThemeRow(NSLocalizedString(@"menu.snap.mode", nil), _modePopup),
        TMTThemeRow(NSLocalizedString(@"menu.snap.size", nil), _sizePopup),
    ]));

    [self refreshSection];
    return _sectionView;
}

- (void)refreshSection
{
    if (!_enableBox)
        return;   // unsupported OS or section not built yet
    BOOL enabled = [_defaults boolForKey:kEnabled];
    const SnapShortcutPair *pair = &kPairs[[self pairIndex]];
    _enableBox.state = enabled ? NSControlStateValueOn : NSControlStateValueOff;
    _areaButton.enabled = enabled;
    _screenButton.enabled = enabled;
    _areaButton.title = [NSString stringWithFormat:@"%@ (%@)", NSLocalizedString(@"menu.snap.area", nil), @(pair->areaLabel)];
    _screenButton.title = [NSString stringWithFormat:@"%@ (%@)", NSLocalizedString(@"menu.snap.screen", nil), @(pair->screenLabel)];
    _pairPopup.enabled = enabled;
    _modePopup.enabled = enabled;
    // A pair that failed to register (taken by another app) shows no selection;
    // while Snap is disabled the saved choice is shown (dimmed).
    if (_areaToken != 0 || !enabled)
        [_pairPopup selectItemWithTag:kPairTagBase + [self pairIndex]];
    else
        [_pairPopup selectItem:nil];
    [_modePopup selectItemAtIndex:[self liveMode] ? 0 : 1];
    _sizePopup.enabled = enabled;
    [_sizePopup selectItemAtIndex:[_sizePopup indexOfItemWithRepresentedObject:@(snap_output_key([self outputSize]))]];
    TMTThemeTint(_enableBox);
}

- (void)selectOutputSize:(NSPopUpButton *)sender
{
    NSString *key = sender.selectedItem.representedObject;
    if (key)
        [_defaults setObject:key forKey:kOutputSize];
    [self refreshSection];
}

- (void)selectMode:(NSPopUpButton *)sender
{
    NSString *mode = sender.selectedItem.representedObject;
    if (mode)
        [_defaults setObject:mode forKey:kMode];
    [self refreshSection];
}

- (void)areaFromSettings:(id)sender
{
    (void)sender;
    [self captureArea];
}

- (void)screenFromSettings:(id)sender
{
    (void)sender;
    [self captureFullScreen];
}

- (void)selectPair:(NSPopUpButton *)sender
{
    [_defaults setInteger:sender.selectedTag - kPairTagBase forKey:kShortcuts];
    if ([_defaults boolForKey:kEnabled])
        [self registerHotKeys];
    [self refreshSection];
}

- (void)toggleEnabled:(id)sender
{
    (void)sender;
    BOOL enabled = ![_defaults boolForKey:kEnabled];
    [_defaults setBool:enabled forKey:kEnabled];
    if (enabled)
        [self registerHotKeys];
    else
        [self unregisterHotKeys];   // frees ⌘⇧S for "Save As…" again
    [self refreshSection];
}

@end
