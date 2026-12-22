// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import "SnapOverlayWindow.h"

#import "SnapLoupeLayer.h"

#include <string.h>

#include "snap_loupe.h"
#include "snap_window.h"

static const unsigned short kEscapeKeyCode = 53;
static const CGFloat kLoupeSide = 120;     // points; ~3x of kLoupeSpan
static const CGFloat kLoupeSpan = 40;      // points of image shown
static const CGFloat kLoupeCaption = 18;   // coordinate strip under the loupe
static const CGFloat kBoxGap = 16;         // pointer -> label/loupe stack
static const CGFloat kStackSpacing = 4;    // size label -> loupe

@interface SnapSelectionView : NSView
@property (nonatomic, copy) SnapOverlaySelect onSelect;
@property (nonatomic, copy) dispatch_block_t onCancel;
@property (nonatomic, copy, nullable) void (^onPointer)(NSPoint local);
@property (nonatomic, copy, nullable) SnapOverlayLoupeSource onLoupeSource;
@property (nonatomic, copy, nullable) SnapOverlayPick onPick;
@property (nonatomic) CGFloat scale;
/// View-local rect where the pointer counts as outside (no loupe, no highlight).
@property (nonatomic) NSRect excludedRect;
@property (nonatomic) BOOL loupeDisabled;
- (void)relayout;
- (void)setWindows:(const SnapWindowInfo *)windows count:(size_t)count;
- (void)setRegion:(SnapRect)region valid:(BOOL)valid;
- (void)beginAt:(SnapPoint)p;
- (void)dragTo:(SnapPoint)end square:(BOOL)square;
- (void)endDrag;
- (void)pointerAt:(SnapPoint)p;
- (void)requestLoupeSource;
- (void)showLiveFrame:(void *)frame source:(SnapRect)source;
@end

@implementation SnapSelectionView {
    NSImage *_image;
    BOOL _live;                       // no frozen image: frames come from a stream
    SnapPoint _start;
    SnapRect _selection;
    BOOL _pressed;                    // button down (click or drag not decided yet)
    BOOL _dragging;                   // moved past SNAP_CLICK_THRESHOLD: area selection
    SnapPoint _down;
    NSPoint _pointer;

    SnapWindowInfo *_windows;         // overlay-local frames, front to back; set once
    size_t _windowCount;
    int _hover;                       // index into _windows, -1 = none
    int _hoverLabelFor;               // _hover the cached label belongs to
    NSString *_hoverLabel;
    SnapRect _region;                 // UI region inside the hovered window (local)
    BOOL _regionValid;
    NSString *_regionLabel;
    BOOL _onRegion;                   // -relayout: the highlight is _region, not the window
    BOOL _onDisplay;                  // -relayout: no window under the pointer, the whole display
    NSDictionary *_labelAttrs;
    NSDictionary *_captionAttrs;
    NSString *_glyphs[12];            // "0"-"9", ",", " " drawn one by one: no per-move strings
    CGFloat _glyphWidth;

    SnapLoupeLayer *_loupe;
    SnapPixelRect _imagePixels;       // frozen image, or the display in pixels (live)
    SnapPixelRect _frameCapture;      // live: region the shown frame came from
    SnapPixelRect _requested;         // live: last region asked of the stream
    SnapLoupe _loupeState;
    BOOL _loupeValid;

    // Layout from -relayout, drawn by -drawRect:.
    NSString *_label;
    NSRect _labelBox;
    NSRect _captionBox;
    char _caption[32];
}

