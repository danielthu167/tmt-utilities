// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import "AppStatusItem.h"

#import <QuartzCore/QuartzCore.h>

#import "AppSettings.h"

#include "tmt_version.h"

static const CGFloat kIconSize = 22;   // full menu bar height (the robot fills it)

/// Popover background: a blue glow plus circuit-board traces (right-angle
/// runs ending in pads) with a few pads pulsing like signals. Seeded, so the
/// pattern is the same every time.
@interface TMTCircuitView : NSView
@end

@implementation TMTCircuitView {
    CAShapeLayer *_traces, *_pads, *_lit;
    CAGradientLayer *_glow, *_fade;
    CALayer *_circuit;
    NSSize _builtFor;
}

- (instancetype)initWithFrame:(NSRect)frame
{
    if ((self = [super initWithFrame:frame])) {
        self.wantsLayer = YES;
        NSColor *cyan = [NSColor colorWithSRGBRed:0.20 green:0.78 blue:0.98 alpha:1];
        _glow = [CAGradientLayer layer];
        _glow.type = kCAGradientLayerRadial;
        _glow.colors = @[ (__bridge id)[cyan colorWithAlphaComponent:0.16].CGColor,
                          (__bridge id)[cyan colorWithAlphaComponent:0].CGColor ];
        _glow.startPoint = CGPointMake(0.5, 0.72);
        _glow.endPoint = CGPointMake(1.1, 1.3);
        _traces = [CAShapeLayer layer];
        _traces.fillColor = nil;
        _traces.strokeColor = [cyan colorWithAlphaComponent:0.30].CGColor;
        _traces.lineWidth = 1.2;
        _traces.lineJoin = kCALineJoinRound;
        _pads = [CAShapeLayer layer];
        _pads.fillColor = [cyan colorWithAlphaComponent:0.45].CGColor;
        _lit = [CAShapeLayer layer];
        _lit.fillColor = cyan.CGColor;
        _lit.shadowColor = cyan.CGColor;
        _lit.shadowOpacity = 1;
        _lit.shadowRadius = 4;
        _lit.shadowOffset = CGSizeZero;
        // Circuit fades out toward the middle, so the text there stays readable.
        _circuit = [CALayer layer];
        _fade = [CAGradientLayer layer];
        _fade.type = kCAGradientLayerRadial;
        _fade.colors = @[ (__bridge id)[NSColor colorWithWhite:0 alpha:0.08].CGColor,
                          (__bridge id)[NSColor colorWithWhite:0 alpha:1].CGColor ];
        _fade.startPoint = CGPointMake(0.5, 0.5);
        _fade.endPoint = CGPointMake(1.05, 1.05);
        _circuit.mask = _fade;
        for (CALayer *layer in @[ _traces, _pads, _lit ])
            [_circuit addSublayer:layer];
        [self.layer addSublayer:_glow];
        [self.layer addSublayer:_circuit];
        CABasicAnimation *pulse = [CABasicAnimation animationWithKeyPath:@"opacity"];
        pulse.fromValue = @1;
        pulse.toValue = @0.1;
        pulse.duration = 0.8;
        pulse.autoreverses = YES;
        pulse.repeatCount = HUGE_VALF;
        [_lit addAnimation:pulse forKey:@"pulse"];
    }
    return self;
}

- (void)layout
{
    [super layout];
    NSSize size = self.bounds.size;
    if (NSEqualSizes(size, _builtFor))
        return;
    _builtFor = size;
    for (CALayer *layer in @[ _glow, _circuit, _fade, _traces, _pads, _lit ])
        layer.frame = self.bounds;

    CGMutablePathRef traces = CGPathCreateMutable(), pads = CGPathCreateMutable(), lit = CGPathCreateMutable();
    uint32_t seed = 0x7A11u;
    const CGFloat grid = 12;
    for (int i = 0; i < 22; i++) {
        seed = seed * 1664525u + 1013904223u;
        CGFloat x = grid * (CGFloat)((seed >> 8) % (uint32_t)MAX(1, size.width / grid));
        seed = seed * 1664525u + 1013904223u;
        CGFloat y = grid * (CGFloat)((seed >> 8) % (uint32_t)MAX(1, size.height / grid));
        CGPathMoveToPoint(traces, NULL, x, y);
        CGPathAddEllipseInRect(pads, NULL, CGRectMake(x - 2.5, y - 2.5, 5, 5));
        for (int step = 0; step < 3; step++) {   // right-angle / 45° runs like PCB traces
            seed = seed * 1664525u + 1013904223u;
            CGFloat len = grid * (CGFloat)(1 + (seed >> 12) % 4);
            int dir = (int)((seed >> 20) % 6);
            CGFloat dx = dir == 0 ? len : dir == 1 ? -len : dir >= 4 ? (dir == 4 ? len : -len) : 0;
            CGFloat dy = dir == 2 ? len : dir == 3 ? -len : dir >= 4 ? len : 0;
            x += dx;
            y += dy;
            CGPathAddLineToPoint(traces, NULL, x, y);
        }
        CGRect end = CGRectMake(x - 2.5, y - 2.5, 5, 5);
        CGPathAddEllipseInRect(i % 3 == 0 ? lit : pads, NULL, end);
    }
    _traces.path = traces;
    _pads.path = pads;
    _lit.path = lit;
    CGPathRelease(traces);
    CGPathRelease(pads);
    CGPathRelease(lit);
}

