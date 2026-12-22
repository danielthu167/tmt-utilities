// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import "BreakController.h"

#import "BreakBanner.h"
#import "BreakMusic.h"
#import "BreakOverlay.h"
#import "BreakScreenWindow.h"
#import "BreakSignals.h"
#import "BreakStore.h"
#import "TMTTheme.h"

#include <time.h>

#include "break_content.h"
#include "break_format.h"
#include "break_stats.h"
#include "break_timer.h"

static NSString *const kWorkKey = @"break.workMinutes";
static NSString *const kBreakKey = @"break.breakMinutes";
static NSString *const kIdleKey = @"break.idleMinutes";
static NSString *const kMusicEnabledKey = @"break.music.enabled";

static const NSTimeInterval kTickSeconds = 5.0;        // working, due, snoozed, away
static const NSTimeInterval kBreakTickSeconds = 1.0;   // the break screen's countdown
static const uint64_t kSaveEveryMs = 60000;            // awake time between saves while it changes

static NSString *BreakDurationText(uint64_t ms, BOOL roundUp);

@implementation BreakController {
    NSUserDefaults *_defaults;
    BreakTimer _timer;
    BreakStore *_store;
    BOOL _started;
    NSTimer *_tickTimer;
    NSTimeInterval _tickInterval;

    uint64_t _lastSaveAwakeMs;
    BreakStats _saved;               // what the last save wrote

    NSString *_statusText;
    BOOL _tinted;

    BreakMusic *_music;
    BreakBanner *_banner;
    BreakOverlay *_overlay;
    BreakScreenWindow *_screen;      // while a break runs
    NSString *_nudgeMessage;         // last message given to the banner/overlay

    NSStackView *_sectionView;
    NSTextField *_statusLabel;
    NSTextField *_workedLabel;
    NSTextField *_breaksLabel;
    NSPopUpButton *_workPopup;
    NSPopUpButton *_lengthPopup;
    NSPopUpButton *_idlePopup;
    NSButton *_musicBox;
    NSTextField *_musicLabel;
    NSButton *_musicClear;
}

- (instancetype)initWithDefaults:(NSUserDefaults *)defaults
{
    if ((self = [super init])) {
        _defaults = defaults;
        [_defaults registerDefaults:@{
            kWorkKey: @50,
            kBreakKey: @5,
            kIdleKey: @5,
            kMusicEnabledKey: @NO,
        }];
        BreakConfig config = [self configFromDefaults];
        break_timer_init(&_timer, &config);
        _music = [[BreakMusic alloc] initWithDefaults:defaults];
    }
    return self;
}

- (void)dealloc
{
    [_tickTimer invalidate];
}

/// Stored minutes as ms, bounded so the product fits uint32_t; the core clamps to its ranges.
static uint32_t BreakMinutesMs(NSInteger minutes)
{
    const NSInteger most = (NSInteger)(UINT32_MAX / BREAK_MINUTE_MS);
    return (uint32_t)MAX(0, MIN(minutes, most)) * BREAK_MINUTE_MS;
}

/// Minutes from the settings; the core clamps them.
- (BreakConfig)configFromDefaults
{
    BreakConfig c;
    c.work_ms = BreakMinutesMs([_defaults integerForKey:kWorkKey]);
    c.break_ms = BreakMinutesMs([_defaults integerForKey:kBreakKey]);
    c.idle_ms = BreakMinutesMs([_defaults integerForKey:kIdleKey]);
    return c;
}

#pragma mark - Lifecycle

- (void)start
{
    if (_started)
        return;
    _started = YES;
    _store = [[BreakStore alloc] initWithDirectory:[BreakStore defaultDirectory]];
    BreakStats stats;
    if ([_store load:&stats])
        break_stats_restore(&_timer, &stats, BreakToday(), (int64_t)time(NULL));
    // The starting tick only records the clocks and the day.
    break_timer_tick(&_timer, BreakAwakeMs(), BreakContinuousMs(), BreakIdleMs(), 0, BreakToday());
    break_stats_snapshot(&_timer, (int64_t)time(NULL), &_saved);
    _lastSaveAwakeMs = BreakAwakeMs();
    [self scheduleTimer];
    [self applyEvents:0];
}

