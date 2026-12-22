// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import "CalController.h"

#import "CalClock.h"
#import "CalPopover.h"
#import "CalText.h"
#import "TMTTheme.h"

#include "cal_canchi.h"
#include "cal_lunar.h"

static NSString *const kFormatKey = @"cal.statusFormat";
static NSString *const kShowTimeKey = @"cal.showTime";

@interface CalController () <NSPopoverDelegate>
@end

@implementation CalController {
    NSUserDefaults *_defaults;
    CalText *_text;
    BOOL _started;
    NSTimer *_timer;                 // one-shot: next local midnight (next minute with the time)
    NSArray<id<NSObject>> *_observers;
    NSString *_title;                // menu bar text; nil = icon only
    NSString *_description;          // tooltip
    NSStackView *_view;
    NSPopUpButton *_formatPopup;
    NSButton *_timeBox;
    NSTextField *_previewLabel;
    NSPopover *_popover;             // from the menu bar item
    CalPopover *_popoverContent;
    NSRunningApplication *_previousApp;   // frontmost app before the popover opened
    NSPanel *_panel;                 // from the settings' Open Calendar (no menu bar anchor)
    CalPopover *_panelContent;
}

- (instancetype)initWithDefaults:(NSUserDefaults *)defaults
{
    self = [super init];
    if (self) {
        _defaults = defaults;
        [_defaults registerDefaults:@{ kFormatKey: @(CalStatusFormatBoth), kShowTimeKey: @NO }];
        // The app's language (including its own override) is the main bundle's.
        _text = [[CalText alloc] initWithBundle:NSBundle.mainBundle];
    }
    return self;
}

- (void)dealloc
{
    [_timer invalidate];
    for (id observer in _observers)
        [NSNotificationCenter.defaultCenter removeObserver:observer];
}

- (void)start
{
    if (_started)
        return;
    _started = YES;
    __weak CalController *weakSelf = self;
    NSNotificationCenter *center = NSNotificationCenter.defaultCenter;
    NSOperationQueue *main = NSOperationQueue.mainQueue;
    _observers = @[
        [center addObserverForName:NSSystemTimeZoneDidChangeNotification object:nil queue:main
                        usingBlock:^(NSNotification *note) {
                            (void)note;
                            [NSTimeZone resetSystemTimeZone];
                            [weakSelf refresh];
                        }],
        [center addObserverForName:NSSystemClockDidChangeNotification object:nil queue:main
                        usingBlock:^(NSNotification *note) {
                            (void)note;
                            [weakSelf refresh];
                        }],
        [center addObserverForName:NSCalendarDayChangedNotification object:nil queue:main
                        usingBlock:^(NSNotification *note) {
                            (void)note;
                            [weakSelf refresh];
                        }],
    ];
    [self refresh];
}

- (void)handleWake
{
    // Timers do not run during sleep: the day may have changed meanwhile.
    if (_started)
        [self refresh];
}

#pragma mark - Status engine

- (NSInteger)format
{
    NSInteger format = [_defaults integerForKey:kFormatKey];
    return format < CalStatusFormatBoth || format > CalStatusFormatIcon ? CalStatusFormatBoth : format;
}

- (BOOL)showsTime
{
    return [self format] != CalStatusFormatIcon && [_defaults boolForKey:kShowTimeKey];
}

/// Menu bar text for now in calendar (nil = icon only).
- (nullable NSString *)titleAt:(NSDate *)now calendar:(NSCalendar *)calendar
{
    NSString *time = nil;
    if ([self showsTime]) {
        NSDateComponents *c = [calendar components:NSCalendarUnitHour | NSCalendarUnitMinute fromDate:now];
        time = [NSString stringWithFormat:@"%02ld:%02ld", (long)c.hour, (long)c.minute];
    }
    return [_text statusTextForJDN:CalLocalJDN(now, calendar) format:[self format] time:time];
}

/// Tooltip: the solar and lunar date, then the lunar year's can chi.
- (NSString *)descriptionForJDN:(long)jdn
{
    NSString *date = [_text statusTextForJDN:jdn format:CalStatusFormatBoth time:nil];
    CalLunar lunar;
    if (cal_solar_to_lunar(jdn, &lunar) != 0)
        return date;
    return [NSString stringWithFormat:@"%@ · %@", date, [_text canChi:cal_canchi_year(lunar.year)]];
}

