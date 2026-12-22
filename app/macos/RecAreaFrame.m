// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import "RecAreaFrame.h"

static const CGFloat kPad = 6;          // window extends this far outside the area for the handles
static const CGFloat kHandle = 8;       // handle square side
static const CGFloat kGrab = 10;        // hit distance from an edge
static const CGFloat kMinSide = 32;     // smallest area, points

typedef NS_OPTIONS(NSUInteger, RecEdge) {
    RecEdgeNone = 0,
    RecEdgeLeft = 1 << 0,
    RecEdgeRight = 1 << 1,
    RecEdgeBottom = 1 << 2,
    RecEdgeTop = 1 << 3,
    RecEdgeMove = 1 << 4,
};

@interface RecAreaFrameView : NSView
@property (nonatomic, weak) RecAreaFrame *owner;
@end

@interface RecAreaFrame ()
- (void)dragEdges:(RecEdge)edges from:(NSRect)start delta:(NSPoint)delta;
@end

@implementation RecAreaFrameView {
    RecEdge _edges;
    NSPoint _downGlobal;
    NSRect _downArea;
}

- (BOOL)acceptsFirstMouse:(NSEvent *)event
{
    (void)event;
    return YES;
}

/// Area rect in view coordinates.
- (NSRect)areaRect
{
    return NSInsetRect(self.bounds, kPad, kPad);
}

- (RecEdge)edgesAt:(NSPoint)p
{
    NSRect a = [self areaRect];
    RecEdge edges = RecEdgeNone;
    BOOL inX = p.x >= NSMinX(a) - kGrab && p.x <= NSMaxX(a) + kGrab;
    BOOL inY = p.y >= NSMinY(a) - kGrab && p.y <= NSMaxY(a) + kGrab;
    if (!inX || !inY)
        return RecEdgeNone;
    if (fabs(p.x - NSMinX(a)) <= kGrab)
        edges |= RecEdgeLeft;
    else if (fabs(p.x - NSMaxX(a)) <= kGrab)
        edges |= RecEdgeRight;
    if (fabs(p.y - NSMinY(a)) <= kGrab)
        edges |= RecEdgeBottom;
    else if (fabs(p.y - NSMaxY(a)) <= kGrab)
        edges |= RecEdgeTop;
    if (edges == RecEdgeNone && NSPointInRect(p, a))
        edges = RecEdgeMove;
    return edges;
}

- (NSCursor *)cursorFor:(RecEdge)edges
{
    if (edges == RecEdgeMove)
        return NSCursor.openHandCursor;
    BOOL h = (edges & (RecEdgeLeft | RecEdgeRight)) != 0;
    BOOL v = (edges & (RecEdgeTop | RecEdgeBottom)) != 0;
    if (h && !v)
        return NSCursor.resizeLeftRightCursor;
    if (v && !h)
        return NSCursor.resizeUpDownCursor;
    return NSCursor.crosshairCursor;   // corners: no public diagonal cursor
}

- (void)resetCursorRects
{
    NSRect a = [self areaRect];
    CGFloat g = kGrab;
    [self addCursorRect:NSInsetRect(a, g, g) cursor:NSCursor.openHandCursor];
    [self addCursorRect:NSMakeRect(NSMinX(a) - g, NSMinY(a) + g, 2 * g, NSHeight(a) - 2 * g) cursor:NSCursor.resizeLeftRightCursor];
    [self addCursorRect:NSMakeRect(NSMaxX(a) - g, NSMinY(a) + g, 2 * g, NSHeight(a) - 2 * g) cursor:NSCursor.resizeLeftRightCursor];
    [self addCursorRect:NSMakeRect(NSMinX(a) + g, NSMinY(a) - g, NSWidth(a) - 2 * g, 2 * g) cursor:NSCursor.resizeUpDownCursor];
    [self addCursorRect:NSMakeRect(NSMinX(a) + g, NSMaxY(a) - g, NSWidth(a) - 2 * g, 2 * g) cursor:NSCursor.resizeUpDownCursor];
    for (NSValue *v in @[ @(NSMakePoint(NSMinX(a), NSMinY(a))), @(NSMakePoint(NSMaxX(a), NSMinY(a))),
                          @(NSMakePoint(NSMinX(a), NSMaxY(a))), @(NSMakePoint(NSMaxX(a), NSMaxY(a))) ]) {
        NSPoint c = v.pointValue;
        [self addCursorRect:NSMakeRect(c.x - g, c.y - g, 2 * g, 2 * g) cursor:NSCursor.crosshairCursor];
    }
}

- (NSView *)hitTest:(NSPoint)point
{
    NSPoint local = [self convertPoint:point fromView:self.superview];
    return [self edgesAt:local] == RecEdgeNone ? nil : self;
}

- (void)mouseDown:(NSEvent *)event
{
    _edges = [self edgesAt:[self convertPoint:event.locationInWindow fromView:nil]];
    _downGlobal = NSEvent.mouseLocation;
    _downArea = self.owner.area;
    if (_edges == RecEdgeMove)
        [NSCursor.closedHandCursor push];
}

