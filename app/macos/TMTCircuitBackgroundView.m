// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import "TMTCircuitBackgroundView.h"

#import "TMTTheme.h"

#include "circuit_geom.h"

#include <math.h>

enum { kMaxPulses = 8 };
static const CGFloat kTraceAlpha = 0.42;
static const CGFloat kPulseRadius = 5;
static const float kStagger = 9;   // extra length of odd lanes, px
static const NSTimeInterval kFrame = 1.0 / 30.0;
// circuit_geom offsets are drawn for the default window; a bigger window (zoom, full screen)
// scales the whole board up so it keeps covering the same share of the window.
static const float kBaseWidth = 900, kBaseHeight = 500;

typedef struct PulseLane {
    CircuitPoint points[CIRCUIT_MAX_POINTS];
    size_t count;
    float length;
    float speed;   // px per second
    float phase;   // px
    CircuitPoint at;
} PulseLane;

@implementation TMTCircuitBackgroundView {
    const CircuitLayout *_layout;
    NSSize _builtFor;
    NSBezierPath *_traces[8];      // one path per bus (all lanes)
    NSBezierPath *_pads;           // lane start pads, dots
    NSBezierPath *_vias;           // ring ends
    NSBezierPath *_chips;
    PulseLane _pulses[kMaxPulses];
    int _pulseCount;
    NSTimer *_timer;
    NSTimeInterval _start;
    NSGradient *_fade;
    NSGradient *_glow;
    NSColor *_traceColor;   // cached: drawRect runs per pulse frame
    NSColor *_viaColor;
    NSColor *_chipColor;
    CGFloat _scale;         // board scale for the current size (>= 1)
}

- (instancetype)initWithProductId:(NSString *)productId
{
    if ((self = [super initWithFrame:NSZeroRect])) {
        _layout = circuit_layout_for(productId.UTF8String);
        _start = NSDate.timeIntervalSinceReferenceDate;
        _scale = 1;
        _fade = [[NSGradient alloc] initWithColors:@[
            [TMTTheme.background colorWithAlphaComponent:0.8], [TMTTheme.background colorWithAlphaComponent:0] ]];
        _traceColor = [TMTTheme.trace colorWithAlphaComponent:kTraceAlpha];
        _viaColor = [TMTTheme.accent colorWithAlphaComponent:kTraceAlpha];
        _chipColor = [TMTTheme.card colorWithAlphaComponent:0.9];
        _glow = [[NSGradient alloc] initWithColors:@[
            [TMTTheme.accent colorWithAlphaComponent:0.9], [TMTTheme.accent colorWithAlphaComponent:0] ]];
        [NSWorkspace.sharedWorkspace.notificationCenter addObserver:self
                                                           selector:@selector(updateAnimation)
                                                               name:NSWorkspaceAccessibilityDisplayOptionsDidChangeNotification
                                                             object:nil];
    }
    return self;
}

- (void)dealloc
{
    [_timer invalidate];
    [NSNotificationCenter.defaultCenter removeObserver:self];
    [NSWorkspace.sharedWorkspace.notificationCenter removeObserver:self];
}

- (BOOL)isFlipped
{
    return YES;   // circuit_geom uses y-down
}

- (BOOL)isOpaque
{
    return YES;
}

#pragma mark - Geometry (rebuilt only when the size changes)

