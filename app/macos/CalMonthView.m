// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import "CalMonthView.h"

#import "CalGrid.h"

static const CGFloat kCellWidth = 42;
static const CGFloat kCellHeight = 38;
static const CGFloat kHeaderHeight = 22;

@implementation CalMonthView {
    CalText *_text;
    int _year, _month, _firstWeekday;
    BOOL _built;
    CalGridCell _cells[CAL_GRID_CELLS];
    NSArray<NSString *> *_solarLabels;
    NSArray<NSString *> *_lunarLabels;
    NSArray<NSString *> *_weekdayLabels;
}

- (instancetype)initWithText:(CalText *)text
{
    if ((self = [super initWithFrame:NSMakeRect(0, 0, kCellWidth * 7, kHeaderHeight + kCellHeight * 6)])) {
        _text = text;
        _firstWeekday = -1;
        self.translatesAutoresizingMaskIntoConstraints = NO;
        self.accessibilityElement = YES;
        self.accessibilityRole = NSAccessibilityGroupRole;
        [self setContentHuggingPriority:NSLayoutPriorityRequired forOrientation:NSLayoutConstraintOrientationHorizontal];
        [self setContentHuggingPriority:NSLayoutPriorityRequired forOrientation:NSLayoutConstraintOrientationVertical];
    }
    return self;
}

- (BOOL)isFlipped
{
    return YES;
}

- (NSSize)intrinsicContentSize
{
    return NSMakeSize(kCellWidth * 7, kHeaderHeight + kCellHeight * 6);
}

- (BOOL)acceptsFirstMouse:(NSEvent *)event
{
    (void)event;
    return YES;   // a click in a popover that is not key yet still picks the day
}

#pragma mark - Model

- (void)showYear:(int)year month:(int)month firstWeekday:(int)firstWeekday
{
    if (_built && year == _year && month == _month && firstWeekday == _firstWeekday)
        return;
    BOOL weekdaysChanged = firstWeekday != _firstWeekday;
    _year = year;
    _month = month;
    _firstWeekday = firstWeekday;
    _built = YES;
    CalGridBuild(year, month, firstWeekday, _cells);
    self.accessibilityLabel = [_text monthTitleForYear:year month:month];

    NSMutableArray<NSString *> *solar = [NSMutableArray arrayWithCapacity:CAL_GRID_CELLS];
    NSMutableArray<NSString *> *lunar = [NSMutableArray arrayWithCapacity:CAL_GRID_CELLS];
    [self removeAllToolTips];
    for (int i = 0; i < CAL_GRID_CELLS; i++) {
        const CalGridCell *cell = &_cells[i];
        [solar addObject:[NSString stringWithFormat:@"%d", cell->day]];
        [lunar addObject:cell->lunarValid ? [_text gridLunarLabel:cell->lunar] : @""];
        if (cell->holidayCount)
            [self addToolTipRect:[self rectOfCell:i] owner:self userData:(void *)(intptr_t)i];
    }
    _solarLabels = [solar copy];
    _lunarLabels = [lunar copy];
    if (weekdaysChanged || !_weekdayLabels) {
        NSMutableArray<NSString *> *names = [NSMutableArray arrayWithCapacity:7];
        for (int i = 0; i < 7; i++)
            [names addObject:NSLocalizedString(([NSString stringWithFormat:@"cal.weekday.%d", (firstWeekday + i) % 7]), nil)];
        _weekdayLabels = [names copy];
    }
    self.needsDisplay = YES;
}

- (void)setTodayJDN:(long)todayJDN
{
    if (_todayJDN == todayJDN)
        return;
    _todayJDN = todayJDN;
    self.needsDisplay = YES;
}

- (void)setSelectedJDN:(long)selectedJDN
{
    if (_selectedJDN == selectedJDN)
        return;
    _selectedJDN = selectedJDN;
    self.needsDisplay = YES;
}

- (NSRect)rectOfCell:(int)i
{
    return NSMakeRect((i % 7) * kCellWidth, kHeaderHeight + (i / 7) * kCellHeight, kCellWidth, kCellHeight);
}

- (NSString *)view:(NSView *)view stringForToolTip:(NSToolTipTag)tag point:(NSPoint)point userData:(void *)data
{
    (void)view;
    (void)tag;
    (void)point;
    intptr_t i = (intptr_t)data;
    if (i < 0 || i >= CAL_GRID_CELLS)
        return @"";
    NSMutableArray<NSString *> *names = [NSMutableArray array];
    for (int h = 0; h < _cells[i].holidayCount; h++)
        [names addObject:[_text holidayName:_cells[i].holidays[h]]];
    return [names componentsJoinedByString:@"\n"];
}

#pragma mark - Drawing