- (instancetype)initWithFrame:(NSRect)frame image:(nullable CGImageRef)image
{
    if ((self = [super initWithFrame:frame])) {
        _labelAttrs = @{
            NSFontAttributeName: [NSFont monospacedDigitSystemFontOfSize:12 weight:NSFontWeightMedium],
            NSForegroundColorAttributeName: NSColor.whiteColor,
        };
        _captionAttrs = @{
            NSFontAttributeName: [NSFont monospacedDigitSystemFontOfSize:11 weight:NSFontWeightMedium],
            NSForegroundColorAttributeName: NSColor.whiteColor,
        };
        static const char kGlyphChars[] = "0123456789, ";
        for (int i = 0; i < 12; i++)
            _glyphs[i] = [[NSString alloc] initWithBytes:&kGlyphChars[i] length:1 encoding:NSASCIIStringEncoding];
        _glyphWidth = [@"0" sizeWithAttributes:_captionAttrs].width;

        _hover = -1;
        _hoverLabelFor = -1;
        self.wantsLayer = YES;
        _loupe = [[SnapLoupeLayer alloc] initWithSide:kLoupeSide];
        _loupe.hidden = YES;
        [self.layer addSublayer:_loupe];
        _live = image == NULL;
        if (image) {
            _image = [[NSImage alloc] initWithCGImage:image size:frame.size];
            _imagePixels = (SnapPixelRect){ 0, 0, (int32_t)CGImageGetWidth(image), (int32_t)CGImageGetHeight(image) };
            [_loupe setImage:(__bridge id)image];
        }
        NSTrackingArea *area = [[NSTrackingArea alloc]
            initWithRect:NSZeroRect
                 options:NSTrackingMouseMoved | NSTrackingActiveAlways | NSTrackingInVisibleRect | NSTrackingCursorUpdate
                   owner:self
                userInfo:nil];
        [self addTrackingArea:area];
    }
    return self;
}

- (void)dealloc
{
    free(_windows);
}

- (void)setWindows:(const SnapWindowInfo *)windows count:(size_t)count
{
    free(_windows);
    _windows = NULL;
    _windowCount = 0;
    if (count > 0 && (_windows = malloc(count * sizeof(*_windows)))) {
        memcpy(_windows, windows, count * sizeof(*_windows));
        _windowCount = count;
    }
    _hoverLabelFor = -1;
    [self relayout];   // the pointer is already known: highlight right away
}

- (void)setRegion:(SnapRect)region valid:(BOOL)valid
{
    _regionValid = valid && region.w > 0 && region.h > 0;
    if (_regionValid) {
        _region = region;
        SnapPixelRect px = snap_rect_to_pixels((SnapRect){ 0, 0, region.w, region.h }, self.scale);
        _regionLabel = [NSString stringWithFormat:@"%d × %d", px.w, px.h];
    }
    [self relayout];
}


- (void)setScale:(CGFloat)scale
{
    _scale = scale;
    if (_live) {
        NSSize size = self.bounds.size;
        _imagePixels = (SnapPixelRect){ 0, 0, (int32_t)lround(size.width * scale), (int32_t)lround(size.height * scale) };
    }
}

- (BOOL)isFlipped { return YES; }   // top-left origin, matches SnapRect
- (BOOL)acceptsFirstResponder { return YES; }
- (BOOL)acceptsFirstMouse:(NSEvent *)event { (void)event; return YES; }

- (void)cursorUpdate:(NSEvent *)event
{
    (void)event;
    [NSCursor.crosshairCursor set];
}

- (SnapPoint)localPoint:(NSEvent *)event
{
    NSPoint p = [self convertPoint:event.locationInWindow fromView:nil];
    return (SnapPoint){ p.x, p.y };
}

- (SnapRect)boundsRect
{
    return (SnapRect){ 0, 0, self.bounds.size.width, self.bounds.size.height };
}

- (void)mouseMoved:(NSEvent *)event
{
    (void)event;
    [NSCursor.crosshairCursor set];
    // From the real pointer, not the event: an always-active tracking area also gets
    // moves over other windows above the overlay (e.g. Rec's panel), whose
    // locationInWindow is not in this window's space.
    NSPoint inWindow = [self.window convertPointFromScreen:NSEvent.mouseLocation];
    NSPoint local = [self convertPoint:inWindow fromView:nil];
    SnapPoint p = { local.x, local.y };
    [self pointerAt:p];
    if (self.onPointer)
        self.onPointer(NSMakePoint(p.x, p.y));   // other displays hide their loupe
}

- (void)mouseDown:(NSEvent *)event
{
    [self beginAt:[self localPoint:event]];
}

- (void)mouseDragged:(NSEvent *)event
{
    [self dragTo:[self localPoint:event] square:(event.modifierFlags & NSEventModifierFlagShift) != 0];
}

- (void)mouseUp:(NSEvent *)event
{
    (void)event;
    [self endDrag];
}

// Point-based core, shared by NSEvent input and the event-tap driven mode.

- (void)pointerAt:(SnapPoint)p
{
    NSPoint point = NSMakePoint(p.x, p.y);
    if (NSEqualPoints(point, _pointer) && !_loupe.hidden)
        return;
    _pointer = point;
    [self relayout];
}