- (void)handleQuit
{
    [_tickTimer invalidate];
    _tickTimer = nil;
    if (_started)
        [self save];
    [self closeNudges];
}

- (void)handleWake
{
    if (_started)
        [self tick];
}

- (BOOL)isBusy
{
    return _timer.phase == BREAK_ON_BREAK;
}

#pragma mark - Engine

/// 1 s while a break runs (its countdown), 5 s otherwise.
- (void)scheduleTimer
{
    NSTimeInterval interval = _timer.phase == BREAK_ON_BREAK ? kBreakTickSeconds : kTickSeconds;
    if (_tickTimer && _tickInterval == interval)
        return;
    [_tickTimer invalidate];
    _tickInterval = interval;
    __weak typeof(self) weakSelf = self;
    _tickTimer = [NSTimer timerWithTimeInterval:interval repeats:YES block:^(NSTimer *timer) {
        (void)timer;
        [weakSelf tick];
    }];
    _tickTimer.tolerance = interval / 10.0;
    [NSRunLoop.mainRunLoop addTimer:_tickTimer forMode:NSRunLoopCommonModes];
}

- (void)tick
{
    uint64_t idle = BreakIdleMs();
    // The hold signals cost a few system calls: read them only when the timer asks.
    unsigned hold = break_timer_needs_hold(&_timer, idle) ? BreakHoldNow() : 0;
    unsigned ev = break_timer_tick(&_timer, BreakAwakeMs(), BreakContinuousMs(), idle, hold, BreakToday());
    [self applyEvents:ev];
}

/// Everything a tick, an action or a config change may have changed.
- (void)applyEvents:(unsigned)ev
{
    if (ev & BREAK_EV_PHASE)
        [self scheduleTimer];
    [self applyBreakScreen:ev];
    if (ev & (BREAK_EV_PHASE | BREAK_EV_TIER))
        [self applyNudges];
    else
        [self refreshNudgeMessage];
    [self saveIfNeeded:ev];
    [self updateStatus];
    // Today's numbers: only while the window shows them.
    if (_sectionView.window.isVisible)
        [self refreshToday];
}

/// Shows the nudge window of the current tier (the tint is the status source).
- (void)applyNudges
{
    if (_timer.tier == BREAK_TIER_BANNER) {
        if (!_banner) {
            __weak typeof(self) weakSelf = self;
            _banner = [[BreakBanner alloc] initWithOnAction:^(BreakAction action) {
                [weakSelf handleAction:action];
            }];
        }
        _nudgeMessage = [self nudgeMessageWithKey:@"break.banner.message"];
        [_banner showWithMessage:_nudgeMessage];
    } else {
        [_banner orderOut:nil];
    }
    if (_timer.tier == BREAK_TIER_OVERLAY) {
        if (!_overlay) {
            __weak typeof(self) weakSelf = self;
            _overlay = [[BreakOverlay alloc] initWithOnAction:^(BreakAction action) {
                [weakSelf handleAction:action];
            }];
        }
        _nudgeMessage = [self nudgeMessageWithKey:@"break.overlay.message"];
        [_overlay showWithMessage:_nudgeMessage];
    } else {
        [_overlay close];
    }
}

/// The streak in the shown nudge's message, updated when its text changes.
- (void)refreshNudgeMessage
{
    if (_timer.tier == BREAK_TIER_BANNER && _banner.visible) {
        NSString *message = [self nudgeMessageWithKey:@"break.banner.message"];
        if (![message isEqualToString:_nudgeMessage]) {
            _nudgeMessage = message;
            [_banner showWithMessage:message];
        }
    } else if (_timer.tier == BREAK_TIER_OVERLAY && _overlay.shown) {
        NSString *message = [self nudgeMessageWithKey:@"break.overlay.message"];
        if (![message isEqualToString:_nudgeMessage]) {
            _nudgeMessage = message;
            _overlay.message = message;
        }
    }
}