static void DrawCentered(NSString *text, NSRect rect, NSDictionary<NSAttributedStringKey, id> *attributes)
{
    NSSize size = [text sizeWithAttributes:attributes];
    [text drawAtPoint:NSMakePoint(NSMidX(rect) - size.width / 2, rect.origin.y) withAttributes:attributes];
}

- (void)drawRect:(NSRect)dirtyRect
{
    if (!_built)
        return;
    NSFont *headerFont = [NSFont systemFontOfSize:11 weight:NSFontWeightMedium];
    NSFont *solarFont = [NSFont monospacedDigitSystemFontOfSize:14 weight:NSFontWeightRegular];
    NSFont *lunarFont = [NSFont monospacedDigitSystemFontOfSize:9.5 weight:NSFontWeightRegular];
    NSFont *lunarStrongFont = [NSFont monospacedDigitSystemFontOfSize:9.5 weight:NSFontWeightSemibold];
    NSColor *accent = NSColor.controlAccentColor;
    NSColor *onAccent = NSColor.alternateSelectedControlTextColor;

    for (int i = 0; i < 7; i++) {
        NSRect rect = NSMakeRect(i * kCellWidth, 4, kCellWidth, kHeaderHeight - 4);
        DrawCentered(_weekdayLabels[(NSUInteger)i], rect,
                     @{NSFontAttributeName: headerFont, NSForegroundColorAttributeName: NSColor.secondaryLabelColor});
    }

    for (int i = 0; i < CAL_GRID_CELLS; i++) {
        const CalGridCell *cell = &_cells[i];
        NSRect rect = [self rectOfCell:i];
        if (!NSIntersectsRect(rect, dirtyRect))
            continue;
        BOOL today = cell->jdn == _todayJDN;
        if (today) {
            CGFloat d = kCellHeight - 4;
            NSRect circle = NSMakeRect(NSMidX(rect) - d / 2, NSMidY(rect) - d / 2, d, d);
            [accent setFill];
            [[NSBezierPath bezierPathWithOvalInRect:circle] fill];
        }
        if (cell->jdn == _selectedJDN && !today) {
            NSBezierPath *outline = [NSBezierPath bezierPathWithRoundedRect:NSInsetRect(rect, 2.5, 1.5) xRadius:7 yRadius:7];
            outline.lineWidth = 1.5;
            [accent setStroke];
            [outline stroke];
        }

        NSColor *solarColor = today ? onAccent
                            : !cell->inMonth ? NSColor.tertiaryLabelColor
                            : cell->dayOff ? NSColor.systemRedColor
                            : NSColor.labelColor;
        if (!today && cell->dayOff && !cell->inMonth)
            solarColor = [NSColor.systemRedColor colorWithAlphaComponent:0.4];
        DrawCentered(_solarLabels[(NSUInteger)i], NSMakeRect(rect.origin.x, rect.origin.y + 4, kCellWidth, 18),
                     @{NSFontAttributeName: solarFont, NSForegroundColorAttributeName: solarColor});

        BOOL strong = cell->lunarValid && (cell->lunar.day == 1 || cell->lunar.day == 15);
        NSColor *lunarColor = today ? [onAccent colorWithAlphaComponent:0.85]
                            : !cell->inMonth ? NSColor.tertiaryLabelColor
                            : strong ? NSColor.systemOrangeColor
                            : NSColor.secondaryLabelColor;
        DrawCentered(_lunarLabels[(NSUInteger)i], NSMakeRect(rect.origin.x, rect.origin.y + 22, kCellWidth, 12),
                     @{NSFontAttributeName: strong ? lunarStrongFont : lunarFont, NSForegroundColorAttributeName: lunarColor});

        // An observance (not a day off): a small dot at the top right.
        if (cell->holidayCount && !cell->dayOff) {
            NSColor *dot = today ? onAccent : cell->inMonth ? NSColor.systemRedColor
                                                             : [NSColor.systemRedColor colorWithAlphaComponent:0.4];
            [dot setFill];
            [[NSBezierPath bezierPathWithOvalInRect:NSMakeRect(NSMaxX(rect) - 9, rect.origin.y + 5, 4, 4)] fill];
        }
    }
}

#pragma mark - Mouse

- (void)mouseDown:(NSEvent *)event
{
    NSPoint p = [self convertPoint:event.locationInWindow fromView:nil];
    if (p.y < kHeaderHeight || p.x < 0 || p.x >= kCellWidth * 7)
        return;
    int column = (int)(p.x / kCellWidth);
    int row = (int)((p.y - kHeaderHeight) / kCellHeight);
    if (row < 0 || row >= 6)
        return;
    long jdn = _cells[row * 7 + column].jdn;
    if (self.onSelect)
        self.onSelect(jdn);
}

@end