@end

static CAShapeLayer *shape(CGPathRef path, NSColor *fill, NSColor *_Nullable glow)
{
    CAShapeLayer *layer = [CAShapeLayer layer];
    layer.path = path;
    layer.fillColor = fill.CGColor;
    if (glow) {
        layer.shadowColor = glow.CGColor;
        layer.shadowOpacity = 1;
        layer.shadowRadius = 3;
        layer.shadowOffset = CGSizeZero;
    }
    CGPathRelease(path);
    return layer;
}

static CGPathRef rounded(CGFloat x, CGFloat y, CGFloat w, CGFloat h, CGFloat r)
{
    return CGPathCreateWithRoundedRect(CGRectMake(x, y, w, h), r, r, NULL);
}

static CABasicAnimation *pulse(NSString *keyPath, id from, id to, CFTimeInterval duration)
{
    CABasicAnimation *animation = [CABasicAnimation animationWithKeyPath:keyPath];
    animation.fromValue = from;
    animation.toValue = to;
    animation.duration = duration;
    animation.autoreverses = YES;
    animation.repeatCount = HUGE_VALF;
    animation.timingFunction = [CAMediaTimingFunction functionWithName:kCAMediaTimingFunctionEaseInEaseOut];
    return animation;
}

/// A small hovering AI robot drawn in vector (34 × 40 pt): white head, dark
/// visor with glowing cyan eyes that blink, side lights, an antenna whose tip
/// pulses, and a hover glow underneath.
static NSView *robot_view(void)
{
    NSColor *cyan = [NSColor colorWithSRGBRed:0.20 green:0.85 blue:1.00 alpha:1];
    NSColor *navy = [NSColor colorWithSRGBRed:0.05 green:0.10 blue:0.22 alpha:1];
    // Drawn in a 34 x 40 design grid, shown 1.3x (anchor is the bottom-left).
    NSView *robot = [[NSView alloc] initWithFrame:NSMakeRect(0, 0, 44, 52)];
    robot.wantsLayer = YES;
    CALayer *root = [CALayer layer];
    root.frame = CGRectMake(0, 0, 34, 40);
    root.anchorPoint = CGPointZero;
    root.position = CGPointZero;
    root.transform = CATransform3DMakeScale(1.3, 1.3, 1);
    [robot.layer addSublayer:root];

    CAShapeLayer *hover = shape(CGPathCreateWithEllipseInRect(CGRectMake(8, 0, 18, 5), NULL),
                                [cyan colorWithAlphaComponent:0.45], cyan);
    [hover addAnimation:pulse(@"opacity", @1, @0.3, 0.6) forKey:@"hover"];
    [root addSublayer:hover];

    CGMutablePathRef antenna = CGPathCreateMutable();
    CGPathAddRect(antenna, NULL, CGRectMake(16.2, 32, 1.6, 4));
    [root addSublayer:shape(antenna, [NSColor colorWithWhite:0.85 alpha:1], nil)];
    CAShapeLayer *tip = shape(CGPathCreateWithEllipseInRect(CGRectMake(14.5, 35, 5, 5), NULL), cyan, cyan);
    [tip addAnimation:pulse(@"opacity", @1, @0.25, 0.5) forKey:@"tip"];
    [root addSublayer:tip];

    [root addSublayer:shape(rounded(0.5, 17, 3.5, 8, 1.5), cyan, cyan)];    // side lights
    [root addSublayer:shape(rounded(30, 17, 3.5, 8, 1.5), cyan, cyan)];
    CAShapeLayer *head = shape(rounded(3, 8, 28, 25, 9), NSColor.whiteColor, nil);
    head.strokeColor = [cyan colorWithAlphaComponent:0.8].CGColor;
    head.lineWidth = 1;
    [root addSublayer:head];
    [root addSublayer:shape(rounded(7, 14, 20, 12, 6), navy, nil)];         // visor

    CALayer *eyes = [CALayer layer];
    eyes.frame = CGRectMake(7, 14, 20, 12);
    CAShapeLayer *left = shape(rounded(4, 4, 4.5, 4.5, 2.25), cyan, cyan);
    CAShapeLayer *right = shape(rounded(11.5, 4, 4.5, 4.5, 2.25), cyan, cyan);
    [eyes addSublayer:left];
    [eyes addSublayer:right];
    CAKeyframeAnimation *blink = [CAKeyframeAnimation animationWithKeyPath:@"transform.scale.y"];
    blink.values = @[ @1, @1, @0.1, @1, @1, @0.1, @1 ];
    blink.keyTimes = @[ @0, @0.62, @0.66, @0.70, @0.86, @0.89, @0.92 ];
    blink.duration = 3.4;
    blink.repeatCount = HUGE_VALF;
    [eyes addAnimation:blink forKey:@"blink"];
    [root addSublayer:eyes];
    return robot;
}

/// Transparent layer over the whole popover: a hovering AI robot wanders to
/// random spots anywhere in it, banks into its moves, and dashes away (with a
/// spin) when the pointer gets close. Clicks pass through. Just for fun.
@interface TMTRobotStage : NSView
/// The robot lands on the end of rect (stage coordinates) away from the
/// pointer and taps it like a key until -stopTapping.
- (void)tapOnRect:(NSRect)rect awayFrom:(NSPoint)pointer;
- (void)stopTapping;
@end