- (NSString *)nudgeMessageWithKey:(NSString *)key
{
    return [NSString stringWithFormat:NSLocalizedString(key, nil), BreakDurationText(_timer.streak_ms, NO)];
}

- (void)closeNudges
{
    [_banner orderOut:nil];
    [_overlay close];
    [_screen close];
    _screen = nil;
}

/// Opens the break screen when a break starts, runs its countdown, and closes it: with the
/// "Break done" message when the countdown completed it, at once otherwise.
- (void)applyBreakScreen:(unsigned)ev
{
    if (_timer.phase == BREAK_ON_BREAK) {
        if (!_screen)
            [self openBreakScreen];
        [_screen updateLeftMs:_timer.break_left_ms];
        return;
    }
    if (!_screen)
        return;
    if (ev & BREAK_EV_BREAK)
        [_screen finishThenClose];
    else
        [_screen close];
    _screen = nil;
}

- (void)openBreakScreen
{
    unsigned tip = break_tip_index(_timer.day, _timer.breaks, 6);
    NSString *tipKey = [NSString stringWithFormat:@"break.tip.%u", tip + 1];
    BOOL hasMusic = _music.hasChoice && _music.resolvedURL != nil;
    BOOL playNow = hasMusic && _music.playOnBreak;
    __weak typeof(self) weakSelf = self;
    _screen = [[BreakScreenWindow alloc] initWithLengthMs:_timer.break_len_ms
                                                   tipKey:tipKey
                                               showsMusic:hasMusic && !playNow
                                                    onEnd:^{ [weakSelf endBreakFromScreen]; }
                                                  onMusic:^{ [weakSelf playMusic]; }];
    [_screen show];
    if (playNow)
        [self playMusic];
}

- (void)playMusic
{
    __weak typeof(self) weakSelf = self;
    [_music openWithCompletion:^(BOOL opened) {
        typeof(self) strongSelf = weakSelf;
        if (opened && strongSelf)
            [strongSelf->_screen hideMusicButton];
    }];
}

/// End Break: closes at once (no "Break done" message), counted if it lasted long enough.
- (void)endBreakFromScreen
{
    [_screen close];
    _screen = nil;
    [self applyEvents:break_timer_end_break(&_timer)];
}

- (void)handleAction:(BreakAction)action
{
    unsigned ev = 0;
    switch (action) {
    case BreakActionNow:
        ev = break_timer_start_break(&_timer);
        break;
    case BreakActionSnooze:
        ev = break_timer_snooze(&_timer);
        break;
    case BreakActionSkip:
        ev = break_timer_skip(&_timer);
        break;
    }
    [self applyEvents:ev];
}

- (void)saveIfNeeded:(unsigned)ev
{
    if (!_started)
        return;
    if (ev & (BREAK_EV_BREAK | BREAK_EV_DAY)) {
        [self save];
        return;
    }
    if (BreakAwakeMs() - _lastSaveAwakeMs < kSaveEveryMs)
        return;
    if (_timer.worked_ms == _saved.worked_ms && _timer.streak_ms == _saved.streak_ms &&
        _timer.breaks == _saved.breaks && _timer.day == _saved.day)
        return;
    [self save];
}

- (void)save
{
    break_stats_snapshot(&_timer, (int64_t)time(NULL), &_saved);
    [_store save:&_saved];
    _lastSaveAwakeMs = BreakAwakeMs();
}

#pragma mark - Status

/// "12 min" / "1 h 5 min" for the UI.
static NSString *BreakDurationText(uint64_t ms, BOOL roundUp)
{
    unsigned hours = 0, minutes = 0;
    break_split_minutes(ms, roundUp ? 1 : 0, &hours, &minutes);
    if (hours > 0)
        return [NSString stringWithFormat:NSLocalizedString(@"break.duration.hoursMinutes", nil), (long)hours,
                                          (long)minutes];
    return [NSString stringWithFormat:NSLocalizedString(@"break.duration.minutes", nil), (long)minutes];
}

