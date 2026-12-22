// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import "WaveLevelMeterView.h"

#include "wave_level.h"

enum { kSegments = 30 };           /* last one is the clip lamp */
static const CGFloat kGap = 2.0;
static const float kAmberDb = -12.0f, kRedDb = -3.0f;

@implementation WaveLevelMeterView {
    int _litSegments;   /* RMS */
    int _holdSegment;   /* -1 when at the floor */
    BOOL _clipping;
    BOOL _hasValues;
}

- (BOOL)isOpaque { return NO; }

- (NSSize)intrinsicContentSize { return NSMakeSize(240, 8); }

/// dBFS -> number of meter segments (excluding the clip lamp), over the level floor..0 range.
static int segments_for_db(float db)
{
    float frac = (db - WAVE_LEVEL_FLOOR_DB) / -WAVE_LEVEL_FLOOR_DB;
    if (frac <= 0.0f)
        return 0;
    if (frac > 1.0f)
        frac = 1.0f;
    return (int)lroundf(frac * (float)(kSegments - 1));
}

static float db_for_segment(int i)
{
    return WAVE_LEVEL_FLOOR_DB + -WAVE_LEVEL_FLOOR_DB * ((float)i + 1.0f) / (float)(kSegments - 1);
}

- (void)setRmsDb:(float)rmsDb holdDb:(float)holdDb clipping:(BOOL)clipping
{
    int lit = segments_for_db(rmsDb);
    int hold = segments_for_db(holdDb) - 1;
    if (_hasValues && lit == _litSegments && hold == _holdSegment && clipping == _clipping)
        return;
    _litSegments = lit;
    _holdSegment = hold;
    _clipping = clipping;
    _hasValues = YES;
    self.needsDisplay = YES;
}

static NSColor *segment_color(float db, CGFloat alpha)
{
    NSColor *base = db >= kRedDb ? NSColor.systemRedColor
                  : db >= kAmberDb ? NSColor.systemOrangeColor : NSColor.systemGreenColor;
    return [base colorWithAlphaComponent:alpha];
}

- (void)drawRect:(NSRect)dirtyRect
{
    (void)dirtyRect;
    NSRect b = self.bounds;
    CGFloat w = (b.size.width - kGap * (kSegments - 1)) / kSegments;
    for (int i = 0; i < kSegments; i++) {
        NSRect r = NSMakeRect(b.origin.x + i * (w + kGap), b.origin.y, w, b.size.height);
        NSColor *c;
        if (i == kSegments - 1)
            c = [NSColor.systemRedColor colorWithAlphaComponent:_clipping ? 1.0 : 0.15];
        else if (i == _holdSegment)
            c = segment_color(db_for_segment(i), 1.0);
        else if (i < _litSegments)
            c = segment_color(db_for_segment(i), 0.85);
        else
            c = [NSColor colorWithWhite:1.0 alpha:0.08];
        [c setFill];
        [[NSBezierPath bezierPathWithRoundedRect:r xRadius:1.5 yRadius:1.5] fill];
    }
}

@end