- (void)rebuildIfNeeded
{
    NSSize size = self.bounds.size;
    if (NSEqualSizes(size, _builtFor))
        return;
    _builtFor = size;
    float scale = fmaxf(1, fminf((float)size.width / kBaseWidth, (float)size.height / kBaseHeight));
    _scale = scale;
    // Routed in board space (the window size divided by the scale), scaled up at the end.
    float w = (float)size.width / scale, h = (float)size.height / scale;
    int mirror = _layout->mirror;
    _pads = [NSBezierPath bezierPath];
    _vias = [NSBezierPath bezierPath];
    _vias.lineWidth = 1.3;
    _chips = [NSBezierPath bezierPath];
    _chips.lineWidth = 1.2;
    _pulseCount = 0;
    size_t buses = MIN(_layout->bus_count, (size_t)(sizeof _traces / sizeof _traces[0]));
    for (size_t b = 0; b < buses; b++) {
        const CircuitBus *bus = &_layout->buses[b];
        NSBezierPath *path = [NSBezierPath bezierPath];
        path.lineWidth = bus->width;
        path.lineJoinStyle = NSLineJoinStyleMiter;
        for (int lane = 0; lane < bus->lanes; lane++) {
            CircuitPoint p[CIRCUIT_MAX_POINTS];
            if (circuit_bus_lane(bus, lane, w, h, mirror, p) != 0)
                continue;
            // Stagger the ends like a real board: odd lanes run a little further, so the vias of
            // neighbouring lanes never touch.
            if (lane % 2 == 1) {
                CircuitPoint a = p[bus->count - 2], *e = &p[bus->count - 1];
                float dx = e->x - a.x, dy = e->y - a.y, len = sqrtf(dx * dx + dy * dy);
                if (len > 0) {
                    e->x += dx / len * kStagger;
                    e->y += dy / len * kStagger;
                }
            }
            [path moveToPoint:NSMakePoint(p[0].x, p[0].y)];
            for (size_t i = 1; i < bus->count; i++)
                [path lineToPoint:NSMakePoint(p[i].x, p[i].y)];
            [_pads appendBezierPathWithRect:NSMakeRect(p[0].x - 1.5, p[0].y - 1.5, 3, 3)];
            CircuitPoint e = p[bus->count - 1];
            if (bus->end == CIRCUIT_END_VIA)
                [_vias appendBezierPathWithOvalInRect:NSMakeRect(e.x - 2.6, e.y - 2.6, 5.2, 5.2)];
            else
                [_pads appendBezierPathWithOvalInRect:NSMakeRect(e.x - 2.2, e.y - 2.2, 4.4, 4.4)];
            // A pulse on the middle lane of each multi-lane bus, plus the outer lane of the widest.
            BOOL pick = bus->lanes > 1 && (lane == bus->lanes / 2 || (bus->lanes >= 6 && lane == 0));
            if (pick && _pulseCount < kMaxPulses) {
                PulseLane *pl = &_pulses[_pulseCount];
                memcpy(pl->points, p, sizeof(CircuitPoint) * bus->count);
                pl->count = bus->count;
                pl->length = circuit_length(p, bus->count);
                pl->speed = 60.0f + 25.0f * (float)(_pulseCount % 3);
                pl->phase = pl->length * 0.37f * (float)_pulseCount;
                pl->at = p[0];
                _pulseCount++;
            }
        }
        _traces[b] = path;
    }
    for (size_t c = 0; c < _layout->chip_count; c++) {
        const CircuitChip *chip = &_layout->chips[c];
        CircuitPoint tl = circuit_resolve(chip->anchor, (CircuitPoint){chip->x, chip->y}, w, h, mirror);
        CGFloat x = mirror ? tl.x - chip->w : tl.x;
        [_chips appendBezierPathWithRoundedRect:NSMakeRect(x, tl.y, chip->w, chip->h) xRadius:3 yRadius:3];
    }

    if (scale == 1)
        return;
    NSAffineTransform *t = [NSAffineTransform transform];
    [t scaleBy:scale];
    NSMutableArray<NSBezierPath *> *paths = [NSMutableArray arrayWithObjects:_pads, _vias, _chips, nil];
    for (size_t b = 0; b < buses; b++)
        [paths addObject:_traces[b]];
    for (NSBezierPath *path in paths) {
        [path transformUsingAffineTransform:t];
        path.lineWidth *= scale;
    }
    for (int i = 0; i < _pulseCount; i++) {
        PulseLane *pl = &_pulses[i];
        for (size_t k = 0; k < pl->count; k++) {
            pl->points[k].x *= scale;
            pl->points[k].y *= scale;
        }
        pl->length *= scale;
        pl->speed *= scale;
        pl->phase *= scale;
        pl->at = pl->points[0];
    }
}

