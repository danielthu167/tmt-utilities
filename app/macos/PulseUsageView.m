// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import "PulseUsageView.h"

#import "AppSettings.h"

#include <string.h>
#include <time.h>

#include "format.h"

#define USAGE_MAX_BARS 31

typedef NS_ENUM(NSInteger, PulseUsageRange) {
    PulseUsageRangeToday,
    PulseUsageRange24h,
    PulseUsageRange7d,
    PulseUsageRange30d,
};

/// Stacked bars: download (accent) under upload (orange), matching the 60 s
/// chart. Reports the bar under the mouse (-1 when none) through onHover.
@interface PulseUsageBarsView : NSView
@property (nonatomic, copy, nullable) void (^onHover)(NSInteger index);
- (void)setRx:(const uint64_t *)rx tx:(const uint64_t *)tx count:(NSUInteger)count;
@end

@implementation PulseUsageBarsView {
    uint64_t _rx[USAGE_MAX_BARS], _tx[USAGE_MAX_BARS];
    NSUInteger _count;
    NSInteger _hover;
    NSTrackingArea *_tracking;
}

- (instancetype)initWithFrame:(NSRect)frame
{
    if ((self = [super initWithFrame:frame]))
        _hover = -1;
    return self;
}

- (void)updateTrackingAreas
{
    [super updateTrackingAreas];
    if (_tracking)
        [self removeTrackingArea:_tracking];
    // The panel is non-activating: track even when the app is not active.
    _tracking = [[NSTrackingArea alloc] initWithRect:NSZeroRect
                                             options:NSTrackingMouseMoved | NSTrackingMouseEnteredAndExited
                                                     | NSTrackingActiveAlways | NSTrackingInVisibleRect
                                               owner:self
                                            userInfo:nil];
    [self addTrackingArea:_tracking];
}

- (void)setHover:(NSInteger)index
{
    if (index == _hover)
        return;
    _hover = index;
    self.needsDisplay = YES;
    if (self.onHover)
        self.onHover(index);
}

- (void)mouseMoved:(NSEvent *)event
{
    if (_count == 0) {
        [self setHover:-1];
        return;
    }
    NSPoint p = [self convertPoint:event.locationInWindow fromView:nil];
    NSInteger index = (NSInteger)(p.x / (self.bounds.size.width / (CGFloat)_count));
    [self setHover:index >= 0 && index < (NSInteger)_count ? index : -1];
}

- (void)mouseExited:(NSEvent *)event
{
    (void)event;
    [self setHover:-1];
}

- (void)setRx:(const uint64_t *)rx tx:(const uint64_t *)tx count:(NSUInteger)count
{
    if (count > USAGE_MAX_BARS)
        count = USAGE_MAX_BARS;
    if (count == _count && memcmp(rx, _rx, count * sizeof(*rx)) == 0 && memcmp(tx, _tx, count * sizeof(*tx)) == 0)
        return;
    memcpy(_rx, rx, count * sizeof(*rx));
    memcpy(_tx, tx, count * sizeof(*tx));
    if (count != _count && _hover >= (NSInteger)count)
        [self setHover:-1];
    _count = count;
    self.needsDisplay = YES;
}

- (void)drawRect:(NSRect)dirtyRect
{
    (void)dirtyRect;
    NSRect bounds = self.bounds;
    uint64_t max = 0;
    for (NSUInteger i = 0; i < _count; i++)
        if (_rx[i] + _tx[i] > max)
            max = _rx[i] + _tx[i];
    [[NSColor.separatorColor colorWithAlphaComponent:0.6] setFill];
    NSRectFill(NSMakeRect(0, 0, bounds.size.width, 1));
    if (_count == 0)
        return;
    CGFloat slot = bounds.size.width / (CGFloat)_count;
    CGFloat gap = slot > 4 ? 1.5 : 0;
    if (_hover >= 0 && (NSUInteger)_hover < _count) {
        [[NSColor.labelColor colorWithAlphaComponent:0.08] setFill];
        NSRectFill(NSMakeRect((CGFloat)_hover * slot, 1, MAX(slot - gap, 1), bounds.size.height - 1));
    }
    if (max == 0)
        return;
    CGFloat scale = (bounds.size.height - 1) / (CGFloat)max;
    for (NSUInteger i = 0; i < _count; i++) {
        CGFloat x = (CGFloat)i * slot;
        CGFloat hRx = (CGFloat)_rx[i] * scale, hTx = (CGFloat)_tx[i] * scale;
        CGFloat alpha = _hover < 0 || (NSUInteger)_hover == i ? 1.0 : 0.55;
        [[NSColor.controlAccentColor colorWithAlphaComponent:alpha] setFill];
        NSRectFill(NSMakeRect(x, 1, MAX(slot - gap, 1), hRx));
        [[NSColor.systemOrangeColor colorWithAlphaComponent:alpha] setFill];
        NSRectFill(NSMakeRect(x, 1 + hRx, MAX(slot - gap, 1), hTx));
    }
}