- (void)beginAt:(SnapPoint)p
{
    _start = p;
    _down = p;
    _selection = (SnapRect){ _start.x, _start.y, 0, 0 };
    _pointer = NSMakePoint(p.x, p.y);
    _pressed = YES;
    _dragging = NO;   // only once the pointer travels past the click threshold
    [self relayout];
}

- (void)dragTo:(SnapPoint)end square:(BOOL)square
{
    if (!_pressed)
        return;
    if (!_dragging && snap_is_click(_down, end, SNAP_CLICK_THRESHOLD)) {
        // Still a click: keep the window highlight, but the loupe follows.
        [self pointerAt:end];
        return;
    }
    _dragging = YES;
    // A drag stays on the screen where it started.
    _selection = snap_rect_clamp(snap_rect_from_drag(_start, end, square), [self boundsRect]);
    _pointer = NSMakePoint(end.x, end.y);
    [self relayout];
}

- (void)endDrag
{
    if (!_pressed)
        return;   // an up without our own down (button held when the hotkey fired)
    BOOL dragged = _dragging;
    _pressed = NO;
    _dragging = NO;
    if (!dragged && _onRegion) {
        // The UI region on screen right now (panel, editor…) — also while the
        // next answer is pending, so what is highlighted is what is captured.
        SnapRect area = snap_rect_clamp(_region, [self boundsRect]);
        if (snap_pixel_rect_is_valid(snap_rect_to_pixels(area, self.scale))) {
            self.onSelect(area);
            return;
        }
    }
    if (!dragged && self.onPick) {
        // The window highlighted at the press, or 0 for the bare desktop.
        int hit = snap_window_hit(_windows, _windowCount, _down);
        if (hit >= 0 && (_windows[hit].flags & (SNAP_WINDOW_AREA_ONLY | SNAP_WINDOW_GROUP))) {
            // Not one window of its own (the Dock bar, or an app drawn as
            // several windows): capture the highlighted frame as an area.
            SnapRect area = snap_rect_clamp(_windows[hit].frame, [self boundsRect]);
            if (snap_pixel_rect_is_valid(snap_rect_to_pixels(area, self.scale))) {
                self.onSelect(area);
                return;
            }
        }
        self.onPick(hit >= 0 ? _windows[hit].id : 0);
        return;
    }
    if (snap_pixel_rect_is_valid(snap_rect_to_pixels(_selection, self.scale)))
        self.onSelect(_selection);
    else
        self.onCancel();   // click without drag, or smaller than 1 px
}

- (void)keyDown:(NSEvent *)event
{
    if (event.keyCode == kEscapeKeyCode)
        self.onCancel();
    else
        [super keyDown:event];
}

- (void)requestLoupeSource
{
    _requested = (SnapPixelRect){ 0, 0, 0, 0 };
    [self relayout];
}

- (void)showLiveFrame:(void *)frame source:(SnapRect)source
{
    _frameCapture = snap_rect_to_pixels(source, self.scale);
    [_loupe setImage:(__bridge id)frame];
    [self updateLoupeContents];
}

- (void)updateLoupeContents
{
    if (!_loupeValid)
        return;
    SnapPixelRect outer = _live ? _frameCapture : _imagePixels;
    SnapPixelRect s = _loupeState.sample;
    // Live: until a frame of the new region arrives the sample can fall outside
    // the shown frame; keep the last good view instead of stretched edges.
    if (s.x < outer.x || s.y < outer.y || s.x + s.w > outer.x + outer.w || s.y + s.h > outer.y + outer.h)
        return;
    [_loupe showLoupe:_loupeState unitRect:snap_unit_rect(s, outer)];
}