- (NSString *)heldReason
{
    unsigned hold = _timer.hold;
    if (hold & BREAK_HOLD_MEETING)
        return NSLocalizedString(@"break.held.meeting", nil);
    if (hold & BREAK_HOLD_SHARING)
        return NSLocalizedString(@"break.held.sharing", nil);
    if (hold & BREAK_HOLD_FULLSCREEN)
        return NSLocalizedString(@"break.held.fullscreen", nil);
    return nil;
}

- (NSString *)computeStatusText
{
    switch (_timer.phase) {
    case BREAK_WORKING:
        return [NSString stringWithFormat:NSLocalizedString(@"break.status.next", nil),
                                          BreakDurationText(break_timer_until_due_ms(&_timer), YES)];
    case BREAK_DUE: {
        NSString *reason = [self heldReason];
        if (reason)
            return [NSString stringWithFormat:NSLocalizedString(@"break.status.held", nil), reason];
        return NSLocalizedString(@"break.status.due", nil);
    }
    case BREAK_SNOOZED:
        return [NSString stringWithFormat:NSLocalizedString(@"break.status.snoozed", nil),
                                          BreakDurationText(break_timer_until_due_ms(&_timer), YES)];
    case BREAK_ON_BREAK: {
        char clock[16];
        break_format_clock(_timer.break_left_ms, clock, sizeof(clock));
        return [NSString stringWithFormat:NSLocalizedString(@"break.status.onBreak", nil), @(clock)];
    }
    case BREAK_AWAY:
        return NSLocalizedString(@"break.status.away", nil);
    }
    return @"";
}

/// statusChanged only when the text or the tint changed.
- (void)updateStatus
{
    NSString *text = [self computeStatusText];
    BOOL tinted = _timer.phase == BREAK_DUE;
    if ([text isEqualToString:_statusText] && tinted == _tinted)
        return;
    _statusText = text;
    _tinted = tinted;
    if (_statusLabel && ![_statusLabel.stringValue isEqualToString:text])
        _statusLabel.stringValue = text;
    if (self.statusChanged)
        self.statusChanged();
}

#pragma mark - Status source

- (nullable NSColor *)statusBadgeColor
{
    return _started && _timer.phase == BREAK_DUE ? NSColor.systemOrangeColor : nil;
}

- (nullable NSString *)statusDescription
{
    return _started ? _statusText : nil;
}

#pragma mark - Settings section

- (NSString *)sectionTitle
{
    return NSLocalizedString(@"window.section.break", nil);
}

- (NSImage *)sectionIcon
{
    return [NSImage imageWithSystemSymbolName:@"cup.and.saucer" accessibilityDescription:nil];
}

- (BOOL)sectionFillsWidth
{
    return YES;
}

/// Minutes popup: presets plus a stored value outside them (kept, shown in order).
static NSPopUpButton *BreakMinutesPopup(const int *presets, size_t count, id target, SEL action)
{
    NSPopUpButton *popup = [[NSPopUpButton alloc] initWithFrame:NSZeroRect pullsDown:NO];
    for (size_t i = 0; i < count; i++) {
        [popup addItemWithTitle:BreakDurationText((uint64_t)presets[i] * BREAK_MINUTE_MS, NO)];
        popup.lastItem.tag = presets[i];
    }
    popup.target = target;
    popup.action = action;
    return popup;
}

static void BreakSelectMinutes(NSPopUpButton *popup, NSInteger minutes)
{
    if ([popup indexOfItemWithTag:minutes] < 0) {
        NSInteger at = 0;
        while (at < popup.numberOfItems && [popup itemAtIndex:at].tag < minutes)
            at++;
        [popup insertItemWithTitle:BreakDurationText((uint64_t)minutes * BREAK_MINUTE_MS, NO) atIndex:at];
        [popup itemAtIndex:at].tag = minutes;
    }
    [popup selectItemWithTag:minutes];
}