@end

static NSTextField *usage_label(NSString *text, NSFont *font, NSColor *color)
{
    NSTextField *label = [NSTextField labelWithString:text];
    label.font = font;
    label.textColor = color;
    label.translatesAutoresizingMaskIntoConstraints = NO;
    return label;
}

static void usage_set_text(NSTextField *label, NSString *text)
{
    if (![label.stringValue isEqualToString:text])
        label.stringValue = text;
}

@implementation PulseUsageView {
    NSSegmentedControl *_segments;
    NSTextField *_totals;
    PulseUsageBarsView *_bars;
    NSTextField *_axisStart, *_axisEnd;
    uint64_t _rx[USAGE_MAX_BARS], _tx[USAGE_MAX_BARS];
    int64_t _edges[USAGE_MAX_BARS + 1];
    NSInteger _barCount;
    BOOL _hourly;
    NSInteger _hover;
    NSString *_totalsText;
    // Edges depend only on the range and the clock; bins also on the ledger.
    BOOL _edgesValid, _binsValid;
    NSInteger _edgesSegment;
    int64_t _edgesHour;
    uint32_t _binsRevision;
    NSDateFormatter *_hourFormatter, *_axisDayFormatter, *_dayFormatter;
    NSDateIntervalFormatter *_hourRangeFormatter;
}