/// Places the size label and the loupe as one stack next to the pointer
/// (flipping at display edges) and asks for the live region when it moved.
- (void)relayout
{
    BOOL inside = NSPointInRect(_pointer, self.bounds) && !NSPointInRect(_pointer, self.excludedRect);
    _loupeValid = inside && !self.loupeDisabled && snap_loupe_compute((SnapPoint){ _pointer.x, _pointer.y }, self.scale, kLoupeSide,
                                               kLoupeSpan, _imagePixels, &_loupeState);

    _hover = !_dragging && inside
        ? snap_window_hit(_windows, _windowCount, (SnapPoint){ _pointer.x, _pointer.y }) : -1;

    // The last region stays up until the next answer replaces it (the
    // controller clears it when the pointer changes window): falling back to
    // the whole window between two answers made the outer frame flash.
    _onRegion = _hover >= 0 && _regionValid;
    _onDisplay = !_dragging && inside && _hover < 0;

    _label = nil;
    if (_dragging) {
        // Pixel size readout: digits and × only, locale-neutral.
        SnapPixelRect px = snap_rect_to_pixels(_selection, self.scale);
        _label = [NSString stringWithFormat:@"%d × %d", px.w, px.h];
    } else if (_onRegion) {
        _label = _regionLabel;
    } else if (_hover >= 0) {
        // The window's real size (not clamped to this display); built only
        // when the hovered window changes.
        if (_hover != _hoverLabelFor) {
            SnapRect f = _windows[_hover].frame;
            SnapPixelRect px = snap_rect_to_pixels((SnapRect){ 0, 0, f.w, f.h }, self.scale);
            _hoverLabel = [NSString stringWithFormat:@"%d × %d", px.w, px.h];
            _hoverLabelFor = _hover;
        }
        _label = _hoverLabel;
    } else if (_onDisplay) {
        SnapPixelRect px = snap_rect_to_pixels([self boundsRect], self.scale);
        _label = [NSString stringWithFormat:@"%d × %d", px.w, px.h];
    }
    NSSize labelSize = NSZeroSize;
    if (_label) {
        NSSize size = [_label sizeWithAttributes:_labelAttrs];
        labelSize = NSMakeSize(size.width + 10, size.height + 4);
    }

    CGFloat loupeH = _loupeValid ? kLoupeSide + kLoupeCaption : 0;
    CGFloat stackW = fmax(labelSize.width, _loupeValid ? kLoupeSide : 0);
    CGFloat stackH = labelSize.height + loupeH + (_label && _loupeValid ? kStackSpacing : 0);
    SnapRect stack = snap_place_box((SnapPoint){ _pointer.x, _pointer.y }, stackW, stackH, [self boundsRect], kBoxGap);
    _labelBox = NSMakeRect(stack.x, stack.y, labelSize.width, labelSize.height);

    [CATransaction begin];
    [CATransaction setDisableActions:YES];
    _loupe.hidden = !_loupeValid;
    if (_loupeValid) {
        CGFloat top = stack.y + stack.h - loupeH;
        _loupe.position = CGPointMake(stack.x, top);
        _captionBox = NSMakeRect(stack.x, top + kLoupeSide, kLoupeSide, kLoupeCaption);
        if (snap_format_pixel_point(_caption, sizeof _caption, _loupeState.px, _loupeState.py) < 0)
            _caption[0] = '\0';
        [self updateLoupeContents];
    }
    [CATransaction commit];

    if (_live && _loupeValid && self.onLoupeSource) {
        SnapPixelRect cap = snap_loupe_capture_rect(&_loupeState, _imagePixels);
        if (cap.x != _requested.x || cap.y != _requested.y || cap.w != _requested.w || cap.h != _requested.h) {
            _requested = cap;
            SnapRect points = { cap.x / self.scale, cap.y / self.scale, cap.w / self.scale, cap.h / self.scale };
            self.onLoupeSource(points, cap);
        }
    }
    self.needsDisplay = YES;
}

- (void)drawCaption:(const char *)text inRect:(NSRect)strip
{
    CGFloat x = NSMidX(strip) - _glyphWidth * (CGFloat)strlen(text) / 2;
    for (const char *c = text; *c; c++, x += _glyphWidth) {
        int i = *c >= '0' && *c <= '9' ? *c - '0' : (*c == ',' ? 10 : 11);
        [_glyphs[i] drawAtPoint:NSMakePoint(x, strip.origin.y + 3) withAttributes:_captionAttrs];
    }
}