- (void)mouseDragged:(NSEvent *)event
{
    (void)event;
    if (_edges == RecEdgeNone)
        return;
    NSPoint now = NSEvent.mouseLocation;
    [self.owner dragEdges:_edges from:_downArea delta:NSMakePoint(now.x - _downGlobal.x, now.y - _downGlobal.y)];
}

- (void)mouseUp:(NSEvent *)event
{
    (void)event;
    if (_edges == RecEdgeMove)
        [NSCursor pop];
    _edges = RecEdgeNone;
    [self.window invalidateCursorRectsForView:self];
}

- (void)drawRect:(NSRect)dirtyRect
{
    (void)dirtyRect;
    NSRect a = [self areaRect];
    // Nearly clear fill: fully transparent pixels would let clicks fall through to the app below.
    [[NSColor colorWithWhite:0 alpha:0.02] setFill];
    NSRectFillUsingOperation(a, NSCompositingOperationSourceOver);
    NSColor *accent = NSColor.controlAccentColor;
    [accent setStroke];
    NSBezierPath *outline = [NSBezierPath bezierPathWithRect:NSInsetRect(a, -1, -1)];
    outline.lineWidth = 2;
    [outline stroke];
    CGFloat xs[3] = { NSMinX(a), NSMidX(a), NSMaxX(a) };
    CGFloat ys[3] = { NSMinY(a), NSMidY(a), NSMaxY(a) };
    for (int i = 0; i < 3; i++) {
        for (int j = 0; j < 3; j++) {
            if (i == 1 && j == 1)
                continue;
            NSRect handle = NSMakeRect(xs[i] - kHandle / 2, ys[j] - kHandle / 2, kHandle, kHandle);
            [NSColor.whiteColor setFill];
            NSRectFill(handle);
            [accent setStroke];
            NSFrameRect(handle);
        }
    }
}

@end

@implementation RecAreaFrame {
    NSRect _area;
    NSRect _bounds;   // screen frame the area stays inside
}

- (instancetype)initWithArea:(NSRect)rect screen:(NSScreen *)screen
{
    NSRect frame = NSInsetRect(rect, -kPad, -kPad);
    if ((self = [super initWithContentRect:frame
                                 styleMask:NSWindowStyleMaskBorderless
                                   backing:NSBackingStoreBuffered
                                     defer:NO])) {
        _area = rect;
        _bounds = screen.frame;
        self.opaque = NO;
        self.backgroundColor = NSColor.clearColor;
        self.hasShadow = NO;
        self.releasedWhenClosed = NO;
        self.level = NSStatusWindowLevel;
        self.collectionBehavior = NSWindowCollectionBehaviorCanJoinAllSpaces | NSWindowCollectionBehaviorFullScreenAuxiliary;
        self.sharingType = NSWindowSharingNone;   // never in a capture
        RecAreaFrameView *view = [[RecAreaFrameView alloc] initWithFrame:NSMakeRect(0, 0, frame.size.width, frame.size.height)];
        view.owner = self;
        self.contentView = view;
    }
    return self;
}

- (BOOL)canBecomeKeyWindow
{
    return NO;   // Enter/Esc stay with the Rec panel
}

- (NSRect)area
{
    return _area;
}

- (void)dragEdges:(RecEdge)edges from:(NSRect)start delta:(NSPoint)delta
{
    CGFloat minX = NSMinX(start), maxX = NSMaxX(start), minY = NSMinY(start), maxY = NSMaxY(start);
    if (edges == RecEdgeMove) {
        CGFloat dx = MIN(MAX(delta.x, NSMinX(_bounds) - minX), NSMaxX(_bounds) - maxX);
        CGFloat dy = MIN(MAX(delta.y, NSMinY(_bounds) - minY), NSMaxY(_bounds) - maxY);
        minX += dx;
        maxX += dx;
        minY += dy;
        maxY += dy;
    } else {
        if (edges & RecEdgeLeft)
            minX = MIN(MAX(minX + delta.x, NSMinX(_bounds)), maxX - kMinSide);
        if (edges & RecEdgeRight)
            maxX = MAX(MIN(maxX + delta.x, NSMaxX(_bounds)), minX + kMinSide);
        if (edges & RecEdgeBottom)
            minY = MIN(MAX(minY + delta.y, NSMinY(_bounds)), maxY - kMinSide);
        if (edges & RecEdgeTop)
            maxY = MAX(MIN(maxY + delta.y, NSMaxY(_bounds)), minY + kMinSide);
    }
    // Whole points keep the capture rect on pixel boundaries.
    NSRect area = NSMakeRect(round(minX), round(minY), round(maxX - minX), round(maxY - minY));
    if (NSEqualRects(area, _area))
        return;
    _area = area;
    [self setFrame:NSInsetRect(area, -kPad, -kPad) display:YES];
    [self.contentView setNeedsDisplay:YES];
    if (self.onChange)
        self.onChange(area);
}

@end