- (instancetype)initWithFrame:(NSRect)frame
{
    if (!(self = [super initWithFrame:frame]))
        return nil;
    _hover = -1;
    _hourFormatter = [[NSDateFormatter alloc] init];
    [_hourFormatter setLocalizedDateFormatFromTemplate:@"Hm"];
    _axisDayFormatter = [[NSDateFormatter alloc] init];
    [_axisDayFormatter setLocalizedDateFormatFromTemplate:@"dMMM"];
    _dayFormatter = [[NSDateFormatter alloc] init];
    [_dayFormatter setLocalizedDateFormatFromTemplate:@"EEEdMMM"];
    _hourRangeFormatter = [[NSDateIntervalFormatter alloc] init];
    _hourRangeFormatter.dateStyle = NSDateIntervalFormatterNoStyle;
    _hourRangeFormatter.timeStyle = NSDateIntervalFormatterShortStyle;

    NSArray<NSString *> *keys = @[ @"panel.network.usage.today", @"panel.network.usage.24h", @"panel.network.usage.7d",
                                   @"panel.network.usage.30d" ];
    NSMutableArray<NSString *> *labels = [NSMutableArray array];
    for (NSString *key in keys)
        [labels addObject:NSLocalizedString(key, nil)];
    _segments = [NSSegmentedControl segmentedControlWithLabels:labels
                                                  trackingMode:NSSegmentSwitchTrackingSelectOne
                                                        target:self
                                                        action:@selector(rangeChanged:)];
    _segments.controlSize = NSControlSizeSmall;
    _segments.segmentDistribution = NSSegmentDistributionFillEqually;
    _segments.selectedSegment = PulseUsageRangeToday;

    _totals = usage_label(@"--", [NSFont monospacedDigitSystemFontOfSize:12 weight:NSFontWeightMedium], NSColor.labelColor);
    _bars = [[PulseUsageBarsView alloc] initWithFrame:NSZeroRect];
    _bars.translatesAutoresizingMaskIntoConstraints = NO;
    [_bars.heightAnchor constraintEqualToConstant:44].active = YES;
    __weak PulseUsageView *weakSelf = self;
    _bars.onHover = ^(NSInteger index) {
        [weakSelf hoverBar:index];
    };

    NSFont *axisFont = [NSFont monospacedDigitSystemFontOfSize:10 weight:NSFontWeightRegular];
    _axisStart = usage_label(@"", axisFont, NSColor.tertiaryLabelColor);
    _axisEnd = usage_label(@"", axisFont, NSColor.tertiaryLabelColor);
    NSView *axis = [[NSView alloc] init];
    axis.translatesAutoresizingMaskIntoConstraints = NO;
    [axis addSubview:_axisStart];
    [axis addSubview:_axisEnd];
    [NSLayoutConstraint activateConstraints:@[
        [axis.heightAnchor constraintEqualToConstant:12],
        [_axisStart.leadingAnchor constraintEqualToAnchor:axis.leadingAnchor],
        [_axisStart.centerYAnchor constraintEqualToAnchor:axis.centerYAnchor],
        [_axisEnd.trailingAnchor constraintEqualToAnchor:axis.trailingAnchor],
        [_axisEnd.centerYAnchor constraintEqualToAnchor:axis.centerYAnchor],
    ]];

    NSString *noteText = [NSString stringWithFormat:NSLocalizedString(@"panel.network.usage.note", nil), TMTAppDisplayName()];
    NSTextField *note = usage_label(noteText, [NSFont systemFontOfSize:10], NSColor.tertiaryLabelColor);

    NSStackView *stack = [NSStackView stackViewWithViews:@[ _segments, _totals, _bars, axis, note ]];
    stack.orientation = NSUserInterfaceLayoutOrientationVertical;
    stack.alignment = NSLayoutAttributeLeading;
    stack.spacing = 6;
    [stack setCustomSpacing:2 afterView:_bars];
    stack.translatesAutoresizingMaskIntoConstraints = NO;
    [self addSubview:stack];
    [NSLayoutConstraint activateConstraints:@[
        [stack.topAnchor constraintEqualToAnchor:self.topAnchor],
        [stack.bottomAnchor constraintEqualToAnchor:self.bottomAnchor],
        [stack.leadingAnchor constraintEqualToAnchor:self.leadingAnchor],
        [stack.trailingAnchor constraintEqualToAnchor:self.trailingAnchor],
        [_segments.widthAnchor constraintEqualToAnchor:stack.widthAnchor],
        [_bars.widthAnchor constraintEqualToAnchor:stack.widthAnchor],
        [axis.widthAnchor constraintEqualToAnchor:stack.widthAnchor],
    ]];
    return self;
}

- (void)setLedger:(const UsageLedger *)ledger
{
    _ledger = ledger;
    _binsValid = NO;
}

- (void)setSettings:(AppSettings *)settings
{
    _settings = settings;
    NSInteger range = settings ? settings.usageRange : PulseUsageRangeToday;
    if (_segments.selectedSegment != range) {
        _segments.selectedSegment = range;
        _edgesValid = NO;
    }
}

- (void)rangeChanged:(id)sender
{
    (void)sender;
    _settings.usageRange = _segments.selectedSegment;
    [self reload];
}

static NSDate *edge_date(int64_t sec)
{
    return [NSDate dateWithTimeIntervalSince1970:(NSTimeInterval)sec];
}

/// "14:00 – 15:00" for an hourly bar, "Thu 25 Sep" for a daily one.
- (NSString *)labelForBar:(NSInteger)i
{
    if (_hourly)
        return [_hourRangeFormatter stringFromDate:edge_date(_edges[i]) toDate:edge_date(_edges[i + 1])];
    return [_dayFormatter stringFromDate:edge_date(_edges[i])];
}

/// Shows the hovered bar's values in the totals line, or the range totals.
- (void)hoverBar:(NSInteger)index
{
    _hover = index;
    [self showTotals];
}

