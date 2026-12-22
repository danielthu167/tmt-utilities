// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import "CalPopover.h"

#import "CalClock.h"
#import "CalGrid.h"
#import "CalMonthView.h"

#include "cal_canchi.h"
#include "cal_date.h"
#include "cal_holiday.h"
#include "cal_lunar.h"
#include "cal_term.h"

static const CGFloat kInset = 12;

/// Gregorian calendar in the current time zone: the civil days the core counts in.
static NSCalendar *CivilCalendar(void)
{
    NSCalendar *calendar = [NSCalendar calendarWithIdentifier:NSCalendarIdentifierGregorian];
    calendar.timeZone = NSTimeZone.localTimeZone;
    return calendar;
}

static NSButton *SymbolButton(NSString *symbol, NSString *tipKey, id target, SEL action)
{
    NSString *tip = NSLocalizedString(tipKey, nil);
    NSImage *image = [NSImage imageWithSystemSymbolName:symbol accessibilityDescription:tip];
    image = [image imageWithSymbolConfiguration:[NSImageSymbolConfiguration configurationWithPointSize:12
                                                                                                weight:NSFontWeightSemibold]];
    NSButton *button = [NSButton buttonWithImage:image target:target action:action];
    button.bordered = NO;
    button.toolTip = tip;
    [button.widthAnchor constraintEqualToConstant:22].active = YES;
    return button;
}

static NSTextField *Label(CGFloat size, NSFontWeight weight, NSColor *color)
{
    NSTextField *label = [NSTextField wrappingLabelWithString:@""];
    label.font = [NSFont systemFontOfSize:size weight:weight];
    label.textColor = color;
    label.selectable = YES;
    return label;
}

static NSStackView *Row(NSArray<NSView *> *views)
{
    NSStackView *row = [NSStackView stackViewWithViews:views];
    row.orientation = NSUserInterfaceLayoutOrientationHorizontal;
    row.alignment = NSLayoutAttributeCenterY;
    row.spacing = 6;
    return row;
}

@implementation CalPopover {
    CalText *_text;
    int _year, _month;       // displayed month
    long _today, _selected;
    CGFloat _width;

    NSButton *_prevYear, *_prevMonth, *_nextMonth, *_nextYear;
    NSTextField *_title;
    CalMonthView *_monthView;

    NSTextField *_solarLabel, *_lunarLabel, *_canChiLabel, *_termLabel, *_hoursLabel, *_holidayLabel;

    NSButton *_converterToggle;
    NSStackView *_converter;
    NSDatePicker *_datePicker;
    NSTextField *_toLunarResult;
    NSPopUpButton *_dayPopup, *_monthPopup;
    NSTextField *_yearField;
    NSButton *_leapBox, *_showSolar, *_showLunarDay;
    NSTextField *_toSolarResult;
    long _convertedJDN;      // Lunar -> Solar result, -1 when none
}

- (instancetype)initWithText:(CalText *)text
{
    if ((self = [super initWithNibName:nil bundle:nil])) {
        _text = text;
        _today = CalLocalJDN([NSDate date], NSCalendar.currentCalendar);
        _selected = _today;
        _convertedJDN = -1;
        int y = 0, m = 0, d = 0;
        cal_ymd(_today, &y, &m, &d);
        CalGridStep(&y, &m, 0);
        _year = y;
        _month = m;
    }
    return self;
}

#pragma mark - Layout

- (void)loadView
{
    _monthView = [[CalMonthView alloc] initWithText:_text];
    _width = _monthView.intrinsicContentSize.width;
    __weak CalPopover *weakSelf = self;
    _monthView.onSelect = ^(long jdn) { [weakSelf selectJDN:jdn]; };

    NSStackView *stack = [NSStackView stackViewWithViews:@[
        [self buildHeader], _monthView, [self separator], [self buildDetail], [self separator],
        [self buildConverter],
    ]];
    stack.orientation = NSUserInterfaceLayoutOrientationVertical;
    stack.alignment = NSLayoutAttributeLeading;
    stack.spacing = 8;
    stack.edgeInsets = NSEdgeInsetsMake(kInset, kInset, kInset, kInset);
    stack.translatesAutoresizingMaskIntoConstraints = NO;
    for (NSView *view in stack.arrangedSubviews)
        [view.widthAnchor constraintEqualToConstant:_width].active = YES;

    NSView *root = [[NSView alloc] initWithFrame:NSMakeRect(0, 0, _width + 2 * kInset, 400)];
    [root addSubview:stack];
    [NSLayoutConstraint activateConstraints:@[
        [stack.leadingAnchor constraintEqualToAnchor:root.leadingAnchor],
        [stack.trailingAnchor constraintEqualToAnchor:root.trailingAnchor],
        [stack.topAnchor constraintEqualToAnchor:root.topAnchor],
        [stack.bottomAnchor constraintEqualToAnchor:root.bottomAnchor],
    ]];
    self.view = root;

    [self reloadMonth];
    [self refreshDetail];
    [self resetConverter];
    [self fitSize];
}