- (void)refresh
{
    // A fresh calendar each time: it follows the current time zone and calendar settings.
    NSCalendar *calendar = NSCalendar.currentCalendar;
    NSDate *now = [NSDate date];
    NSString *title = [self titleAt:now calendar:calendar];
    NSString *tooltip = [self descriptionForJDN:CalLocalJDN(now, calendar)];
    [self scheduleAfter:now calendar:calendar];
    [self refreshPreviewWith:title];
    [_popoverContent refreshToday];
    [_panelContent refreshToday];

    BOOL changed = !(title == _title || [title isEqualToString:_title]) ||
                   ![tooltip isEqualToString:_description];
    if (!changed)
        return;
    _title = [title copy];
    _description = [tooltip copy];
    if (self.statusChanged)
        self.statusChanged();
}

- (void)scheduleAfter:(NSDate *)now calendar:(NSCalendar *)calendar
{
    [_timer invalidate];
    __weak CalController *weakSelf = self;
    _timer = [[NSTimer alloc] initWithFireDate:CalNextRefresh(now, calendar, [self showsTime])
                                      interval:0
                                       repeats:NO
                                         block:^(NSTimer *timer) {
                                             (void)timer;
                                             [weakSelf refresh];
                                         }];
    _timer.tolerance = 1;
    [NSRunLoop.mainRunLoop addTimer:_timer forMode:NSRunLoopCommonModes];
}

#pragma mark - TMTStatusSource

- (nullable NSColor *)statusBadgeColor
{
    return nil;
}

- (nullable NSString *)statusDescription
{
    return _description;
}

- (nullable NSString *)statusTitle
{
    return _title;
}

/// The menu bar item (text or icon only): the calendar in a popover under it.
- (BOOL)statusItemClickedFromView:(NSView *)view
{
    if (_popover.shown) {
        [_popover performClose:nil];
        return YES;
    }
    if (!_popover) {
        _popoverContent = [self makeCalendar];
        _popover = [[NSPopover alloc] init];
        _popover.behavior = NSPopoverBehaviorTransient;   // closes on a click outside
        _popover.contentViewController = _popoverContent;
        _popover.delegate = self;
    }
    [_popoverContent showToday];
    // Focus goes back to this app when the popover closes (popoverDidClose:).
    NSRunningApplication *front = NSWorkspace.sharedWorkspace.frontmostApplication;
    _previousApp = [front isEqual:NSRunningApplication.currentApplication] ? nil : front;
    // An accessory app is not active when its menu bar item is clicked: without activation the
    // keystrokes (year field, date picker) go to the frontmost app. Activate before showing so a
    // click in another app still deactivates us and closes the transient popover.
    [NSApp activateIgnoringOtherApps:YES];
    [_popover showRelativeToRect:view.bounds ofView:view preferredEdge:NSRectEdgeMinY];
    [_popover.contentViewController.view.window makeKeyWindow];
    return YES;
}

#pragma mark - Calendar

- (CalPopover *)makeCalendar
{
    CalPopover *calendar = [[CalPopover alloc] initWithText:_text];
    __weak CalController *weakSelf = self;
    calendar.onSettings = ^{ [weakSelf openSettingsFromCalendar]; };
    return calendar;
}

/// Second click, Esc or a click elsewhere: give the focus back to the app that was in front.
/// A click in another app already made it active (NSApp.isActive is NO then).
- (void)popoverDidClose:(NSNotification *)notification
{
    (void)notification;
    if (NSApp.isActive && _previousApp && !_previousApp.terminated)
        [_previousApp activateWithOptions:0];
    _previousApp = nil;
}

- (void)openSettingsFromCalendar
{
    _previousApp = nil;   // the settings window stays in front
    [_popover performClose:nil];
    if (self.openWindow)
        self.openWindow();
}

/// Settings' Open Calendar: the same calendar in a small panel centred on the active screen,
/// reused while it exists.
- (void)openCalendar:(id)sender
{
    (void)sender;
    if (!_panel) {
        _panelContent = [self makeCalendar];
        _panelContent.hostedInWindow = YES;
        _panel = [[NSPanel alloc] initWithContentRect:NSMakeRect(0, 0, 320, 480)
                                            styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable
                                              backing:NSBackingStoreBuffered
                                                defer:YES];
        _panel.title = NSLocalizedString(@"window.section.cal", nil);
        _panel.releasedWhenClosed = NO;
        _panel.hidesOnDeactivate = NO;   // stays up while another app is in front
        _panel.contentViewController = _panelContent;
        [_panelContent showToday];
    } else if (!_panel.visible) {
        [_panelContent showToday];
    }
    if (!_panel.visible) {
        NSSize size = _panelContent.view.fittingSize;
        NSRect frame = [_panel frameRectForContentRect:NSMakeRect(0, 0, size.width, size.height)];
        NSScreen *screen = NSScreen.mainScreen ?: NSScreen.screens.firstObject;
        NSRect area = screen.visibleFrame;
        frame.origin = NSMakePoint(round(NSMidX(area) - frame.size.width / 2),
                                   round(NSMidY(area) - frame.size.height / 2));
        [_panel setFrame:frame display:NO];
    }
    [NSApp activateIgnoringOtherApps:YES];   // typing goes to the panel, as in the popover
    [_panel makeKeyAndOrderFront:nil];
}