- (NSView *)sectionView
{
    if (_sectionView)
        return _sectionView;
    static const int kWorkPresets[] = { 20, 25, 30, 45, 50, 60, 90 };
    static const int kLengthPresets[] = { 1, 2, 3, 5, 10, 15 };
    static const int kIdlePresets[] = { 2, 3, 5, 10, 15 };

    NSStackView *stack = TMTSectionStack();
    stack.spacing = 16;
    stack.alignment = NSLayoutAttributeWidth;
    _sectionView = stack;
    _statusLabel = TMTThemeLabel(_statusText ?: @"", 12, NSFontWeightMedium, TMTTheme.accent);
    TMTStackAddFullWidth(stack, TMTThemeSectionHeader(@"cup.and.saucer",
                                                      NSLocalizedString(@"window.section.break", nil),
                                                      _statusLabel));

    _workedLabel = TMTThemeLabel(@"", 13, NSFontWeightMedium, TMTTheme.textPrimary);
    _breaksLabel = TMTThemeLabel(@"", 13, NSFontWeightMedium, TMTTheme.textPrimary);
    TMTStackAddFullWidth(stack, TMTThemeCard(@[
        TMTThemeCardTitle(NSLocalizedString(@"break.today.title", nil)),
        TMTThemeRow(NSLocalizedString(@"break.today.worked", nil), _workedLabel),
        TMTThemeRow(NSLocalizedString(@"break.today.breaks", nil), _breaksLabel),
    ]));

    _workPopup = BreakMinutesPopup(kWorkPresets, sizeof kWorkPresets / sizeof kWorkPresets[0], self,
                                   @selector(selectMinutes:));
    _lengthPopup = BreakMinutesPopup(kLengthPresets, sizeof kLengthPresets / sizeof kLengthPresets[0], self,
                                     @selector(selectMinutes:));
    _idlePopup = BreakMinutesPopup(kIdlePresets, sizeof kIdlePresets / sizeof kIdlePresets[0], self,
                                   @selector(selectMinutes:));
    TMTStackAddFullWidth(stack, TMTThemeCard(@[
        TMTThemeCardTitle(NSLocalizedString(@"break.schedule.title", nil)),
        TMTThemeRow(NSLocalizedString(@"break.schedule.work", nil), _workPopup),
        TMTThemeRow(NSLocalizedString(@"break.schedule.length", nil), _lengthPopup),
        TMTThemeRow(NSLocalizedString(@"break.schedule.idle", nil), _idlePopup),
        TMTThemeNote(NSLocalizedString(@"break.schedule.note", nil)),
    ]));

    _musicBox = [NSButton checkboxWithTitle:NSLocalizedString(@"break.music.enable", nil)
                                     target:self action:@selector(toggleMusic:)];
    _musicLabel = [NSTextField labelWithString:@""];
    _musicLabel.lineBreakMode = NSLineBreakByTruncatingMiddle;
    _musicLabel.textColor = TMTTheme.textSecondary;
    [_musicLabel.widthAnchor constraintLessThanOrEqualToConstant:260].active = YES;
    NSButton *choose = [TMTButton ghostButtonWithTitle:NSLocalizedString(@"break.music.choose", nil)
                                                target:self action:@selector(chooseMusic:)];
    _musicClear = [TMTButton ghostButtonWithTitle:NSLocalizedString(@"break.music.clear", nil)
                                           target:self action:@selector(clearMusic:)];
    NSStackView *musicRow = [NSStackView stackViewWithViews:@[ _musicLabel, choose, _musicClear ]];
    musicRow.orientation = NSUserInterfaceLayoutOrientationHorizontal;
    musicRow.spacing = 8;
    TMTStackAddFullWidth(stack, TMTThemeCard(@[
        TMTThemeCardTitle(NSLocalizedString(@"break.music.title", nil)),
        _musicBox,
        musicRow,
        TMTThemeNote(NSLocalizedString(@"break.music.note", nil)),
    ]));

    NSButton *now = [TMTButton primaryButtonWithTitle:NSLocalizedString(@"break.now", nil)
                                               target:self action:@selector(breakNow:)];
    // Natural width: the section stack would otherwise stretch the button.
    NSStackView *nowRow = [NSStackView stackViewWithViews:@[ now ]];
    TMTStackAddFullWidth(stack, nowRow);

    [self refreshSection];
    return _sectionView;
}