- (NSView *)separator
{
    NSBox *box = [[NSBox alloc] init];
    box.boxType = NSBoxSeparator;
    return box;
}

- (NSView *)buildHeader
{
    _prevYear = SymbolButton(@"chevron.left.2", @"cal.nav.prevYear", self, @selector(goPrevYear:));
    _prevMonth = SymbolButton(@"chevron.left", @"cal.nav.prevMonth", self, @selector(goPrevMonth:));
    _nextMonth = SymbolButton(@"chevron.right", @"cal.nav.nextMonth", self, @selector(goNextMonth:));
    _nextYear = SymbolButton(@"chevron.right.2", @"cal.nav.nextYear", self, @selector(goNextYear:));
    NSButton *gear = SymbolButton(@"gearshape", @"cal.nav.settings", self, @selector(openSettings:));

    _title = [NSTextField labelWithString:@""];
    _title.font = [NSFont systemFontOfSize:14 weight:NSFontWeightSemibold];
    _title.alignment = NSTextAlignmentCenter;
    _title.lineBreakMode = NSLineBreakByTruncatingTail;
    [_title setContentCompressionResistancePriority:NSLayoutPriorityDefaultLow
                                     forOrientation:NSLayoutConstraintOrientationHorizontal];
    [_title setContentHuggingPriority:NSLayoutPriorityDefaultLow forOrientation:NSLayoutConstraintOrientationHorizontal];

    NSButton *today = [NSButton buttonWithTitle:NSLocalizedString(@"cal.nav.today", nil)
                                         target:self action:@selector(goToday:)];
    today.controlSize = NSControlSizeSmall;
    today.font = [NSFont systemFontOfSize:NSFont.smallSystemFontSize];

    NSStackView *row = Row(@[ _prevYear, _prevMonth, _title, _nextMonth, _nextYear, today, gear ]);
    row.spacing = 2;
    [row setCustomSpacing:6 afterView:_nextYear];
    return row;
}

- (NSView *)buildDetail
{
    _solarLabel = Label(13, NSFontWeightSemibold, NSColor.labelColor);
    _lunarLabel = Label(12, NSFontWeightRegular, NSColor.labelColor);
    _canChiLabel = Label(12, NSFontWeightRegular, NSColor.secondaryLabelColor);
    _termLabel = Label(12, NSFontWeightRegular, NSColor.secondaryLabelColor);
    _hoursLabel = Label(12, NSFontWeightRegular, NSColor.secondaryLabelColor);
    _holidayLabel = Label(12, NSFontWeightMedium, NSColor.systemOrangeColor);
    NSArray<NSTextField *> *labels = @[ _solarLabel, _lunarLabel, _canChiLabel, _termLabel, _hoursLabel, _holidayLabel ];
    for (NSTextField *label in labels)
        label.preferredMaxLayoutWidth = _width;
    NSStackView *detail = [NSStackView stackViewWithViews:labels];
    detail.orientation = NSUserInterfaceLayoutOrientationVertical;
    detail.alignment = NSLayoutAttributeLeading;
    detail.spacing = 3;
    return detail;
}