@implementation TMTRobotStage {
    NSView *_robot;
    NSUInteger _moveId;   // bumps on every new move; stale completions are ignored
    CFTimeInterval _lastFlee;
    BOOL _tapping;        // busy on the button: no fleeing
    CAShapeLayer *_ripple;
}

static const CGFloat kRobotW = 44, kRobotH = 52, kScare = 40;

- (instancetype)initWithFrame:(NSRect)frame
{
    if ((self = [super initWithFrame:frame])) {
        self.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
        _robot = robot_view();
        [_robot setFrameOrigin:NSMakePoint(frame.size.width - kRobotW - 10, frame.size.height - kRobotH - 10)];
        [self addSubview:_robot];
        [_robot.layer addAnimation:pulse(@"transform.translation.y", @0, @3, 0.45) forKey:@"bob"];

        [self addTrackingArea:[[NSTrackingArea alloc] initWithRect:NSZeroRect
            options:NSTrackingMouseMoved | NSTrackingActiveAlways | NSTrackingInVisibleRect owner:self userInfo:nil]];
    }
    return self;
}

- (void)viewDidMoveToWindow
{
    [super viewDidMoveToWindow];
    if (self.window)
        [self wanderAfter:0.3];
    else
        _moveId++;   // popover closed: stop the loop
}

static CGFloat rnd(CGFloat lo, CGFloat hi)
{
    return lo + (hi - lo) * (CGFloat)arc4random_uniform(10001) / 10000;
}

/// Where the robot is on screen right now (mid-animation included).
- (NSPoint)currentOrigin
{
    CALayer *shown = _robot.layer.presentationLayer ?: _robot.layer;
    return NSPointFromCGPoint(shown.position);   // anchor (0,0): position == origin
}

/// Robot never interferes with clicks: they go to the content below.
- (NSView *)hitTest:(NSPoint)point
{
    (void)point;
    return nil;
}

- (NSPoint)clamp:(NSPoint)p
{
    NSSize size = self.bounds.size;
    return NSMakePoint(MIN(MAX(p.x, 2), size.width - kRobotW - 2), MIN(MAX(p.y, 2), size.height - kRobotH - 2));
}

/// Moves the robot to `to` in `duration`, then runs `done`. Every move picks
/// its effects at random: a straight or curved path, a random bank, and when
/// fleeing one of several escape tricks (spin, flip, wobble, squash, zigzag
/// or a plain dash).
- (void)flyTo:(NSPoint)to duration:(CFTimeInterval)duration flee:(BOOL)flee done:(dispatch_block_t)done
{
    NSUInteger moveId = ++_moveId;
    NSPoint from = [self currentOrigin];
    CALayer *layer = _robot.layer;
    for (NSString *key in @[ @"move", @"turn", @"fx" ])
        [layer removeAnimationForKey:key];
    [CATransaction begin];
    [CATransaction setDisableActions:YES];
    [_robot setFrameOrigin:to];   // model value via the view, so AppKit layout never snaps it back
    [CATransaction commit];

    [CATransaction begin];
    __weak TMTRobotStage *weakSelf = self;
    [CATransaction setCompletionBlock:^{
        TMTRobotStage *strongSelf = weakSelf;
        if (strongSelf && strongSelf->_moveId == moveId && done)
            done();
    }];
    CAMediaTimingFunction *timing = [CAMediaTimingFunction functionWithName:
        flee ? kCAMediaTimingFunctionEaseOut : kCAMediaTimingFunctionEaseInEaseOut];

    int trick = flee ? (int)arc4random_uniform(6) : -1;   // 0 spin 1 flip 2 wobble 3 squash 4 zigzag 5 dash
    CGFloat dx = to.x - from.x, dy = to.y - from.y, length = MAX(hypot(dx, dy), 1);
    BOOL curved = trick == 4 || (!flee && arc4random_uniform(10) < 4);
    CAAnimation *move;
    if (curved) {
        // Bend sideways (perpendicular to the move) by a random amount.
        CGFloat bend = rnd(0.2, 0.6) * length * (arc4random_uniform(2) ? 1 : -1);
        NSPoint mid = NSMakePoint((from.x + to.x) / 2 - dy / length * bend, (from.y + to.y) / 2 + dx / length * bend);
        CGMutablePathRef path = CGPathCreateMutable();
        CGPathMoveToPoint(path, NULL, from.x, from.y);
        if (trick == 4) {   // zigzag: two opposite kinks
            CGPathAddLineToPoint(path, NULL, from.x + dx / 3 - dy / length * bend / 2, from.y + dy / 3 + dx / length * bend / 2);
            CGPathAddLineToPoint(path, NULL, from.x + 2 * dx / 3 + dy / length * bend / 2, from.y + 2 * dy / 3 - dx / length * bend / 2);
            CGPathAddLineToPoint(path, NULL, to.x, to.y);
        } else {
            CGPathAddQuadCurveToPoint(path, NULL, mid.x, mid.y, to.x, to.y);
        }
        CAKeyframeAnimation *keyframes = [CAKeyframeAnimation animationWithKeyPath:@"position"];
        keyframes.path = path;
        keyframes.calculationMode = kCAAnimationPaced;
        CGPathRelease(path);
        move = keyframes;
    } else {
        CABasicAnimation *straight = [CABasicAnimation animationWithKeyPath:@"position"];
        straight.fromValue = [NSValue valueWithPoint:from];
        straight.toValue = [NSValue valueWithPoint:to];
        move = straight;
    }
    move.duration = duration;
    move.timingFunction = timing;
    [layer addAnimation:move forKey:@"move"];

    CGFloat bank = rnd(0.1, 0.35) * (dx > 0 ? -1 : 1);
    CAKeyframeAnimation *turn = [CAKeyframeAnimation animationWithKeyPath:@"transform.rotation.z"];
    CAKeyframeAnimation *fx = nil;
    switch (trick) {
    case 0: {   // spin: 1 or 2 turns, random direction
        CGFloat turns = (arc4random_uniform(2) + 1) * 2 * M_PI * (arc4random_uniform(2) ? 1 : -1);
        turn.values = @[ @0, @(turns) ];
        break;
    }
    case 2:     // wobble: a quick shake
        turn.values = @[ @0, @0.45, @-0.45, @0.35, @-0.3, @0.15, @0 ];
        break;
    default:
        turn.values = @[ @0, @(bank), @(bank), @0 ];
        break;
    }
    if (trick == 1) {   // flip: turn around and back
        fx = [CAKeyframeAnimation animationWithKeyPath:@"transform.scale.x"];
        fx.values = @[ @1, @-1, @-1, @1 ];
    } else if (trick == 3) {   // squash & stretch
        fx = [CAKeyframeAnimation animationWithKeyPath:@"transform.scale"];
        fx.values = @[ @1, @0.7, @1.25, @0.9, @1 ];
    }
    turn.duration = duration;
    [layer addAnimation:turn forKey:@"turn"];
    if (fx) {
        fx.duration = duration;
        [layer addAnimation:fx forKey:@"fx"];
    }
    [CATransaction commit];
}