- (void)refreshSection
{
    if (!_statusLabel)
        return;   // section not built yet
    // Called before the window shows the section: count the time since the last tick (up to
    // kTickSeconds) so today's numbers are current when they appear.
    if (_started)
        [self tick];
    _statusLabel.stringValue = _statusText ?: @"";
    [self refreshToday];
    // The values the core runs with (clamped), not the raw stored ones.
    BreakSelectMinutes(_workPopup, (NSInteger)(_timer.cfg.work_ms / BREAK_MINUTE_MS));
    BreakSelectMinutes(_lengthPopup, (NSInteger)(_timer.cfg.break_ms / BREAK_MINUTE_MS));
    BreakSelectMinutes(_idlePopup, (NSInteger)(_timer.cfg.idle_ms / BREAK_MINUTE_MS));
    [self refreshMusic];
}

- (void)refreshToday
{
    if (!_workedLabel)
        return;
    NSString *worked = BreakDurationText(_timer.worked_ms, NO);
    NSString *breaks = [NSString stringWithFormat:@"%u", (unsigned)_timer.breaks];
    if (![_workedLabel.stringValue isEqualToString:worked])
        _workedLabel.stringValue = worked;
    if (![_breaksLabel.stringValue isEqualToString:breaks])
        _breaksLabel.stringValue = breaks;
}

- (void)refreshMusic
{
    if (!_musicBox)
        return;
    _musicBox.state = _music.playOnBreak ? NSControlStateValueOn : NSControlStateValueOff;
    TMTThemeTint(_musicBox);
    NSString *name = _music.displayName;
    if (name)
        _musicLabel.stringValue = name;
    else
        _musicLabel.stringValue = NSLocalizedString(_music.hasChoice ? @"break.music.missing" : @"break.music.none", nil);
    _musicClear.hidden = !_music.hasChoice;
}

#pragma mark - Settings actions

- (void)selectMinutes:(NSPopUpButton *)sender
{
    NSString *key = sender == _workPopup ? kWorkKey : sender == _lengthPopup ? kBreakKey : kIdleKey;
    NSInteger minutes = sender.selectedItem.tag;
    if (minutes <= 0)
        return;
    [_defaults setInteger:minutes forKey:key];
    BreakConfig config = [self configFromDefaults];
    [self applyEvents:break_timer_set_config(&_timer, &config)];
}

- (void)toggleMusic:(id)sender
{
    (void)sender;
    _music.playOnBreak = !_music.playOnBreak;
    [self refreshMusic];
}

- (void)chooseMusic:(id)sender
{
    (void)sender;
    NSOpenPanel *panel = [NSOpenPanel openPanel];
    panel.allowedContentTypes = BreakMusic.allowedTypes;
    panel.allowsMultipleSelection = NO;
    panel.canChooseDirectories = NO;
    panel.canChooseFiles = YES;
    void (^handler)(NSModalResponse) = ^(NSModalResponse result) {
        if (result == NSModalResponseOK && panel.URL)
            [self->_music chooseURL:panel.URL];
        [self refreshMusic];
    };
    NSWindow *window = _sectionView.window;
    if (window)
        [panel beginSheetModalForWindow:window completionHandler:handler];
    else
        [panel beginWithCompletionHandler:handler];
}

- (void)clearMusic:(id)sender
{
    (void)sender;
    [_music clear];
    [self refreshMusic];
}

- (void)breakNow:(id)sender
{
    (void)sender;
    [self applyEvents:break_timer_start_break(&_timer)];
}

@end