- (NSView *)buildConverter
{
    _converterToggle = [[NSButton alloc] init];
    _converterToggle.bezelStyle = NSBezelStyleDisclosure;
    [_converterToggle setButtonType:NSButtonTypePushOnPushOff];
    _converterToggle.title = @"";
    _converterToggle.state = NSControlStateValueOff;   // collapsed by default
    _converterToggle.target = self;
    _converterToggle.action = @selector(toggleConverter:);
    NSButton *title = [NSButton buttonWithTitle:NSLocalizedString(@"cal.convert.title", nil)
                                         target:self action:@selector(toggleConverterFromTitle:)];
    title.bordered = NO;
    title.font = [NSFont systemFontOfSize:12 weight:NSFontWeightSemibold];
    _converterToggle.accessibilityLabel = title.title;
    NSStackView *header = Row(@[ _converterToggle, title ]);
    header.spacing = 2;

    // Solar -> Lunar.
    NSCalendar *calendar = CivilCalendar();
    _datePicker = [[NSDatePicker alloc] init];
    _datePicker.datePickerStyle = NSDatePickerStyleTextFieldAndStepper;
    _datePicker.datePickerElements = NSDatePickerElementFlagYearMonthDay;
    _datePicker.calendar = calendar;
    _datePicker.timeZone = calendar.timeZone;
    _datePicker.minDate = [calendar dateFromComponents:[self componentsYear:1900 month:1 day:31 hour:0]];
    _datePicker.maxDate = [calendar dateFromComponents:[self componentsYear:2100 month:12 day:31 hour:23]];
    _datePicker.target = self;
    _datePicker.action = @selector(solarChanged:);
    _showSolar = [NSButton buttonWithTitle:NSLocalizedString(@"cal.convert.show", nil)
                                    target:self action:@selector(showSolarDay:)];
    _showSolar.controlSize = NSControlSizeSmall;
    _showSolar.font = [NSFont systemFontOfSize:NSFont.smallSystemFontSize];
    _toLunarResult = Label(12, NSFontWeightRegular, NSColor.labelColor);
    _toLunarResult.preferredMaxLayoutWidth = _width;

    // Lunar -> Solar.
    _dayPopup = [[NSPopUpButton alloc] initWithFrame:NSZeroRect pullsDown:NO];
    for (int d = 1; d <= 30; d++) {
        [_dayPopup addItemWithTitle:[NSString stringWithFormat:@"%d", d]];
        _dayPopup.lastItem.tag = d;
    }
    _monthPopup = [[NSPopUpButton alloc] initWithFrame:NSZeroRect pullsDown:NO];
    for (int m = 1; m <= 12; m++) {
        [_monthPopup addItemWithTitle:[NSString stringWithFormat:@"%d", m]];
        _monthPopup.lastItem.tag = m;
    }
    for (NSPopUpButton *popup in @[ _dayPopup, _monthPopup ]) {
        popup.controlSize = NSControlSizeSmall;
        popup.font = [NSFont systemFontOfSize:NSFont.smallSystemFontSize];
        popup.target = self;
        popup.action = @selector(lunarChanged:);
    }
    _yearField = [NSTextField textFieldWithString:@""];
    _yearField.controlSize = NSControlSizeSmall;
    _yearField.font = [NSFont monospacedDigitSystemFontOfSize:NSFont.smallSystemFontSize weight:NSFontWeightRegular];
    _yearField.alignment = NSTextAlignmentCenter;
    NSNumberFormatter *digits = [[NSNumberFormatter alloc] init];
    digits.numberStyle = NSNumberFormatterNoStyle;
    digits.allowsFloats = NO;
    digits.usesGroupingSeparator = NO;
    _yearField.formatter = digits;
    _yearField.target = self;
    _yearField.action = @selector(lunarChanged:);
    ((NSTextFieldCell *)_yearField.cell).sendsActionOnEndEditing = YES;
    [_yearField.widthAnchor constraintEqualToConstant:52].active = YES;
    _leapBox = [NSButton checkboxWithTitle:NSLocalizedString(@"cal.convert.leap", nil)
                                    target:self action:@selector(lunarChanged:)];
    _leapBox.controlSize = NSControlSizeSmall;
    _leapBox.font = [NSFont systemFontOfSize:NSFont.smallSystemFontSize];
    _showLunarDay = [NSButton buttonWithTitle:NSLocalizedString(@"cal.convert.show", nil)
                                       target:self action:@selector(showLunarDay:)];
    _showLunarDay.controlSize = NSControlSizeSmall;
    _showLunarDay.font = [NSFont systemFontOfSize:NSFont.smallSystemFontSize];
    _toSolarResult = Label(12, NSFontWeightRegular, NSColor.labelColor);
    _toSolarResult.preferredMaxLayoutWidth = _width;

    NSTextField *(^small)(NSString *) = ^NSTextField *(NSString *key) {
        NSTextField *label = [NSTextField labelWithString:NSLocalizedString(key, nil)];
        label.font = [NSFont systemFontOfSize:NSFont.smallSystemFontSize];
        label.textColor = NSColor.secondaryLabelColor;
        return label;
    };
    NSTextField *(^heading)(NSString *) = ^NSTextField *(NSString *key) {
        NSTextField *label = [NSTextField labelWithString:NSLocalizedString(key, nil)];
        label.font = [NSFont systemFontOfSize:12 weight:NSFontWeightMedium];
        return label;
    };
    NSView *spacer1 = [[NSView alloc] init];
    NSView *spacer2 = [[NSView alloc] init];
    _converter = [NSStackView stackViewWithViews:@[
        heading(@"cal.convert.toLunar"),
        Row(@[ _datePicker, spacer1, _showSolar ]),
        _toLunarResult,
        heading(@"cal.convert.toSolar"),
        Row(@[ small(@"cal.convert.day"), _dayPopup, small(@"cal.convert.month"), _monthPopup,
               small(@"cal.convert.year"), _yearField ]),
        Row(@[ _leapBox, spacer2, _showLunarDay ]),
        _toSolarResult,
    ]];
    _converter.orientation = NSUserInterfaceLayoutOrientationVertical;
    _converter.alignment = NSLayoutAttributeLeading;
    _converter.spacing = 6;
    for (NSView *view in _converter.arrangedSubviews)
        if ([view isKindOfClass:NSStackView.class])
            [view.widthAnchor constraintEqualToAnchor:_converter.widthAnchor].active = YES;
    _converter.hidden = YES;

    NSStackView *box = [NSStackView stackViewWithViews:@[ header, _converter ]];
    box.orientation = NSUserInterfaceLayoutOrientationVertical;
    box.alignment = NSLayoutAttributeLeading;
    box.spacing = 6;
    [_converter.widthAnchor constraintEqualToAnchor:box.widthAnchor].active = YES;
    return box;
}

