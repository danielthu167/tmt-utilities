// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import "TermPlotView.h"

#import "TMTTheme.h"

#include <math.h>

#include "term_plot.h"

@implementation TermPlotView {
    TermPlotRing _ring;
    NSArray<NSColor *> *_colors;
    NSDictionary<NSAttributedStringKey, id> *_axisAttrs;
}

- (instancetype)initWithFrame:(NSRect)frameRect
{
    if ((self = [super initWithFrame:frameRect])) {
        term_plot_ring_init(&_ring);
        _colors = @[ TMTTheme.accent, NSColor.systemOrangeColor, NSColor.systemGreenColor, NSColor.systemPinkColor,
                     NSColor.systemYellowColor, NSColor.systemPurpleColor, NSColor.systemTealColor, NSColor.systemRedColor ];
        _axisAttrs = @{ NSFontAttributeName: [NSFont monospacedDigitSystemFontOfSize:10 weight:NSFontWeightRegular],
                        NSForegroundColorAttributeName: TMTTheme.textSecondary };
    }
    return self;
}

- (void)addLine:(const unsigned char *)line length:(size_t)n
{
    if (_paused)
        return;
    double values[TERM_PLOT_SERIES];
    int count = term_plot_parse((const char *)line, n, values);
    if (count == 0)
        return;
    term_plot_ring_push(&_ring, values, count);
    self.needsDisplay = YES;
}

- (void)clear
{
    term_plot_ring_init(&_ring);
    self.needsDisplay = YES;
}

- (void)drawRect:(NSRect)dirtyRect
{
    (void)dirtyRect;
    NSRect bounds = self.bounds;
    [TMTTheme.card setFill];
    [[NSBezierPath bezierPathWithRoundedRect:bounds xRadius:8 yRadius:8] fill];

    size_t count = term_plot_ring_count(&_ring);
    double lo, hi;
    if (count < 2 || !term_plot_ring_range(&_ring, &lo, &hi))
        return;
    if (hi - lo < 1e-9) {
        lo -= 1;
        hi += 1;
    }
    double pad = (hi - lo) * 0.05;
    lo -= pad;
    hi += pad;

    NSString *top = [NSString stringWithFormat:@"%.6g", hi];
    NSString *bottom = [NSString stringWithFormat:@"%.6g", lo];
    CGFloat axisWidth = MAX([top sizeWithAttributes:_axisAttrs].width, [bottom sizeWithAttributes:_axisAttrs].width) + 10;
    NSRect plot = NSInsetRect(bounds, 8, 8);
    plot.origin.x += axisWidth;
    plot.size.width -= axisWidth;
    if (plot.size.width < 10 || plot.size.height < 10)
        return;
    [top drawAtPoint:NSMakePoint(NSMinX(bounds) + 6, NSMaxY(plot) - 10) withAttributes:_axisAttrs];
    [bottom drawAtPoint:NSMakePoint(NSMinX(bounds) + 6, NSMinY(plot)) withAttributes:_axisAttrs];

    [TMTTheme.cardBorder setStroke];
    NSBezierPath *axis = [NSBezierPath bezierPath];
    [axis moveToPoint:NSMakePoint(NSMinX(plot), NSMaxY(plot))];
    [axis lineToPoint:NSMakePoint(NSMinX(plot), NSMinY(plot))];
    [axis lineToPoint:NSMakePoint(NSMaxX(plot), NSMinY(plot))];
    [axis stroke];

    // x: the ring's full capacity spans the width, newest sample at the right edge.
    CGFloat step = plot.size.width / (TERM_PLOT_POINTS - 1);
    CGFloat x0 = NSMaxX(plot) - (CGFloat)(count - 1) * step;
    for (int s = 0; s < TERM_PLOT_SERIES; s++) {
        NSBezierPath *path = [NSBezierPath bezierPath];
        path.lineWidth = 1.5;
        path.lineJoinStyle = NSLineJoinStyleRound;
        BOOL drawing = NO, any = NO;
        for (size_t i = 0; i < count; i++) {
            double v = term_plot_ring_at(&_ring, i, s);
            if (isnan(v)) {
                drawing = NO;   // gap where a line carried fewer values
                continue;
            }
            NSPoint p = NSMakePoint(x0 + (CGFloat)i * step,
                                    NSMinY(plot) + (CGFloat)((v - lo) / (hi - lo)) * plot.size.height);
            if (drawing)
                [path lineToPoint:p];
            else
                [path moveToPoint:p];
            drawing = any = YES;
        }
        if (!any)
            continue;
        [_colors[(NSUInteger)s] setStroke];
        [path stroke];
    }
}

@end