#pragma mark - Drawing

- (void)drawRect:(NSRect)dirtyRect
{
    [self rebuildIfNeeded];
    [TMTTheme.background setFill];
    NSRectFill(dirtyRect);

    [_traceColor setStroke];
    for (size_t b = 0; b < sizeof _traces / sizeof _traces[0]; b++)
        [_traces[b] stroke];
    [_traceColor setFill];
    [_pads fill];
    [TMTTheme.background setFill];
    [_vias fill];
    [_viaColor setStroke];
    [_vias stroke];
    [_chipColor setFill];
    [_chips fill];
    [_traceColor setStroke];
    [_chips stroke];

    // Fade the circuit behind the content so cards and text stay dominant.
    [_fade drawInRect:self.bounds relativeCenterPosition:NSMakePoint(0.1, 0.05)];

    if (_timer) {
        NSGradient *glow = _glow;
        for (int i = 0; i < _pulseCount; i++) {
            NSRect r = NSMakeRect(_pulses[i].at.x - kPulseRadius * _scale, _pulses[i].at.y - kPulseRadius * _scale,
                                  kPulseRadius * _scale * 2, kPulseRadius * _scale * 2);
            if (NSIntersectsRect(r, dirtyRect))
                [glow drawInRect:r relativeCenterPosition:NSZeroPoint];
        }
    }
}

#pragma mark - Animation

- (void)viewDidMoveToWindow
{
    [super viewDidMoveToWindow];
    NSNotificationCenter *center = NSNotificationCenter.defaultCenter;
    [center removeObserver:self];
    if (self.window) {
        for (NSNotificationName name in @[ NSWindowDidBecomeKeyNotification, NSWindowDidResignKeyNotification,
                                          NSWindowDidChangeOcclusionStateNotification ])
            [center addObserver:self selector:@selector(updateAnimation) name:name object:self.window];
    }
    [self updateAnimation];
}

- (void)updateAnimation
{
    NSWindow *window = self.window;
    BOOL run = window && window.isKeyWindow && (window.occlusionState & NSWindowOcclusionStateVisible) &&
               !NSWorkspace.sharedWorkspace.accessibilityDisplayShouldReduceMotion;
    if (run && !_timer) {
        _timer = [NSTimer timerWithTimeInterval:kFrame target:self selector:@selector(tick) userInfo:nil repeats:YES];
        _timer.tolerance = kFrame / 2;
        [NSRunLoop.currentRunLoop addTimer:_timer forMode:NSRunLoopCommonModes];
    } else if (!run && _timer) {
        [_timer invalidate];
        _timer = nil;
        [self invalidatePulses];   // erase the last glows
    }
}

- (void)invalidatePulses
{
    for (int i = 0; i < _pulseCount; i++)
        [self setNeedsDisplayInRect:NSMakeRect(_pulses[i].at.x - kPulseRadius * _scale - 1, _pulses[i].at.y - kPulseRadius * _scale - 1,
                                               kPulseRadius * _scale * 2 + 2, kPulseRadius * _scale * 2 + 2)];
}

- (void)tick
{
    [self rebuildIfNeeded];
    [self invalidatePulses];   // old positions
    float t = (float)(NSDate.timeIntervalSinceReferenceDate - _start);
    for (int i = 0; i < _pulseCount; i++) {
        PulseLane *pl = &_pulses[i];
        if (pl->length <= 0)
            continue;
        pl->at = circuit_point_at(pl->points, pl->count, fmodf(pl->phase + t * pl->speed, pl->length));
    }
    [self invalidatePulses];   // new positions
}

@end