- (NSDateComponents *)componentsYear:(NSInteger)y month:(NSInteger)m day:(NSInteger)d hour:(NSInteger)h
{
    NSDateComponents *c = [[NSDateComponents alloc] init];
    c.year = y;
    c.month = m;
    c.day = d;
    c.hour = h;
    return c;
}

/// Popover: preferredContentSize; plain window: its content size.
- (void)fitSize
{
    if (!self.isViewLoaded)
        return;
    [self.view layoutSubtreeIfNeeded];
    NSSize size = self.view.fittingSize;
    if (!NSEqualSizes(self.preferredContentSize, size))
        self.preferredContentSize = size;
    NSWindow *window = self.view.window;
    if (self.hostedInWindow && window && !NSEqualSizes(window.contentView.frame.size, size)) {
        // Keep the top edge where it is.
        NSRect frame = [window frameRectForContentRect:NSMakeRect(0, 0, size.width, size.height)];
        NSRect old = window.frame;
        frame.origin = NSMakePoint(old.origin.x, NSMaxY(old) - frame.size.height);
        [window setFrame:frame display:YES animate:NO];
    }
}

#pragma mark - Month and selection

- (int)firstWeekday
{
    return CalGridFirstWeekday((NSInteger)NSCalendar.currentCalendar.firstWeekday);
}

- (void)reloadMonth
{
    if (!self.isViewLoaded)
        return;
    [_monthView showYear:_year month:_month firstWeekday:[self firstWeekday]];
    _monthView.todayJDN = _today;
    _monthView.selectedJDN = _selected;
    NSString *title = [_text monthTitleForYear:_year month:_month];
    if (![_title.stringValue isEqualToString:title])
        _title.stringValue = title;
    _prevYear.enabled = CalGridCanStep(_year, _month, -12);
    _prevMonth.enabled = CalGridCanStep(_year, _month, -1);
    _nextMonth.enabled = CalGridCanStep(_year, _month, 1);
    _nextYear.enabled = CalGridCanStep(_year, _month, 12);
}