- (void)drawRect:(NSRect)dirtyRect
{
    (void)dirtyRect;
    NSRect sel = NSMakeRect(_selection.x, _selection.y, _selection.w, _selection.h);
    if (_image) {
        [_image drawInRect:self.bounds fromRect:NSZeroRect operation:NSCompositingOperationCopy
                  fraction:1.0 respectFlipped:YES hints:nil];
    } else {
        // Live mode: wipe the previous frame, then keep the hole barely opaque
        // (1/255 or more survives compositing) so clicks never fall through.
        [NSColor.clearColor set];
        NSRectFillUsingOperation(self.bounds, NSCompositingOperationCopy);
        [[NSColor colorWithWhite:0 alpha:0.01] setFill];
        NSRectFillUsingOperation(self.bounds, NSCompositingOperationCopy);
    }

    NSRect hover = NSZeroRect;
    if (!_dragging && _hover >= 0) {
        SnapRect f = _onRegion ? _region : _windows[_hover].frame;
        hover = NSIntersectionRect(NSMakeRect(f.x, f.y, f.w, f.h), self.bounds);
    } else if (!_dragging && _onDisplay) {
        hover = self.bounds;   // desktop or menu bar: a click takes the whole display
    }

    NSBezierPath *dim = [NSBezierPath bezierPathWithRect:self.bounds];
    if (_dragging && sel.size.width > 0 && sel.size.height > 0)
        [dim appendBezierPathWithRect:sel];
    else if (!NSIsEmptyRect(hover))
        [dim appendBezierPathWithRect:hover];
    dim.windingRule = NSWindingRuleEvenOdd;
    [[NSColor colorWithWhite:0 alpha:0.35] setFill];
    [dim fill];

    if (!NSIsEmptyRect(hover)) {
        [NSColor.systemBlueColor setStroke];
        NSBezierPath *border = [NSBezierPath bezierPathWithRect:NSInsetRect(hover, 1, 1)];
        border.lineWidth = 2;
        [border stroke];
    }

    if (_dragging) {
        [[NSColor whiteColor] setStroke];
        NSBezierPath *border = [NSBezierPath bezierPathWithRect:NSInsetRect(sel, -0.5, -0.5)];
        border.lineWidth = 1;
        [border stroke];
    }
    if (_label) {
        [[NSColor colorWithWhite:0 alpha:0.7] setFill];
        [[NSBezierPath bezierPathWithRoundedRect:_labelBox xRadius:4 yRadius:4] fill];
        [_label drawAtPoint:NSMakePoint(_labelBox.origin.x + 5, _labelBox.origin.y + 2) withAttributes:_labelAttrs];
    }
    if (_loupeValid && _caption[0]) {
        CGFloat w = _glyphWidth * (CGFloat)strlen(_caption) + 12;
        NSRect pill = NSMakeRect(NSMidX(_captionBox) - w / 2, _captionBox.origin.y + 2, w, kLoupeCaption - 2);
        [[NSColor colorWithWhite:0 alpha:0.7] setFill];
        [[NSBezierPath bezierPathWithRoundedRect:pill xRadius:4 yRadius:4] fill];
        [self drawCaption:_caption inRect:NSMakeRect(_captionBox.origin.x, pill.origin.y - 1, kLoupeSide, kLoupeCaption)];
    }
}

@end

@implementation SnapOverlayWindow

- (instancetype)initWithScreen:(NSScreen *)screen
                         image:(nullable CGImageRef)image
                      onSelect:(SnapOverlaySelect)onSelect
                      onCancel:(dispatch_block_t)onCancel
{
    // Non-activating: in live mode the app under the selection stays active,
    // so it is captured with its active look (traffic lights, focus rings).
    if ((self = [super initWithContentRect:screen.frame
                                 styleMask:NSWindowStyleMaskBorderless | NSWindowStyleMaskNonactivatingPanel
                                   backing:NSBackingStoreBuffered
                                     defer:NO])) {
        // Full frame, not visibleFrame: covers the menu bar and notch area.
        _screenFrame = screen.frame;
        [self setFrame:screen.frame display:NO];
        self.level = CGShieldingWindowLevel();
        self.hidesOnDeactivate = NO;
        self.becomesKeyOnlyIfNeeded = NO;
        self.opaque = image != NULL;
        self.hasShadow = NO;
        self.backgroundColor = image ? NSColor.blackColor : NSColor.clearColor;
        self.ignoresMouseEvents = NO;
        self.releasedWhenClosed = NO;
        self.acceptsMouseMovedEvents = YES;
        self.collectionBehavior = NSWindowCollectionBehaviorCanJoinAllSpaces |
                                  NSWindowCollectionBehaviorFullScreenAuxiliary |
                                  NSWindowCollectionBehaviorStationary;

        NSRect bounds = NSMakeRect(0, 0, screen.frame.size.width, screen.frame.size.height);
        SnapSelectionView *view = [[SnapSelectionView alloc] initWithFrame:bounds image:image];
        view.scale = screen.backingScaleFactor;
        view.onSelect = onSelect;
        view.onCancel = onCancel;
        __weak SnapOverlayWindow *weakSelf = self;
        view.onPointer = ^(NSPoint local) {
            SnapOverlayWindow *strongSelf = weakSelf;
            if (strongSelf && strongSelf.onPointer)
                strongSelf.onPointer([strongSelf globalPointFromLocal:local]);
        };
        self.contentView = view;
        [self makeFirstResponder:view];
        // Right away, before any move: the loupe starts at the pointer.
        [self pointerAtGlobal:NSEvent.mouseLocation];
    }
    return self;
}