#pragma mark - TMTSettingsSection

- (NSString *)sectionTitle
{
    return NSLocalizedString(@"window.section.cal", nil);
}

- (NSImage *)sectionIcon
{
    return [NSImage imageWithSystemSymbolName:@"calendar" accessibilityDescription:nil];
}

- (BOOL)sectionFillsWidth
{
    return YES;
}

- (NSView *)sectionView
{
    if (_view)
        return _view;
    NSStackView *stack = TMTSectionStack();
    stack.spacing = 16;
    stack.alignment = NSLayoutAttributeWidth;
    _view = stack;
    TMTStackAddFullWidth(stack, TMTThemeSectionHeader(@"calendar", NSLocalizedString(@"window.section.cal", nil), nil));

    _formatPopup = [[NSPopUpButton alloc] initWithFrame:NSZeroRect pullsDown:NO];
    for (NSInteger i = CalStatusFormatBoth; i <= CalStatusFormatIcon; i++) {
        [_formatPopup addItemWithTitle:NSLocalizedString(([NSString stringWithFormat:@"cal.format.%ld", (long)i]), nil)];
        _formatPopup.lastItem.tag = i;
    }
    _formatPopup.target = self;
    _formatPopup.action = @selector(selectFormat:);
    _timeBox = [NSButton checkboxWithTitle:NSLocalizedString(@"cal.settings.showTime", nil)
                                    target:self action:@selector(toggleTime:)];
    _previewLabel = TMTThemeLabel(@"", 13, NSFontWeightMedium, TMTTheme.textPrimary);
    TMTStackAddFullWidth(stack, TMTThemeCard(@[
        TMTThemeRow(NSLocalizedString(@"cal.settings.format", nil), _formatPopup),
        _timeBox,
        _previewLabel,
        TMTThemeNote(NSLocalizedString(@"cal.settings.holidays", nil)),
    ]));

    NSButton *open = [TMTButton primaryButtonWithTitle:NSLocalizedString(@"cal.open", nil)
                                                target:self action:@selector(openCalendar:)];
    // Natural width: the section stack would otherwise stretch the button.
    TMTStackAddFullWidth(stack, [NSStackView stackViewWithViews:@[ open ]]);

    [self refreshSection];
    return _view;
}

- (void)refreshSection
{
    if (!_view)
        return;   // section not built yet
    NSInteger format = [self format];
    [_formatPopup selectItemWithTag:format];
    _timeBox.state = [_defaults boolForKey:kShowTimeKey] ? NSControlStateValueOn : NSControlStateValueOff;
    _timeBox.enabled = format != CalStatusFormatIcon;
    TMTThemeTint(_timeBox);
    [self refreshPreviewWith:[self titleAt:[NSDate date] calendar:NSCalendar.currentCalendar]];
}

- (void)refreshPreviewWith:(nullable NSString *)title
{
    if (!_previewLabel)
        return;
    NSString *shown = title.length ? title : NSLocalizedString(@"cal.format.3", nil);
    NSString *text = [NSString stringWithFormat:NSLocalizedString(@"cal.settings.preview", nil), shown];
    if (![_previewLabel.stringValue isEqualToString:text])
        _previewLabel.stringValue = text;
}

#pragma mark - Settings actions

- (void)selectFormat:(NSPopUpButton *)sender
{
    [_defaults setInteger:sender.selectedItem.tag forKey:kFormatKey];
    [self settingsChanged];
}

- (void)toggleTime:(NSButton *)sender
{
    [_defaults setBool:sender.state == NSControlStateValueOn forKey:kShowTimeKey];
    [self settingsChanged];
}

- (void)settingsChanged
{
    if (_started)
        [self refresh];   // menu bar text and the next refresh time at once
    [self refreshSection];
}

@end
