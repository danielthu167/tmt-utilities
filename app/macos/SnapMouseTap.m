// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import "SnapMouseTap.h"

#import <ApplicationServices/ApplicationServices.h>

#include <dlfcn.h>

static const int64_t kEscapeKeyCode = 53;

/// The selection never activates the app, and a background app's cursor
/// changes are ignored. The window server's private "SetsCursorInBackground"
/// connection property lifts that; resolved at runtime and skipped when
/// missing (the cursor then simply stays an arrow).
static void allow_background_cursor(void)
{
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        typedef int (*DefaultConnectionFn)(void);
        typedef int (*SetPropertyFn)(int, int, CFStringRef, CFTypeRef);
        DefaultConnectionFn connection = (DefaultConnectionFn)dlsym(RTLD_DEFAULT, "_CGSDefaultConnection");
        SetPropertyFn setProperty = (SetPropertyFn)dlsym(RTLD_DEFAULT, "CGSSetConnectionProperty");
        if (!connection || !setProperty)
            return;
        int cid = connection();
        setProperty(cid, cid, CFSTR("SetsCursorInBackground"), kCFBooleanTrue);
    });
}

@interface SnapMouseTap ()
- (CGEventRef)handleType:(CGEventType)type event:(CGEventRef)event;
@end

static CGEventRef tap_callback(CGEventTapProxy proxy, CGEventType type, CGEventRef event, void *user_data)
{
    (void)proxy;
    return [(__bridge SnapMouseTap *)user_data handleType:type event:event];
}

@implementation SnapMouseTap {
    CFMachPortRef _port;
    CFRunLoopSourceRef _source;
}

+ (BOOL)available
{
    return AXIsProcessTrusted();
}

- (void)dealloc
{
    [self stop];
}

- (BOOL)start
{
    if (_port || ![SnapMouseTap available])
        return _port != NULL;
    CGEventMask mask = CGEventMaskBit(kCGEventLeftMouseDown) | CGEventMaskBit(kCGEventLeftMouseDragged) |
                       CGEventMaskBit(kCGEventLeftMouseUp) | CGEventMaskBit(kCGEventKeyDown) |
                       CGEventMaskBit(kCGEventMouseMoved);
    _port = CGEventTapCreate(kCGSessionEventTap, kCGHeadInsertEventTap, kCGEventTapOptionDefault, mask,
                             tap_callback, (__bridge void *)self);
    if (!_port) {
        NSLog(@"Snap: event tap unavailable, falling back to a frozen selection");
        return NO;
    }
    allow_background_cursor();
    _source = CFMachPortCreateRunLoopSource(NULL, _port, 0);
    CFRunLoopAddSource(CFRunLoopGetMain(), _source, kCFRunLoopCommonModes);
    CGEventTapEnable(_port, true);
    return YES;
}

- (void)stop
{
    if (_port)
        CGEventTapEnable(_port, false);
    if (_source) {
        CFRunLoopRemoveSource(CFRunLoopGetMain(), _source, kCFRunLoopCommonModes);
        CFRelease(_source);
        _source = NULL;
    }
    if (_port) {
        CFMachPortInvalidate(_port);
        CFRelease(_port);
        _port = NULL;
    }
}

/// CG global (top-left of the primary display, y down) → AppKit global (bottom-left, y up).
static NSPoint appkit_point(CGEventRef event)
{
    CGPoint p = CGEventGetLocation(event);
    CGFloat primaryHeight = NSScreen.screens.firstObject.frame.size.height;
    return NSMakePoint(p.x, primaryHeight - p.y);
}

- (CGEventRef)handleType:(CGEventType)type event:(CGEventRef)event
{
    switch (type) {
    case kCGEventTapDisabledByTimeout:
    case kCGEventTapDisabledByUserInput:
        if (_port)
            CGEventTapEnable(_port, true);   // keep swallowing, or clicks would leak through
        return event;
    case kCGEventMouseMoved:
        // Swallowed: the app underneath would otherwise set its own cursor
        // (I-beam, hand…) on every move and flicker against the crosshair. The
        // pointer itself still moves (the window server places it before taps).
        [NSCursor.crosshairCursor set];
        if (self.onMove)
            self.onMove(appkit_point(event));
        return NULL;
    case kCGEventLeftMouseDown:
        [NSCursor.crosshairCursor set];
        if (self.onDown)
            self.onDown(appkit_point(event));
        return NULL;
    case kCGEventLeftMouseDragged:
        [NSCursor.crosshairCursor set];
        if (self.onDrag)
            self.onDrag(appkit_point(event), (CGEventGetFlags(event) & kCGEventFlagMaskShift) != 0);
        return NULL;
    case kCGEventLeftMouseUp:
        if (self.onUp)
            self.onUp();
        return NULL;
    case kCGEventKeyDown:
        if (CGEventGetIntegerValueField(event, kCGKeyboardEventKeycode) == kEscapeKeyCode) {
            if (self.onEscape)
                self.onEscape();
            return NULL;
        }
        return event;
    default:
        return event;
    }
}

@end