- (void)step:(int)delta
{
    int y = _year, m = _month;
    CalGridStep(&y, &m, delta);
    _year = y;
    _month = m;
    [self reloadMonth];
}

/// YES when the month of jdn can be displayed (CAL_MIN_YEAR-01 ... CAL_MAX_YEAR-12).
static BOOL IsNavigable(long jdn)
{
    int y = 0, m = 0, d = 0;
    cal_ymd(jdn, &y, &m, &d);
    return CalGridCanStep(y, m, 0);
}

/// Selects the day jdn, showing its month when it lies in the supported range; an expanded
/// converter follows the new day. Ends with the one size update of the action.
- (void)selectJDN:(long)jdn
{
    _selected = jdn;
    if (IsNavigable(jdn)) {
        int y = 0, m = 0, d = 0;
        cal_ymd(jdn, &y, &m, &d);
        _year = y;
        _month = m;
    }
    [self reloadMonth];
    [self refreshDetail];
    if (self.isViewLoaded && !_converter.hidden)
        [self resetConverter];
    [self fitSize];
}

- (void)showToday
{
    _today = CalLocalJDN([NSDate date], NSCalendar.currentCalendar);
    [self selectJDN:_today];
}

- (void)refreshToday
{
    long today = CalLocalJDN([NSDate date], NSCalendar.currentCalendar);
    long old = _today;
    _today = today;
    if (today != old && _selected == old) {
        // The selection was "today": it moves with it. The grid follows only when it showed
        // the old today's month; a month the user browsed to stays.
        int y = 0, m = 0, d = 0;
        cal_ymd(old, &y, &m, &d);
        BOOL follow = y == _year && m == _month;
        int year = _year, month = _month;
        [self selectJDN:today];
        if (!follow && (_year != year || _month != month)) {
            _year = year;
            _month = month;
            [self reloadMonth];
        }
        return;
    }
    [self reloadMonth];   // today mark and first weekday; cheap when nothing changed
}

#pragma mark - Detail

static void SetText(NSTextField *label, NSString *text)
{
    if (![label.stringValue isEqualToString:text])
        label.stringValue = text;
    label.hidden = text.length == 0;
}

- (void)refreshDetail
{
    if (!self.isViewLoaded)
        return;
    long jdn = _selected;
    SetText(_solarLabel, [_text longSolarDate:jdn]);
    CalLunar lunar;
    if (cal_solar_to_lunar(jdn, &lunar) != 0) {
        for (NSTextField *label in @[ _lunarLabel, _canChiLabel, _termLabel, _hoursLabel, _holidayLabel ])
            SetText(label, @"");
        return;
    }
    SetText(_lunarLabel, [_text lunarLine:lunar]);
    SetText(_canChiLabel, [_text canChiLineForJDN:jdn lunar:lunar]);
    SetText(_termLabel, [NSString stringWithFormat:NSLocalizedString(@"cal.detail.term", nil),
                                                   [_text termName:cal_solar_term(jdn)]]);
    SetText(_hoursLabel, [NSString stringWithFormat:NSLocalizedString(@"cal.detail.hours", nil),
                                                    [_text hoursText:cal_hoangdao_hours(jdn)]]);

    CalHoliday holidays[CAL_GRID_MAX_HOLIDAYS];
    size_t n = cal_holidays(jdn, holidays, CAL_GRID_MAX_HOLIDAYS);
    NSMutableArray<NSString *> *names = [NSMutableArray array];
    BOOL dayOff = NO;
    for (size_t i = 0; i < n; i++) {
        [names addObject:[_text holidayName:holidays[i].id]];
        dayOff = dayOff || holidays[i].day_off;
    }
    _holidayLabel.textColor = dayOff ? NSColor.systemRedColor : NSColor.systemOrangeColor;
    SetText(_holidayLabel, [names componentsJoinedByString:@" · "]);
}

#pragma mark - Converter