/// Hover for a random while, then fly to a random spot at a random speed.
- (void)wanderAfter:(CFTimeInterval)delay
{
    NSUInteger moveId = ++_moveId;
    __weak TMTRobotStage *weakSelf = self;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(delay * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
        TMTRobotStage *strongSelf = weakSelf;
        if (!strongSelf || strongSelf->_moveId != moveId || !strongSelf.window)
            return;
        NSPoint from = [strongSelf currentOrigin];
        NSPoint to = [strongSelf clamp:NSMakePoint(rnd(0, NSWidth(strongSelf.bounds) - kRobotW), rnd(0, NSHeight(strongSelf.bounds) - kRobotH))];
        CGFloat distance = hypot(to.x - from.x, to.y - from.y);
        CFTimeInterval duration = MAX(0.5, distance / rnd(60, 140));   // 60–140 pt/s
        [strongSelf flyTo:to duration:duration flee:NO done:^{ [weakSelf wanderAfter:rnd(0.2, 1.6)]; }];
    });
}

- (void)tapOnRect:(NSRect)rect awayFrom:(NSPoint)pointer
{
    _tapping = YES;
    // Perch on the button's top edge, at the end away from the pointer.
    CGFloat x = pointer.x < NSMidX(rect) ? NSMaxX(rect) - kRobotW - 6 : NSMinX(rect) + 6;
    NSPoint perch = [self clamp:NSMakePoint(x, NSMaxY(rect) - 8)];
    __weak TMTRobotStage *weakSelf = self;
    [self flyTo:perch duration:rnd(0.3, 0.45) flee:NO done:^{ [weakSelf startTapping]; }];
}

/// Quick head-down taps with a ripple on the button under the robot.
- (void)startTapping
{
    if (!_tapping)
        return;
    CAKeyframeAnimation *tap = [CAKeyframeAnimation animationWithKeyPath:@"transform.translation.y"];
    tap.values = @[ @0, @-5, @0 ];
    tap.keyTimes = @[ @0, @0.35, @1 ];
    tap.duration = rnd(0.16, 0.24);
    tap.repeatCount = HUGE_VALF;
    [_robot.layer addAnimation:tap forKey:@"tap"];
    [_robot.layer removeAnimationForKey:@"bob"];

    NSColor *cyan = [NSColor colorWithSRGBRed:0.20 green:0.85 blue:1.00 alpha:1];
    NSPoint origin = _robot.frame.origin;
    _ripple = [CAShapeLayer layer];
    _ripple.frame = CGRectMake(origin.x + kRobotW / 2 - 12, origin.y - 2, 24, 12);
    CGPathRef ring = CGPathCreateWithEllipseInRect(CGRectMake(0, 0, 24, 12), NULL);
    _ripple.path = ring;   // the layer keeps its own reference
    CGPathRelease(ring);
    _ripple.fillColor = nil;
    _ripple.strokeColor = cyan.CGColor;
    _ripple.lineWidth = 1.5;
    [self.layer insertSublayer:_ripple below:_robot.layer];
    CABasicAnimation *grow = [CABasicAnimation animationWithKeyPath:@"transform.scale"];
    grow.fromValue = @0.3;
    grow.toValue = @1.6;
    CABasicAnimation *fade = [CABasicAnimation animationWithKeyPath:@"opacity"];
    fade.fromValue = @1;
    fade.toValue = @0;
    CAAnimationGroup *ripple = [CAAnimationGroup animation];
    ripple.animations = @[ grow, fade ];
    ripple.duration = tap.duration * 2;
    ripple.repeatCount = HUGE_VALF;
    [_ripple addAnimation:ripple forKey:@"ripple"];
}