- (void)setOnLoupeSource:(nullable SnapOverlayLoupeSource)onLoupeSource
{
    SnapSelectionView *view = (SnapSelectionView *)self.contentView;
    view.onLoupeSource = onLoupeSource;
    [view requestLoupeSource];   // the pointer is already known: ask now
}

- (nullable SnapOverlayLoupeSource)onLoupeSource
{
    return ((SnapSelectionView *)self.contentView).onLoupeSource;
}

- (void)setShowsLoupe:(BOOL)showsLoupe
{
    SnapSelectionView *view = (SnapSelectionView *)self.contentView;
    view.loupeDisabled = !showsLoupe;
    [view relayout];   // the loupe may already be up at the starting pointer
}

- (BOOL)showsLoupe
{
    return !((SnapSelectionView *)self.contentView).loupeDisabled;
}

- (void)setExcludedGlobalRect:(NSRect)rect
{
    // The selection view is flipped (top-left origin): convert from global bottom-left.
    NSRect frame = self.frame;
    SnapSelectionView *view = (SnapSelectionView *)self.contentView;
    view.excludedRect = NSIsEmptyRect(rect) ? NSZeroRect
        : NSMakeRect(NSMinX(rect) - NSMinX(frame), NSMaxY(frame) - NSMaxY(rect), rect.size.width, rect.size.height);
    // The overlay already placed its loupe at the starting pointer, which may be
    // inside the new rect (the click that opened it was on the panel): re-evaluate now.
    [view relayout];
}

- (void)setRegion:(SnapRect)region valid:(BOOL)valid
{
    [(SnapSelectionView *)self.contentView setRegion:region valid:valid];
}

- (void)setOnPick:(nullable SnapOverlayPick)onPick
{
    ((SnapSelectionView *)self.contentView).onPick = onPick;
}

- (nullable SnapOverlayPick)onPick
{
    return ((SnapSelectionView *)self.contentView).onPick;
}

- (void)setWindows:(const SnapWindowInfo *)windows count:(size_t)count
{
    [(SnapSelectionView *)self.contentView setWindows:windows count:count];
}

/// From the display's frame, not the window's: while another app's menu is
/// open, the window frame can be moved and must not decide where a point lands.
- (SnapPoint)localPointFromGlobal:(NSPoint)global
{
    NSRect f = self.screenFrame;
    return snap_point_from_bottom_left((SnapPoint){ global.x, global.y },
                                       (SnapRect){ f.origin.x, f.origin.y, f.size.width, f.size.height });
}

- (NSPoint)globalPointFromLocal:(NSPoint)local
{
    NSRect f = self.screenFrame;
    return NSMakePoint(f.origin.x + local.x, f.origin.y + f.size.height - local.y);
}

/// Borderless overlays must cover the whole display, menu bar included:
/// never let AppKit push them below the menu bar.
- (NSRect)constrainFrameRect:(NSRect)frameRect toScreen:(nullable NSScreen *)screen
{
    (void)screen;
    return frameRect;
}

- (void)pointerAtGlobal:(NSPoint)global
{
    [(SnapSelectionView *)self.contentView pointerAt:[self localPointFromGlobal:global]];
}

- (void)showLiveFrame:(void *)frame source:(SnapRect)source
{
    [(SnapSelectionView *)self.contentView showLiveFrame:frame source:source];
}

- (void)tapDownAtGlobal:(NSPoint)global
{
    [(SnapSelectionView *)self.contentView beginAt:[self localPointFromGlobal:global]];
}

- (void)tapDragToGlobal:(NSPoint)global square:(BOOL)square
{
    [(SnapSelectionView *)self.contentView dragTo:[self localPointFromGlobal:global] square:square];
}

- (void)tapUp
{
    [(SnapSelectionView *)self.contentView endDrag];
}

- (void)tapCancel
{
    SnapSelectionView *view = (SnapSelectionView *)self.contentView;
    view.onCancel();
}

- (BOOL)canBecomeKeyWindow { return YES; }
- (BOOL)canBecomeMainWindow { return YES; }

@end
