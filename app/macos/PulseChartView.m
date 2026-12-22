// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import "PulseChartView.h"

#include <math.h>
#include <string.h>

typedef struct {
    double values[PULSE_HISTORY_MAX];
    unsigned count;
} ChartSeries;

static void copy_series(ChartSeries *dst, const PulseHistory *src)
{
    dst->count = pulse_history_count(src);
    for (unsigned i = 0; i < dst->count; i++)
        dst->values[i] = pulse_history_at(src, i);
}

static double series_max(const ChartSeries *s)
{
    double max = 0;
    for (unsigned i = 0; i < s->count; i++) {
        if (!isnan(s->values[i]) && s->values[i] > max)
            max = s->values[i];
    }
    return max;
}

@implementation PulseChartView {
    ChartSeries _primary, _secondary;
    BOOL _hasSecondary;
    unsigned _capacity;   // slots across the width (history capacity)
    double _max;
}

- (instancetype)initWithFrame:(NSRect)frame
{
    if ((self = [super initWithFrame:frame])) {
        _capacity = 2;
        _max = 1;
    }
    return self;
}

- (BOOL)isFlipped
{
    return NO;
}

- (void)setPrimary:(const PulseHistory *)a secondary:(const PulseHistory *)b maxValue:(double)maxValue
{
    copy_series(&_primary, a);
    _hasSecondary = b != NULL;
    if (b)
        copy_series(&_secondary, b);
    else
        _secondary.count = 0;
    _capacity = a->capacity < 2 ? 2 : a->capacity;
    if (maxValue > 0) {
        _max = maxValue;
    } else {
        _max = series_max(&_primary);
        if (_hasSecondary)
            _max = MAX(_max, series_max(&_secondary));
        if (_max < 1)
            _max = 1;
    }
    self.needsDisplay = YES;
}

/// One path per contiguous non-NAN run; newest sample at the right edge.
- (void)drawSeries:(const ChartSeries *)s color:(NSColor *)color fillAlpha:(CGFloat)fillAlpha inRect:(NSRect)r
{
    if (s->count == 0)
        return;
    CGFloat step = NSWidth(r) / (CGFloat)(_capacity - 1);
    unsigned offset = _capacity > s->count ? _capacity - s->count : 0;
    NSBezierPath *line = [NSBezierPath bezierPath];
    NSBezierPath *fill = [NSBezierPath bezierPath];
    line.lineWidth = 1.5;
    line.lineJoinStyle = NSLineJoinStyleRound;
    BOOL inRun = NO;
    CGFloat runStartX = 0, lastX = 0;

    for (unsigned i = 0; i <= s->count; i++) {
        double v = i < s->count ? s->values[i] : NAN;
        if (isnan(v)) {
            if (inRun) {
                [fill lineToPoint:NSMakePoint(lastX, NSMinY(r))];
                [fill lineToPoint:NSMakePoint(runStartX, NSMinY(r))];
                [fill closePath];
            }
            inRun = NO;
            continue;
        }
        double clamped = v < 0 ? 0 : (v > _max ? _max : v);
        NSPoint p = NSMakePoint(NSMinX(r) + step * (CGFloat)(offset + i),
                                NSMinY(r) + NSHeight(r) * (CGFloat)(clamped / _max));
        if (!inRun) {
            [line moveToPoint:p];
            [fill moveToPoint:NSMakePoint(p.x, NSMinY(r))];
            [fill lineToPoint:p];
            runStartX = p.x;
            inRun = YES;
        } else {
            [line lineToPoint:p];
            [fill lineToPoint:p];
        }
        lastX = p.x;
    }
    [[color colorWithAlphaComponent:fillAlpha] setFill];
    [fill fill];
    [color setStroke];
    [line stroke];
}

- (void)drawRect:(NSRect)dirtyRect
{
    (void)dirtyRect;
    NSRect bounds = self.bounds;
    NSBezierPath *frame = [NSBezierPath bezierPathWithRoundedRect:bounds xRadius:6 yRadius:6];
    [[NSColor.labelColor colorWithAlphaComponent:0.06] setFill];
    [frame fill];

    [NSGraphicsContext saveGraphicsState];
    [frame addClip];
    NSRect plot = NSInsetRect(bounds, 0, 2);
    if (_hasSecondary)
        [self drawSeries:&_secondary color:NSColor.systemOrangeColor fillAlpha:0.18 inRect:plot];
    [self drawSeries:&_primary color:NSColor.controlAccentColor fillAlpha:0.25 inRect:plot];
    [NSGraphicsContext restoreGraphicsState];
}

@end