- (void)stopTapping
{
    if (!_tapping)
        return;
    _tapping = NO;
    [_robot.layer removeAnimationForKey:@"tap"];
    [_robot.layer addAnimation:pulse(@"transform.translation.y", @0, @3, 0.45) forKey:@"bob"];
    [_ripple removeFromSuperlayer];
    _ripple = nil;
    [self wanderAfter:rnd(0.2, 0.8)];
}

- (void)mouseMoved:(NSEvent *)event
{
    NSPoint mouse = [self convertPoint:event.locationInWindow fromView:nil];
    NSPoint origin = [self currentOrigin];
    NSPoint center = NSMakePoint(origin.x + kRobotW / 2, origin.y + kRobotH / 2);
    CGFloat dx = center.x - mouse.x, dy = center.y - mouse.y, distance = hypot(dx, dy);
    CFTimeInterval now = CACurrentMediaTime();
    if (_tapping || distance > kScare || now - _lastFlee < 0.25)
        return;
    _lastFlee = now;
    if (distance < 1) {
        dx = rnd(-1, 1);
        dy = rnd(-1, 1);
        distance = MAX(hypot(dx, dy), 0.01);
    }
    CGFloat jump = rnd(60, 130);
    NSPoint to = [self clamp:NSMakePoint(origin.x + dx / distance * jump, origin.y + dy / distance * jump)];
    // Cornered against an edge: escape to the far side instead.
    if (hypot(to.x + kRobotW / 2 - mouse.x, to.y + kRobotH / 2 - mouse.y) < kScare * 1.5)
        to = [self clamp:NSMakePoint(mouse.x < NSMidX(self.bounds) ? NSWidth(self.bounds) - kRobotW : 0, rnd(0, NSHeight(self.bounds) - kRobotH))];
    __weak TMTRobotStage *weakSelf = self;
    [self flyTo:to duration:rnd(0.22, 0.45) flee:YES done:^{ [weakSelf wanderAfter:rnd(0.6, 2.0)]; }];
}

@end

/// Pill button with the logo's blue -> cyan gradient and white bold title. On
/// hover it brightens, lifts slightly with a stronger glow, and shows the
/// pointing-hand cursor.
@interface TMTGradientButton : NSButton
/// Called with YES on mouse enter, NO on exit.
@property (nonatomic, copy, nullable) void (^onHover)(BOOL hover);
- (instancetype)initWithTitle:(NSString *)title target:(id)target action:(SEL)action width:(CGFloat)width;
@end

@implementation TMTGradientButton {
    CAGradientLayer *_gradient;
}

static NSArray *button_colors(BOOL hover)
{
    CGFloat lift = hover ? 0.12 : 0;
    return @[
        (__bridge id)[NSColor colorWithSRGBRed:0.10 + lift green:0.42 + lift blue:0.95 alpha:1].CGColor,
        (__bridge id)[NSColor colorWithSRGBRed:0.20 + lift green:0.78 + lift blue:0.98 alpha:1].CGColor,
    ];
}

- (instancetype)initWithTitle:(NSString *)title target:(id)target action:(SEL)action width:(CGFloat)width
{
    const CGFloat height = 36;
    if ((self = [super initWithFrame:NSMakeRect(0, 0, width, height)])) {
        self.target = target;
        self.action = action;
        self.bordered = NO;
        self.wantsLayer = YES;
        self.keyEquivalent = @"\r";   // Return opens the app
        self.attributedTitle = [[NSAttributedString alloc] initWithString:title attributes:@{
            NSFontAttributeName: [NSFont systemFontOfSize:14 weight:NSFontWeightSemibold],
            NSForegroundColorAttributeName: NSColor.whiteColor,
        }];
        _gradient = [CAGradientLayer layer];
        _gradient.colors = button_colors(NO);
        _gradient.startPoint = CGPointMake(0, 0.5);
        _gradient.endPoint = CGPointMake(1, 0.5);
        _gradient.frame = CGRectMake(0, 0, width, height);
        _gradient.cornerRadius = height / 2;
        [self.layer insertSublayer:_gradient atIndex:0];
        self.layer.shadowColor = [NSColor colorWithSRGBRed:0.10 green:0.55 blue:0.98 alpha:1].CGColor;
        self.layer.shadowOpacity = 0.35;
        self.layer.shadowRadius = 8;
        self.layer.shadowOffset = CGSizeMake(0, -2);
        self.translatesAutoresizingMaskIntoConstraints = NO;
        [self.widthAnchor constraintEqualToConstant:width].active = YES;
        [self.heightAnchor constraintEqualToConstant:height].active = YES;
        [self addTrackingArea:[[NSTrackingArea alloc] initWithRect:NSZeroRect
            options:NSTrackingMouseEnteredAndExited | NSTrackingActiveAlways | NSTrackingInVisibleRect owner:self userInfo:nil]];
    }
    return self;
}

- (void)resetCursorRects
{
    [self addCursorRect:self.bounds cursor:NSCursor.pointingHandCursor];
}

- (void)setHover:(BOOL)hover
{
    [CATransaction begin];
    [CATransaction setAnimationDuration:0.18];
    _gradient.colors = button_colors(hover);
    self.layer.shadowOpacity = hover ? 0.7 : 0.35;
    self.layer.shadowRadius = hover ? 14 : 8;
    self.layer.shadowOffset = hover ? CGSizeMake(0, -4) : CGSizeMake(0, -2);
    [CATransaction commit];
}

