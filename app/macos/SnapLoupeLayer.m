// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import "SnapLoupeLayer.h"

#import <AppKit/AppKit.h>

/// contentsRect is measured from the bottom of the image unless the layer
/// renders flipped; the loupe lives in a flipped host, whose contents are
/// flipped upright too, so the top-left unit rect is used as is.
static const BOOL kFlipUnitY = NO;

@implementation SnapLoupeLayer {
    CGFloat _side;
    CALayer *_content;
    CAShapeLayer *_grid;
    CAShapeLayer *_cross;
    int32_t _span;   // span the grid and crosshair paths were built for
}

- (instancetype)initWithSide:(CGFloat)side
{
    if ((self = [super init])) {
        _side = side;
        self.bounds = CGRectMake(0, 0, side, side);
        self.anchorPoint = CGPointZero;
        self.cornerRadius = side / 2;
        self.masksToBounds = YES;
        self.backgroundColor = NSColor.blackColor.CGColor;
        self.borderColor = NSColor.whiteColor.CGColor;
        self.borderWidth = 2;

        _content = [CALayer layer];
        _content.anchorPoint = CGPointZero;
        _content.magnificationFilter = kCAFilterNearest;
        _content.minificationFilter = kCAFilterNearest;
        [self addSublayer:_content];

        _grid = [CAShapeLayer layer];
        _grid.frame = self.bounds;
        _grid.fillColor = NULL;
        _grid.strokeColor = [NSColor colorWithWhite:1 alpha:0.15].CGColor;
        _grid.lineWidth = 0.5;
        [self addSublayer:_grid];

        _cross = [CAShapeLayer layer];
        _cross.frame = self.bounds;
        _cross.fillColor = NULL;
        _cross.strokeColor = [NSColor colorWithRed:1 green:0.2 blue:0.2 alpha:0.9].CGColor;
        _cross.lineWidth = 1;
        [self addSublayer:_cross];
    }
    return self;
}

- (void)setImage:(nullable id)image
{
    [CATransaction begin];
    [CATransaction setDisableActions:YES];
    _content.contents = image;
    [CATransaction commit];
}

/// Rebuilt only when the span changes (i.e. the display scale), not per move.
- (void)buildPathsForSpan:(int32_t)span cell:(CGFloat)cell
{
    _span = span;
    CGMutablePathRef grid = CGPathCreateMutable();
    // Cells under 3 pt would turn the grid into a grey haze: leave it out.
    for (int32_t i = 1; cell >= 3 && i < span; i++) {
        CGFloat o = i * cell;
        CGPathMoveToPoint(grid, NULL, o, 0);
        CGPathAddLineToPoint(grid, NULL, o, _side);
        CGPathMoveToPoint(grid, NULL, 0, o);
        CGPathAddLineToPoint(grid, NULL, _side, o);
    }
    _grid.path = grid;
    CGPathRelease(grid);

    // Lines through the centre pixel, stopping short of it, plus its outline.
    CGFloat c0 = (span / 2) * cell, c1 = c0 + cell, mid = c0 + cell / 2;
    CGMutablePathRef cross = CGPathCreateMutable();
    CGPathMoveToPoint(cross, NULL, mid, 0);
    CGPathAddLineToPoint(cross, NULL, mid, c0);
    CGPathMoveToPoint(cross, NULL, mid, c1);
    CGPathAddLineToPoint(cross, NULL, mid, _side);
    CGPathMoveToPoint(cross, NULL, 0, mid);
    CGPathAddLineToPoint(cross, NULL, c0, mid);
    CGPathMoveToPoint(cross, NULL, c1, mid);
    CGPathAddLineToPoint(cross, NULL, _side, mid);
    CGPathAddRect(cross, NULL, CGRectMake(c0, c0, cell, cell));
    _cross.path = cross;
    CGPathRelease(cross);
}

- (void)showLoupe:(SnapLoupe)l unitRect:(SnapRect)unit
{
    [CATransaction begin];
    [CATransaction setDisableActions:YES];
    if (l.span != _span)
        [self buildPathsForSpan:l.span cell:l.cell];
    _content.frame = CGRectMake(l.dest.x, l.dest.y, l.dest.w, l.dest.h);
    CGFloat y = kFlipUnitY ? 1 - unit.y - unit.h : unit.y;
    _content.contentsRect = CGRectMake(unit.x, y, unit.w, unit.h);
    [CATransaction commit];
}

@end