/// Both converter directions start from the selected day (no size update: the caller does it).
- (void)resetConverter
{
    // The picker never goes outside its range (e.g. a December 1899 cell is selected).
    long first = cal_jdn(CAL_MIN_YEAR, 1, 31), last = cal_jdn(CAL_MAX_YEAR, 12, 31);
    long solar = _selected < first ? first : _selected > last ? last : _selected;
    NSDate *date = CalDateOfJDN(solar, CivilCalendar());
    if (date)
        _datePicker.dateValue = date;
    CalLunar lunar;
    if (cal_solar_to_lunar(_selected, &lunar) == 0 && lunar.year >= CAL_MIN_YEAR && lunar.year <= CAL_MAX_YEAR) {
        [_dayPopup selectItemWithTag:lunar.day];
        [_monthPopup selectItemWithTag:lunar.month];
        _yearField.integerValue = lunar.year;
        _leapBox.state = lunar.leap ? NSControlStateValueOn : NSControlStateValueOff;
    }
    [self updateToLunar];
    [self updateToSolar];
}

- (long)pickedSolarJDN
{
    return CalLocalJDN(_datePicker.dateValue, CivilCalendar());
}

- (void)updateToLunar
{
    CalLunar lunar;
    long jdn = [self pickedSolarJDN];
    NSString *text = cal_solar_to_lunar(jdn, &lunar) == 0 ? [_text lunarLine:lunar] : @"";
    SetText(_toLunarResult, text);
    _showSolar.enabled = IsNavigable(jdn);
}

- (void)updateToSolar
{
    NSInteger year = _yearField.integerValue;
    if (year < CAL_MIN_YEAR)
        year = CAL_MIN_YEAR;
    if (year > CAL_MAX_YEAR)
        year = CAL_MAX_YEAR;
    if (_yearField.integerValue != year || _yearField.stringValue.length == 0)
        _yearField.integerValue = year;
    CalLunar lunar = {
        .year = (int)year,
        .month = (int)_monthPopup.selectedTag,
        .day = (int)_dayPopup.selectedTag,
        .leap = _leapBox.state == NSControlStateValueOn,
    };
    _convertedJDN = cal_lunar_to_solar(&lunar);
    NSString *text = _convertedJDN < 0 ? NSLocalizedString(@"cal.convert.none", nil) : [_text longSolarDate:_convertedJDN];
    _toSolarResult.textColor = _convertedJDN < 0 ? NSColor.secondaryLabelColor : NSColor.labelColor;
    SetText(_toSolarResult, text);
    // Lunar late CAL_MAX_YEAR can fall in January of the next solar year: not displayable.
    _showLunarDay.enabled = _convertedJDN >= 0 && IsNavigable(_convertedJDN);
}

- (void)solarChanged:(id)sender
{
    (void)sender;
    [self updateToLunar];
    [self fitSize];
}

- (void)lunarChanged:(id)sender
{
    (void)sender;
    [self updateToSolar];
    [self fitSize];
}

- (void)setConverterShown:(BOOL)shown
{
    _converterToggle.state = shown ? NSControlStateValueOn : NSControlStateValueOff;
    if (_converter.hidden == !shown)
        return;
    if (shown)
        [self resetConverter];   // start from the selected day
    _converter.hidden = !shown;
    [self fitSize];
}

- (void)toggleConverter:(NSButton *)sender
{
    [self setConverterShown:sender.state == NSControlStateValueOn];
}

- (void)toggleConverterFromTitle:(id)sender
{
    (void)sender;
    [self setConverterShown:_converter.hidden];
}

- (void)showSolarDay:(id)sender
{
    (void)sender;
    [self selectJDN:[self pickedSolarJDN]];
}

- (void)showLunarDay:(id)sender
{
    (void)sender;
    if (_convertedJDN >= 0 && IsNavigable(_convertedJDN))
        [self selectJDN:_convertedJDN];
}

#pragma mark - Actions

- (void)goPrevYear:(id)sender
{
    (void)sender;
    [self step:-12];
}

- (void)goPrevMonth:(id)sender
{
    (void)sender;
    [self step:-1];
}

- (void)goNextMonth:(id)sender
{
    (void)sender;
    [self step:1];
}

- (void)goNextYear:(id)sender
{
    (void)sender;
    [self step:12];
}

- (void)goToday:(id)sender
{
    (void)sender;
    [self showToday];
}

- (void)openSettings:(id)sender
{
    (void)sender;
    if (self.onSettings)
        self.onSettings();
}

@end