- (void)mouseEntered:(NSEvent *)event
{
    (void)event;
    [self setHover:YES];
    [NSCursor.pointingHandCursor set];
    if (self.onHover)
        self.onHover(YES);
}

- (void)mouseExited:(NSEvent *)event
{
    (void)event;
    [self setHover:NO];
    [NSCursor.arrowCursor set];
    if (self.onHover)
        self.onHover(NO);
}

@end

@implementation AppStatusItem {
    NSArray *_sources;   // id<TMTStatusSource> or NSNull per slot
    dispatch_block_t _onClick;
    NSStatusItem *_item;
    NSPopover *_popover;
    NSArray *_dots;
    NSTimer *_pulseTimer;   // runs only while the antenna is lit
    NSUInteger _pulseFrame;
}

/// Antenna pulse: kPulseFrames frames per cycle at kPulseInterval (~1.2 s, 10 fps).
static const NSUInteger kPulseFrames = 12;
static const NSTimeInterval kPulseInterval = 0.1;

- (instancetype)initWithSources:(NSArray *)sources onClick:(dispatch_block_t)onClick
{
    if ((self = [super init])) {
        _sources = [sources copy];
        _onClick = [onClick copy];
        _item = [NSStatusBar.systemStatusBar statusItemWithLength:NSVariableStatusItemLength];
        _item.button.imageScaling = NSImageScaleNone;   // keep the glyph at full menu bar height
        _item.button.target = self;
        _item.button.action = @selector(clicked:);
        __weak AppStatusItem *weakSelf = self;
        for (id source in _sources)
            if ([source conformsToProtocol:@protocol(TMTStatusSource)])
                ((id<TMTStatusSource>)source).statusChanged = ^{ [weakSelf refresh]; };
        [self refresh];
    }
    return self;
}

- (void)dealloc
{
    for (id source in _sources)
        if ([source conformsToProtocol:@protocol(TMTStatusSource)])
            ((id<TMTStatusSource>)source).statusChanged = nil;
    [_pulseTimer invalidate];
    [NSStatusBar.systemStatusBar removeStatusItem:_item];
}

- (void)refresh
{
    // One slot per source, in order (mic → mouth, cam → antenna tip); NSNull keeps
    // a source without a color from shifting the next one into its slot.
    NSMutableArray *dots = [NSMutableArray array];
    NSMutableArray<NSString *> *descriptions = [NSMutableArray array];
    for (id entry in _sources) {
        if (![entry conformsToProtocol:@protocol(TMTStatusSource)]) {
            [dots addObject:NSNull.null];   // module not in this product: keep its slot empty
            continue;
        }
        id<TMTStatusSource> source = entry;
        NSColor *color = [source statusBadgeColor];
        [dots addObject:color ?: (id)NSNull.null];
        NSString *description = [source statusDescription];
        if (description.length)
            [descriptions addObject:description];
    }
    _dots = [dots copy];
    [self updatePulse];
    _item.button.image = [self iconWithDots:_dots];
    _item.button.toolTip = [descriptions componentsJoinedByString:@"\n"];
    _item.button.accessibilityLabel = descriptions.count ? [descriptions componentsJoinedByString:@", "] : TMTAppDisplayName();
    if (_popover.shown)
        [self showPopoverContent];
}

/// A lit antenna (camera in use) radiates a pulsing glow to draw attention;
/// the timer exists only while it is lit.
- (void)updatePulse
{
    BOOL lit = _dots.count > 1 && [_dots[1] isKindOfClass:NSColor.class];
    if (!lit) {
        [_pulseTimer invalidate];
        _pulseTimer = nil;
        _pulseFrame = 0;
        return;
    }
    if (_pulseTimer)
        return;
    __weak AppStatusItem *weakSelf = self;
    _pulseTimer = [NSTimer scheduledTimerWithTimeInterval:kPulseInterval repeats:YES block:^(NSTimer *timer) {
        (void)timer;
        [weakSelf pulseTick];
    }];
    _pulseTimer.tolerance = kPulseInterval / 4;
}

- (void)pulseTick
{
    _pulseFrame = (_pulseFrame + 1) % kPulseFrames;
    _item.button.image = [self iconWithDots:_dots];
}

#pragma mark - Popover

/// SF Pro Rounded (system font, rounded design).
static NSFont *rounded_font(CGFloat size, NSFontWeight weight)
{
    NSFont *font = [NSFont systemFontOfSize:size weight:weight];
    NSFontDescriptor *descriptor = [font.fontDescriptor fontDescriptorWithDesign:NSFontDescriptorSystemDesignRounded];
    return descriptor ? [NSFont fontWithDescriptor:descriptor size:size] : font;
}

/// Centered label with letter spacing (kern).
static NSTextField *tracked_label(NSString *text, NSFont *font, CGFloat kern, NSColor *color)
{
    NSTextField *field = [NSTextField labelWithString:@""];
    field.attributedStringValue = [[NSAttributedString alloc] initWithString:text attributes:@{
        NSFontAttributeName: font, NSKernAttributeName: @(kern), NSForegroundColorAttributeName: color,
    }];
    field.alignment = NSTextAlignmentCenter;
    return field;
}

