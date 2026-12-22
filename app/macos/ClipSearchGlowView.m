// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import "ClipSearchGlowView.h"

#import "ClipCardView.h"

#import <QuartzCore/QuartzCore.h>

const CGFloat ClipSearchGlowOutset = 6.0;

static const CGFloat kRingWidth = 1.2;
static const CGFloat kHaloWidth = 4.5;
static const float kHaloOpacity = 0.28f;
static const CFTimeInterval kRotationPeriod = 4.0;
static NSString *const kRotationKey = @"rotation";

/// The app's kind colours (ClipKindColor: Text, Link, Image, File), weighted
/// towards blue (Text) with blue between the others and at both ends so the
/// conic seam is invisible. Resolved for `appearance`, since system colours
/// differ between light and dark mode.
static NSArray *glow_colors(NSAppearance *appearance)
{
    NSMutableArray *colors = [NSMutableArray arrayWithCapacity:7];
    [appearance performAsCurrentDrawingAppearance:^{
        const ClipKind kinds[] = { CLIP_KIND_TEXT, CLIP_KIND_LINK, CLIP_KIND_TEXT, CLIP_KIND_IMAGE,
                                   CLIP_KIND_TEXT, CLIP_KIND_FILE, CLIP_KIND_TEXT };
        for (size_t i = 0; i < sizeof kinds / sizeof kinds[0]; i++)
            [colors addObject:(id)ClipKindColor(kinds[i]).CGColor];
    }];
    return colors;
}

/// A rotating conic gradient clipped to a rounded-rect stroke.
@interface ClipGlowRing : NSObject
@property (nonatomic, readonly) CALayer *container;
@property (nonatomic, readonly) CAGradientLayer *gradient;
@property (nonatomic, readonly) CAShapeLayer *mask;
@end

@implementation ClipGlowRing

- (instancetype)init
{
    self = [super init];
    if (self) {
        _container = [CALayer layer];
        _gradient = [CAGradientLayer layer];
        _gradient.type = kCAGradientLayerConic;
        _gradient.startPoint = CGPointMake(0.5, 0.5);
        _gradient.endPoint = CGPointMake(1.0, 0.5);
        [_container addSublayer:_gradient];
        _mask = [CAShapeLayer layer];
        _mask.fillColor = NSColor.clearColor.CGColor;
        _mask.strokeColor = NSColor.blackColor.CGColor;
        _container.mask = _mask;
    }
    return self;
}

- (void)layoutInBounds:(CGRect)bounds lineWidth:(CGFloat)lineWidth cornerRadius:(CGFloat)cornerRadius
{
    _container.frame = bounds;
    // Square covering the whole ring at any rotation angle.
    CGFloat side = ceil(hypot(bounds.size.width, bounds.size.height));
    _gradient.bounds = CGRectMake(0, 0, side, side);
    _gradient.position = CGPointMake(CGRectGetMidX(bounds), CGRectGetMidY(bounds));
    _mask.frame = bounds;
    _mask.lineWidth = lineWidth;
    CGRect pill = CGRectInset(bounds, ClipSearchGlowOutset, ClipSearchGlowOutset);
    CGFloat radius = cornerRadius > 0 ? cornerRadius : pill.size.height / 2;
    CGPathRef path = CGPathCreateWithRoundedRect(pill, radius, radius, NULL);
    _mask.path = path;
    CGPathRelease(path);
}

@end

@implementation ClipSearchGlowView {
    ClipGlowRing *_halo;
    ClipGlowRing *_ring;
}

- (instancetype)initWithFrame:(NSRect)frame
{
    self = [super initWithFrame:frame];
    if (!self)
        return nil;
    self.wantsLayer = YES;
    _ringWidth = kRingWidth;
    _haloWidth = kHaloWidth;
    _haloOpacity = kHaloOpacity;
    _halo = [[ClipGlowRing alloc] init];
    _halo.container.opacity = kHaloOpacity;
    _ring = [[ClipGlowRing alloc] init];
    [self.layer addSublayer:_halo.container];
    [self.layer addSublayer:_ring.container];
    [self applyColors];
    return self;
}

- (void)applyColors
{
    NSArray *colors = glow_colors(self.effectiveAppearance);
    _halo.gradient.colors = colors;
    _ring.gradient.colors = colors;
}

- (void)viewDidChangeEffectiveAppearance
{
    [super viewDidChangeEffectiveAppearance];
    [self applyColors];
}

- (NSView *)hitTest:(NSPoint)point
{
    (void)point;
    return nil;   // decoration only; clicks go to the field underneath
}

- (void)layout
{
    [super layout];
    [CATransaction begin];
    [CATransaction setDisableActions:YES];
    _halo.container.opacity = _haloOpacity;
    [_halo layoutInBounds:self.bounds lineWidth:_haloWidth cornerRadius:_cornerRadius];
    [_ring layoutInBounds:self.bounds lineWidth:_ringWidth cornerRadius:_cornerRadius];
    [CATransaction commit];
}

- (void)setFrameSize:(NSSize)newSize
{
    [super setFrameSize:newSize];
    self.needsLayout = YES;
}

- (void)startAnimating
{
    if (NSWorkspace.sharedWorkspace.accessibilityDisplayShouldReduceMotion)
        return;
    for (CAGradientLayer *layer in @[ _halo.gradient, _ring.gradient ]) {
        if ([layer animationForKey:kRotationKey])
            continue;
        CABasicAnimation *spin = [CABasicAnimation animationWithKeyPath:@"transform.rotation.z"];
        spin.fromValue = @0;
        spin.toValue = @(-2 * M_PI);   // clockwise
        spin.duration = kRotationPeriod;
        spin.repeatCount = HUGE_VALF;
        [layer addAnimation:spin forKey:kRotationKey];
    }
}

- (void)stopAnimating
{
    [_halo.gradient removeAnimationForKey:kRotationKey];
    [_ring.gradient removeAnimationForKey:kRotationKey];
}

- (void)pulse
{
    CAKeyframeAnimation *flash = [CAKeyframeAnimation animationWithKeyPath:@"opacity"];
    flash.values = @[ @(_haloOpacity), @(MIN(1.0f, _haloOpacity * 2.4f)), @(_haloOpacity) ];
    flash.keyTimes = @[ @0, @0.3, @1 ];
    flash.duration = 0.45;
    [_halo.container addAnimation:flash forKey:@"pulse"];
}

@end