- (void)showTotals
{
    if (_hover < 0 || _hover >= _barCount) {
        _hover = -1;
        usage_set_text(_totals, _totalsText ?: @"--");
        return;
    }
    char down[32], up[32];
    format_bytes(_rx[_hover], down, sizeof(down));
    format_bytes(_tx[_hover], up, sizeof(up));
    usage_set_text(_totals, [NSString stringWithFormat:NSLocalizedString(@"panel.network.usage.bar", nil),
                                                       [self labelForBar:_hover], @(down), @(up)]);
}

/// Fills _edges with calendar steps from `from` until `to` (end edge
/// included); returns the bar count (at most USAGE_MAX_BARS).
- (NSInteger)fillEdgesFrom:(NSDate *)from to:(NSDate *)to unit:(NSCalendarUnit)unit calendar:(NSCalendar *)cal
{
    int64_t end = (int64_t)to.timeIntervalSince1970;
    NSInteger count = 0;
    _edges[0] = (int64_t)from.timeIntervalSince1970;
    while (count < USAGE_MAX_BARS && _edges[count] < end) {
        NSDate *next = [cal dateByAddingUnit:unit value:count + 1 toDate:from options:0];
        int64_t edge = (int64_t)next.timeIntervalSince1970;
        _edges[++count] = edge < end ? edge : end;
    }
    return count;
}

- (void)rebuildEdgesForSegment:(NSInteger)segment hour:(int64_t)hour
{
    NSCalendar *cal = NSCalendar.currentCalendar;
    NSDate *today = [cal startOfDayForDate:NSDate.date];
    NSDate *tomorrow = [cal dateByAddingUnit:NSCalendarUnitDay value:1 toDate:today options:0];

    switch ((PulseUsageRange)segment) {
    case PulseUsageRangeToday:
        _barCount = [self fillEdgesFrom:today to:tomorrow unit:NSCalendarUnitHour calendar:cal];
        _hourly = YES;
        break;
    case PulseUsageRange24h: {
        int64_t end = (hour + 1) * 3600;
        for (NSInteger i = 0; i <= 24; i++)
            _edges[i] = end - (24 - i) * 3600;
        _barCount = 24;
        _hourly = YES;
        break;
    }
    case PulseUsageRange7d:
    case PulseUsageRange30d: {
        NSInteger days = segment == PulseUsageRange7d ? 7 : 30;
        NSDate *from = [cal dateByAddingUnit:NSCalendarUnitDay value:-(days - 1) toDate:today options:0];
        _barCount = [self fillEdgesFrom:from to:tomorrow unit:NSCalendarUnitDay calendar:cal];
        _hourly = NO;
        break;
    }
    }

    if (_barCount > 0) {
        NSDateFormatter *f = _hourly ? _hourFormatter : _axisDayFormatter;
        usage_set_text(_axisStart, [f stringFromDate:edge_date(_edges[0])]);
        usage_set_text(_axisEnd, [f stringFromDate:edge_date(_edges[_barCount - 1])]);
    }
}

- (void)reload
{
    if (!_ledger) {
        _binsValid = NO;
        _totalsText = nil;
        _barCount = 0;
        [_bars setRx:_rx tx:_tx count:0];
        [self showTotals];
        return;
    }
    int64_t hour = (int64_t)time(NULL) / 3600;
    NSInteger segment = _segments.selectedSegment;
    if (!_edgesValid || _edgesSegment != segment || _edgesHour != hour) {
        [self rebuildEdgesForSegment:segment hour:hour];
        _edgesValid = YES;
        _edgesSegment = segment;
        _edgesHour = hour;
        _binsValid = NO;
    }
    if (_binsValid && _binsRevision == _ledger->revision)
        return;

    usage_ledger_fill_bins(_ledger, _edges, (unsigned)_barCount, _rx, _tx);
    _binsValid = YES;
    _binsRevision = _ledger->revision;

    uint64_t rx = 0, tx = 0;
    for (NSInteger i = 0; i < _barCount; i++) {
        rx += _rx[i];
        tx += _tx[i];
    }
    char down[32], up[32];
    format_bytes(rx, down, sizeof(down));
    format_bytes(tx, up, sizeof(up));
    _totalsText = [NSString stringWithFormat:NSLocalizedString(@"panel.network.usage.totals", nil), @(down), @(up)];
    [_bars setRx:_rx tx:_tx count:(NSUInteger)_barCount];
    [self showTotals];
}

@end