/// Text filled with the logo's blue -> cyan gradient (gradient layer masked by the text).
static NSView *gradient_label(NSString *text, NSFont *font)
{
    NSDictionary *attributes = @{ NSFontAttributeName: font, NSKernAttributeName: @0.2 };
    NSSize size = [text sizeWithAttributes:attributes];
    size = NSMakeSize(ceil(size.width) + 2, ceil(size.height));
    NSView *view = [[NSView alloc] initWithFrame:NSMakeRect(0, 0, size.width, size.height)];
    view.wantsLayer = YES;
    view.translatesAutoresizingMaskIntoConstraints = NO;
    [view.widthAnchor constraintEqualToConstant:size.width].active = YES;
    [view.heightAnchor constraintEqualToConstant:size.height].active = YES;

    CAGradientLayer *gradient = [CAGradientLayer layer];
    gradient.frame = CGRectMake(0, 0, size.width, size.height);
    gradient.colors = @[
        (__bridge id)[NSColor colorWithSRGBRed:0.12 green:0.45 blue:1.00 alpha:1].CGColor,
        (__bridge id)[NSColor colorWithSRGBRed:0.20 green:0.85 blue:1.00 alpha:1].CGColor,
    ];
    gradient.startPoint = CGPointMake(0, 0.5);
    gradient.endPoint = CGPointMake(1, 0.5);
    CATextLayer *mask = [CATextLayer layer];
    mask.frame = gradient.bounds;
    mask.string = [[NSAttributedString alloc] initWithString:text attributes:attributes];
    mask.alignmentMode = kCAAlignmentCenter;
    mask.contentsScale = NSScreen.mainScreen.backingScaleFactor ?: 2;
    gradient.mask = mask;
    [view.layer addSublayer:gradient];
    view.accessibilityLabel = text;
    return view;
}

static TMTGradientButton *gradient_button(NSString *title, id target, SEL action, CGFloat width)
{
    return [[TMTGradientButton alloc] initWithTitle:title target:target action:action width:width];
}

/// The logo with twinkling sparkles at its top-left.
- (NSView *)logoView
{
    const CGFloat side = 72, width = side + 28, height = side + 10;
    NSView *view = [[NSView alloc] init];
    view.translatesAutoresizingMaskIntoConstraints = NO;
    [view.widthAnchor constraintEqualToConstant:width].active = YES;
    [view.heightAnchor constraintEqualToConstant:height].active = YES;
    NSImageView *logo = [NSImageView imageViewWithImage:NSApp.applicationIconImage];
    logo.imageScaling = NSImageScaleProportionallyUpOrDown;
    logo.frame = NSMakeRect((width - side) / 2, 0, side, side);
    [view addSubview:logo];
    NSImageView *sparkles = [NSImageView imageViewWithImage:
        [[NSImage imageWithSystemSymbolName:@"sparkles" accessibilityDescription:nil]
            imageWithSymbolConfiguration:[NSImageSymbolConfiguration configurationWithPointSize:16 weight:NSFontWeightSemibold]]];
    sparkles.contentTintColor = [NSColor colorWithSRGBRed:0.20 green:0.78 blue:0.98 alpha:1];
    sparkles.frame = NSMakeRect(0, height - 24, 22, 22);
    sparkles.wantsLayer = YES;
    [sparkles.layer addAnimation:pulse(@"opacity", @1, @0.25, 1.2) forKey:@"twinkle"];
    [view addSubview:sparkles];
    return view;
}

/// About-style content, centered: logo, name, version, and a gradient
/// button that opens the main window. The container is sized to fit, so the
/// popover lays it out without overlaps.
- (NSView *)popoverContent
{
    const CGFloat inset = 20, width = 240;
    NSView *logo = [self logoView];

    NSView *name = gradient_label(TMTAppDisplayName(), rounded_font(20, NSFontWeightHeavy));
    NSString *versionText = [NSString stringWithFormat:NSLocalizedString(@"window.about.version", nil), @TMT_APP_VERSION_DISPLAY];
    NSTextField *version = tracked_label(versionText.uppercaseString,
                                         [NSFont monospacedSystemFontOfSize:10 weight:NSFontWeightMedium], 1.6, [NSColor.labelColor colorWithAlphaComponent:0.75]);
    NSString *open = [NSString stringWithFormat:NSLocalizedString(@"status.openApp", nil), TMTAppDisplayName()];
    TMTGradientButton *button = gradient_button(open, self, @selector(openApp:), width);

    NSTextField *tagline = tracked_label(NSLocalizedString(@"status.tagline", nil), rounded_font(12.5, NSFontWeightSemibold), 0.3,
                                         NSColor.labelColor);

    NSStackView *stack = [NSStackView stackViewWithViews:@[ logo, name, version, tagline, button ]];
    stack.orientation = NSUserInterfaceLayoutOrientationVertical;
    stack.alignment = NSLayoutAttributeCenterX;
    stack.spacing = 4;
    [stack setCustomSpacing:10 afterView:logo];
    [stack setCustomSpacing:10 afterView:version];
    [stack setCustomSpacing:18 afterView:tagline];
    stack.translatesAutoresizingMaskIntoConstraints = NO;

    NSView *container = [[TMTCircuitView alloc] initWithFrame:NSZeroRect];
    [container addSubview:stack];
    [NSLayoutConstraint activateConstraints:@[
        [stack.topAnchor constraintEqualToAnchor:container.topAnchor constant:inset],
        [stack.bottomAnchor constraintEqualToAnchor:container.bottomAnchor constant:-inset],
        [stack.leadingAnchor constraintEqualToAnchor:container.leadingAnchor constant:inset],
        [stack.trailingAnchor constraintEqualToAnchor:container.trailingAnchor constant:-inset],
    ]];
    [container setFrameSize:container.fittingSize];
    TMTRobotStage *stage = [[TMTRobotStage alloc] initWithFrame:container.bounds];
    [container addSubview:stage];   // on top, whole popover
    __weak TMTRobotStage *weakStage = stage;
    __weak TMTGradientButton *weakButton = button;
    button.onHover = ^(BOOL hover) {   // the robot comes to "type" on the button
        TMTRobotStage *robotStage = weakStage;
        TMTGradientButton *target = weakButton;
        if (!hover || !robotStage || !target) {
            [robotStage stopTapping];
            return;
        }
        NSPoint pointer = [robotStage convertPoint:robotStage.window.mouseLocationOutsideOfEventStream fromView:nil];
        [robotStage tapOnRect:[robotStage convertRect:target.bounds fromView:target] awayFrom:pointer];
    };
    return container;
}

- (void)showPopoverContent
{
    NSView *content = [self popoverContent];
    _popover.contentViewController.view = content;
    _popover.contentSize = content.frame.size;
}

- (void)clicked:(id)sender
{
    (void)sender;
    if (_popover.shown) {
        [_popover performClose:nil];
        return;
    }
    if (!_popover) {
        _popover = [[NSPopover alloc] init];
        _popover.behavior = NSPopoverBehaviorTransient;   // closes on a click outside, like the Pulse panels
        _popover.contentViewController = [[NSViewController alloc] init];
    }
    [self showPopoverContent];
    [_popover showRelativeToRect:_item.button.bounds ofView:_item.button preferredEdge:NSRectEdgeMinY];
    [_popover.contentViewController.view.window makeKeyWindow];
}

- (void)openApp:(id)sender
{
    (void)sender;
    [_popover performClose:nil];
    if (_onClick)
        _onClick();
}

/// The menu bar icon: the popup's AI robot (head + antenna, in its own
/// colors), drawn in its 34 x 40 design grid cropped to y 8...40. Status
/// lights: the first source colors the robot's mouth, a second one its
/// antenna tip (cyan when there is none).
- (NSImage *)iconWithDots:(NSArray *)dots
{
    NSArray *slots = [dots copy];
    NSUInteger pulseFrame = _pulseFrame;
    NSColor * (^slot)(NSUInteger) = ^NSColor *(NSUInteger i) {
        id value = i < slots.count ? slots[i] : nil;
        return [value isKindOfClass:NSColor.class] ? value : nil;
    };
    const CGFloat scale = kIconSize / 32;
    return [NSImage imageWithSize:NSMakeSize(ceil(34 * scale), kIconSize) flipped:NO drawingHandler:^BOOL(NSRect rect) {
        (void)rect;
        NSColor *cyan = [NSColor colorWithSRGBRed:0.20 green:0.85 blue:1.00 alpha:1];
        NSColor *navy = [NSColor colorWithSRGBRed:0.05 green:0.10 blue:0.22 alpha:1];
        NSAffineTransform *transform = [NSAffineTransform transform];
        [transform scaleBy:scale];
        [transform translateXBy:0 yBy:-8];
        [transform concat];

        NSBezierPath *(^round)(CGFloat, CGFloat, CGFloat, CGFloat, CGFloat) = ^(CGFloat x, CGFloat y, CGFloat w, CGFloat h, CGFloat r) {
            return [NSBezierPath bezierPathWithRoundedRect:NSMakeRect(x, y, w, h) xRadius:r yRadius:r];
        };
        [[NSColor colorWithWhite:0.85 alpha:1] setFill];
        NSRectFill(NSMakeRect(16.2, 32, 1.6, 4));                                    // antenna
        if (slot(1)) {
            // Glow ring expanding from the tip and fading out, one ring per cycle.
            CGFloat t = (CGFloat)pulseFrame / kPulseFrames;
            CGFloat r = 2.5 + 5.5 * t;
            [[slot(1) colorWithAlphaComponent:0.55 * (1 - t)] setFill];
            [[NSBezierPath bezierPathWithOvalInRect:NSMakeRect(17 - r, 37.5 - r, 2 * r, 2 * r)] fill];
        }
        [(slot(1) ?: cyan) setFill];
        [[NSBezierPath bezierPathWithOvalInRect:NSMakeRect(14.5, 35, 5, 5)] fill];   // antenna tip
        [cyan setFill];
        [round(0.5, 17, 3.5, 8, 1.5) fill];                                          // side lights
        [round(30, 17, 3.5, 8, 1.5) fill];

        NSBezierPath *head = round(3, 8.6, 28, 24.4, 9);
        [NSColor.whiteColor setFill];
        [head fill];
        [[NSColor colorWithWhite:0 alpha:0.35] setStroke];   // keeps the white head visible on a light menu bar
        head.lineWidth = 1.2;
        [head stroke];
        [navy setFill];
        [round(7, 15, 20, 11, 5.5) fill];                                            // visor
        [cyan setFill];
        [round(11, 18.3, 4.5, 4.5, 2.25) fill];                                      // eyes
        [round(18.5, 18.3, 4.5, 4.5, 2.25) fill];

        // Mouth = mic light (the logo-face idea): a glowing bar under the visor.
        if (slot(0)) {
            [slot(0) setFill];
            [round(11, 10.4, 12, 3.2, 1.6) fill];
        }
        return YES;
    }];
}

@end
