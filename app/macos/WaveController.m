// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import "WaveController.h"

#import <Carbon/Carbon.h>

#import "AppSettings.h"
#import "HotKeyCenter.h"
#import "TMTPrivacy.h"
#import "TMTTheme.h"
#import "WaveOverlay.h"
#import "WaveVisualizerWindow.h"

#include <os/log.h>
#include <string.h>
#include <time.h>

#include "wave_capture.h"
#include "wave_meter.h"
#include "wave_watchdog.h"

static NSString *const kEnabled = @"wave.enabled";
static NSString *const kShortcut = @"wave.shortcut";
static NSString *const kSparkles = @"wave.sparkles";
static NSString *const kMeterHidden = @"wave.meterHidden";   /* mini meter toggled off with its shortcut */
static NSString *const kHudHidden = @"wave.hudHidden";       /* fullscreen corner readouts hidden with H */

/// Global shortcut that opens/closes the fullscreen visualizer. The last entry is "Off"
/// (label NULL, localized at display time).
typedef struct {
    UInt32 key, modifiers;
    const char *label;
} WaveShortcut;

static const WaveShortcut kShortcuts[] = {
    { kVK_ANSI_0, cmdKey | shiftKey, "⌘⇧0" },
    { kVK_ANSI_9, cmdKey | shiftKey, "⌘⇧9" },
    { kVK_ANSI_W, controlKey | optionKey | cmdKey, "⌃⌥⌘W" },
    { 0, 0, NULL },
};
static const NSInteger kShortcutCount = (NSInteger)(sizeof(kShortcuts) / sizeof(kShortcuts[0]));
static const NSInteger kShortcutTagBase = 600;

static const NSTimeInterval kActiveInterval = 1.0 / 25.0;   /* redraw rate while sound plays */
static const NSTimeInterval kIdleInterval = 0.25;           /* poll rate while silent */
static const unsigned kDeniedHintMs = 3000;                  /* silence while output plays → hint */
static const uint64_t kOutputCheckIntervalNs = 2000000000ull; /* throttle wave_capture_output_running() */

/* Same subsystem/category as the capture layer, so one predicate shows both. */
static os_log_t WaveLog(void)
{
    static os_log_t log;
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        NSString *subsystem = NSBundle.mainBundle.bundleIdentifier ?: @"wave";
        log = os_log_create(subsystem.UTF8String, "wave.capture");
    });
    return log;
}

@implementation WaveController {
    NSUserDefaults *_defaults;
    WaveOverlay *_overlay;
    WaveVisualizerWindow *_visualizer;   /* lazily created on first double-click */
    NSScreen *_visualizerScreen;         /* screen _visualizer was created for */
    BOOL _recording;                     /* a Rec recording runs (badge in the visualizer) */
    NSTimer *_timer;
    NSTimeInterval _timerInterval;
    uint64_t _lastTickNs;
    WaveMeter _meter;
    WaveBin _bins[256];
    unsigned char _heights[WAVE_BANDS];
    BOOL _hasHeights;
    BOOL _lastSilent;
    BOOL _showDeniedHint;
    WaveCaptureState _lastState;
    uint64_t _lastOutputCheckNs;   /* throttles wave_capture_output_running() to once per kOutputCheckIntervalNs */
    BOOL _outputRunning;           /* cached result of the last wave_capture_output_running() call */
    BOOL _captureFailed;           /* capture failed (sync in -enable, or async in -tick) */
    BOOL _captureNoData;           /* that failure never heard audio: System Audio permission missing or stale */
    uint64_t _ioAtStart;           /* wave_capture_io_count() when this capture started (it counts per process) */
    BOOL _armed;                   /* Wave is on: hotkeys live; capture runs only while shown */
    WaveWatchdog _watchdog;        /* restarts a capture that stopped delivering (e.g. after sleep) */
    BOOL _restartPending;          /* a restart runs: RUNNING → STOPPED is expected, keep the views */
    NSArray<id> *_wakeObservers;   /* system wake + screens wake */

    NSStackView *_sectionView;
    NSButton *_enableBox;
    NSTextField *_stateLabel;
    NSButton *_settingsButton;
    NSStackView *_settingsRow;     // hides together with _settingsButton
    NSPopUpButton *_shortcutPopup;
    NSButton *_sparklesBox;
    NSButton *_meterBox;
    UInt32 _hotKeyToken;
    UInt32 _meterToken;   /* ⌘⇧8: show/hide the mini meter, while Wave is on */
    BOOL _hotKeyFailed;
}

- (instancetype)initWithDefaults:(NSUserDefaults *)defaults
{
    if ((self = [super init])) {
        _defaults = defaults;
        [_defaults registerDefaults:@{ kEnabled: @NO, kShortcut: @0, kSparkles: @YES, kMeterHidden: @NO }];
        _overlay = [[WaveOverlay alloc] initWithDefaults:defaults];
        __weak typeof(self) weakSelf = self;
        _overlay.onDoubleClick = ^{
            [weakSelf toggleVisualizer];
        };
        wave_meter_init(&_meter);
    }
    return self;
}

#pragma mark - Lifecycle

- (void)start
{
    // The shortcuts live while the app runs, also with Wave off: pressing one turns Wave on.
    if (wave_capture_supported())
        [self registerHotKey];
    if ([_defaults boolForKey:kEnabled])
        [self enable];
}

/// A shortcut while Wave is off turns it on (the same as ticking the box). YES when Wave is on.
- (BOOL)armFromShortcut
{
    if (_armed)
        return YES;
    [_defaults setBool:YES forKey:kEnabled];
    [self enable];
    return _armed;
}

- (void)handleQuit
{
    [self disable];
}

- (void)enable
{
    _captureFailed = NO;
    _captureNoData = NO;
    if (!wave_capture_supported())
        return;
    _armed = YES;
    [self registerHotKey];
    if (!_wakeObservers) {
        /* While capture runs, its audio session keeps the Mac from idle system sleep, so
         * an idle Mac usually only turns the display off: screens-wake is the common case. */
        NSNotificationCenter *center = NSWorkspace.sharedWorkspace.notificationCenter;
        NSMutableArray<id> *observers = [NSMutableArray array];
        __weak typeof(self) weakSelf = self;
        for (NSNotificationName name in @[ NSWorkspaceDidWakeNotification, NSWorkspaceScreensDidWakeNotification ]) {
            [observers addObject:[center addObserverForName:name object:nil queue:NSOperationQueue.mainQueue
                                                 usingBlock:^(NSNotification *note) {
                                                     [weakSelf systemDidWake:note.name];
                                                 }]];
        }
        _wakeObservers = observers;
    }
    [self updateCapture];
}

- (void)disable
{
    _armed = NO;
    for (id observer in _wakeObservers)
        [NSWorkspace.sharedWorkspace.notificationCenter removeObserver:observer];
    _wakeObservers = nil;
    // The shortcuts stay registered: pressing one turns Wave on again (-armFromShortcut).
    [self stopCapture];
    _captureFailed = NO;
    _captureNoData = NO;
    [self refreshSection];
}

/// Capture runs only while Wave is on and something shows it: the mini meter or fullscreen.
- (BOOL)wantsCapture
{
    return _armed && !_captureFailed && (![_defaults boolForKey:kMeterHidden] || _visualizer.isVisible);
}

- (void)updateCapture
{
    if ([self wantsCapture])
        [self startCapture];
    else
        [self stopCapture];
    [self refreshSection];
}

/// Starts the system-audio tap and the tick timer (_timer != nil marks "capturing").
/// Callers gate on -wantsCapture (or are about to show fullscreen). No-op while capturing.
- (void)startCapture
{
    if (_timer)
        return;
    if (wave_capture_start() != 0) {
        /* Synchronous failure: no timer/overlay was shown (or a stale one is torn down
         * below); _captureFailed makes -refreshSection show the failed message even
         * though wave_capture_state() may still report the previous (non-FAILED) state. */
        _captureFailed = YES;
        [self teardownCaptureUI];
        [self refreshSection];
        return;
    }
    _ioAtStart = wave_capture_io_count();
    [self showMeterIfAllowed];
    wave_meter_init(&_meter);
    wave_watchdog_reset(&_watchdog);
    _restartPending = NO;
    _hasHeights = NO;
    _showDeniedHint = NO;
    _lastOutputCheckNs = 0;
    _outputRunning = NO;
    _lastTickNs = clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
    [self tick];
    [self scheduleTimer:kIdleInterval];
    [self refreshSection];
}

/// The Mac or its displays woke: a capture that ran across the sleep can come back
/// delivering nothing or only silence, and only a full reset brings it back.
- (void)systemDidWake:(NSNotificationName)name
{
    if (!_timer || _restartPending)
        return;   /* nothing is capturing, or a system wake's twin notification already restarted it */
    os_log(WaveLog(), "%{public}@: restart capture", name);
    /* A fresh budget per wake; wakes are rare, so this cannot loop. */
    wave_watchdog_reset(&_watchdog);
    [self restartCapture];
}

/// Full reset of a running capture (OS objects, queued data, meter); keeps the timer,
/// the mini meter and the fullscreen view.
- (void)restartCapture
{
    wave_capture_restart();
    _restartPending = YES;
    wave_meter_init(&_meter);
    _lastState = WAVE_CAPTURE_STOPPED;
    _hasHeights = NO;
    _lastOutputCheckNs = 0;
    _outputRunning = NO;
    _showDeniedHint = NO;
}

/// Stops the tap and the timer. Skipping wave_capture_stop() without a timer is safe: it is a
/// no-op when capture is not wanted, a failed wave_capture_start() never marks capture wanted,
/// and the async failure path in -tick already stopped it.
- (void)stopCapture
{
    if (!_timer)
        return;
    [self teardownCaptureUI];
    wave_capture_stop();
    _lastState = WAVE_CAPTURE_STOPPED;
}

/// Stops the timer and hides the overlay without touching the wave.enabled default, so
/// the settings section can keep showing a failure message while the checkbox stays on.
/// Safe to call when the timer is already nil / the overlay already hidden.
- (void)teardownCaptureUI
{
    [_timer invalidate];
    _timer = nil;
    _timerInterval = 0;
    [_overlay hide];
    if (_visualizer.isVisible) {
        [_visualizer hide];
        if (self.onVisualizerClosed)   // e.g. stops a recording of it (not visualizerDidClose: no meter now)
            self.onVisualizerClosed();
    }
    _hasHeights = NO;   /* first tick after the next -show always pushes fresh heights */
    _showDeniedHint = NO;
}

#pragma mark - Mini meter

/// The floating mini meter, unless the user hid it (⌘⇧8) or fullscreen is up.
- (void)showMeterIfAllowed
{
    if ([_defaults boolForKey:kMeterHidden] || _visualizer.isVisible)
        [_overlay hide];
    else
        [_overlay show];
}

- (void)toggleMeter
{
    BOOL wasArmed = _armed;
    if (![self armFromShortcut])
        return;
    if (!wasArmed) {
        // Turned on by this press: show the meter (enable already started capture for it).
        [_defaults setBool:NO forKey:kMeterHidden];
        [self updateCapture];
        if (_timer)
            [self showMeterIfAllowed];
        return;
    }
    if (_captureFailed) {
        // Nothing shows while failed: the press means "show it", never a silent no-op.
        [self recoverFailedCapture];
        [_defaults setBool:NO forKey:kMeterHidden];
    } else {
        [_defaults setBool:![_defaults boolForKey:kMeterHidden] forKey:kMeterHidden];
    }
    [self updateCapture];
    if (_timer)
        [self showMeterIfAllowed];
}

/// A shortcut or the meter switch while capture has failed. After the first ask, a failure that
/// heard nothing is a missing (or stale) System Audio permission: say so, with a button to its
/// page. Then clear the failure so the caller starts capture again (the retry also lets macOS
/// show its own prompt the first time).
- (void)recoverFailedCapture
{
    if (!_captureFailed)
        return;
    if (_captureNoData && !TMTPrivacyFirstAsk(@"AudioCapture")) {
        NSString *app = TMTAppDisplayName();
        TMTPrivacyAlert([NSString stringWithFormat:NSLocalizedString(@"alert.wave.audio.title", nil), app],
                        [NSString stringWithFormat:NSLocalizedString(@"alert.wave.audio.message", nil), app],
                        app, TMTPrivacyPaneSystemAudio);
    }
    _captureFailed = NO;
    _captureNoData = NO;
    wave_watchdog_reset(&_watchdog);
}

- (void)toggleMeterFromSettings:(id)sender
{
    (void)sender;
    [_defaults setBool:![_defaults boolForKey:kMeterHidden] forKey:kMeterHidden];
    if (_armed) {
        if (![_defaults boolForKey:kMeterHidden])
            [self recoverFailedCapture];   // turning the meter on retries a failed capture
        [self updateCapture];
        if (_timer)
            [self showMeterIfAllowed];
    }
    [self refreshSection];
}

#pragma mark - Hotkey

- (NSInteger)shortcutIndex
{
    NSInteger value = [_defaults integerForKey:kShortcut];
    return value >= 0 && value < kShortcutCount ? value : 0;
}

- (void)unregisterHotKey
{
    if (_hotKeyToken)
        [HotKeyCenter.shared unregisterToken:_hotKeyToken];
    _hotKeyToken = 0;
    _hotKeyFailed = NO;
}

- (void)registerHotKey
{
    [self unregisterHotKey];
    if (!_meterToken) {
        __weak typeof(self) weakMeterSelf = self;
        _meterToken = [HotKeyCenter.shared registerKeyCode:kVK_ANSI_8 carbonModifiers:cmdKey | shiftKey
                                                   handler:^{ [weakMeterSelf toggleMeter]; }];
    }
    const WaveShortcut *s = &kShortcuts[[self shortcutIndex]];
    if (!s->label)
        return;   /* Off */
    __weak typeof(self) weakSelf = self;
    _hotKeyToken = [HotKeyCenter.shared registerKeyCode:s->key carbonModifiers:s->modifiers
                                                handler:^{ [weakSelf toggleVisualizer]; }];
    if (_hotKeyToken)
        return;
    _hotKeyFailed = YES;
    NSString *label = @(s->label);   // UTF-8 label: never %s
    // Asynchronous: this can run during app launch, and a modal alert must not block startup.
    dispatch_async(dispatch_get_main_queue(), ^{
        NSAlert *alert = [[NSAlert alloc] init];
        alert.messageText = NSLocalizedString(@"alert.wave.hotkey.title", nil);
        alert.informativeText = [NSString stringWithFormat:NSLocalizedString(@"alert.wave.hotkey.message", nil), label];
        [alert addButtonWithTitle:NSLocalizedString(@"alert.ok", nil)];
        [NSApp activateIgnoringOtherApps:YES];
        [alert runModal];
    });
}

#pragma mark - Visualizer

/// Double-click on the overlay or the global shortcut: ignored unless Wave is on. A failed capture
/// is retried (with the permission alert when it heard nothing). Starts capture if paused, then
/// toggles it.
- (void)toggleVisualizer
{
    if (![self armFromShortcut])
        return;
    [self recoverFailedCapture];

    if (_visualizer.isVisible) {
        [_visualizer hide];
        [self visualizerDidClose];
        return;
    }

    NSScreen *screen = _overlay.currentScreen ?: NSScreen.mainScreen;
    if (_visualizer && screen != _visualizerScreen) {
        /* The overlay may have been dragged to another display since the visualizer was
         * created; rebuild it so it opens on the overlay's current screen. */
        _visualizer = nil;
    }
    if (!_visualizer) {
        _visualizer = [[WaveVisualizerWindow alloc] initWithScreen:screen];
        _visualizerScreen = screen;
        __weak typeof(self) weakSelf = self;
        _visualizer.onClose = ^{
            /* The visualizer already hid itself (Esc / double-click). */
            [weakSelf visualizerDidClose];
        };
    }
    __weak typeof(self) weakSelf = self;
    _visualizer.onRecordKey = self.onRecordScreen ? ^(NSScreen *recordScreen) {
        typeof(self) strongSelf = weakSelf;
        if (!strongSelf.onRecordScreen)
            return;
        WaveVisualizerWindow *visualizer = strongSelf->_visualizer;
        NSArray<NSNumber *> *exclude = @[];
        if (!strongSelf->_recording) {
            // Badge up before the recording starts so its window can be excluded by id
            // (sharingType none alone is not honoured by every macOS capture path).
            [visualizer setRecording:YES];
            NSInteger badge = visualizer.recordingBadgeWindowNumber;
            if (badge > 0)
                exclude = @[ @(badge) ];
        }
        // Rec runs in its own app and replies later through -setRecording:; the caller takes
        // the early badge down again if nothing starts (permission refused, Rec missing).
        strongSelf.onRecordScreen(recordScreen, exclude);
    } : nil;
    _visualizer.sparklesEnabled = [_defaults boolForKey:kSparkles];
    _visualizer.hudHidden = [_defaults boolForKey:kHudHidden];
    NSUserDefaults *defaults = _defaults;
    _visualizer.onHudHiddenChanged = ^(BOOL hidden) {
        [defaults setBool:hidden forKey:kHudHidden];
    };
    if (!_timer) {
        /* Paused (meter hidden): start capture for fullscreen. Start is async, so the first
         * frames are flat until the tap delivers audio. */
        [self startCapture];
        if (_captureFailed)
            return;
    }
    [_visualizer show];
    [_visualizer setRecording:_recording];
    [_overlay hide];   // the mini meter would sit on top of the fullscreen view
}

/// Fullscreen closed (any path): bring the mini meter back if Wave still runs.
- (void)visualizerDidClose
{
    if (_timer)
        [self showMeterIfAllowed];
    if (self.onVisualizerClosed)
        self.onVisualizerClosed();
    [self updateCapture];   /* meter hidden: nothing shows Wave any more, stop listening */
}

- (void)setRecording:(BOOL)recording
{
    _recording = recording;
    [_visualizer setRecording:recording && _visualizer.isVisible];
}

- (NSArray<NSNumber *> *)pickableWindowIDs
{
    NSInteger number = _visualizer.visualizerWindowNumber;
    return number > 0 ? @[ @(number) ] : @[];
}

- (void)scheduleTimer:(NSTimeInterval)interval
{
    if (_timer && _timerInterval == interval)
        return;
    [_timer invalidate];
    _timerInterval = interval;
    _timer = [NSTimer timerWithTimeInterval:interval target:self selector:@selector(tick)
                                    userInfo:nil repeats:YES];
    _timer.tolerance = interval * 0.2;
    /* Common modes: keep redrawing while a menu is open (default mode alone pauses timers then). */
    [NSRunLoop.mainRunLoop addTimer:_timer forMode:NSRunLoopCommonModes];
}

#pragma mark - Drawing

- (void)tick
{
    uint64_t now = clock_gettime_nsec_np(CLOCK_UPTIME_RAW);   /* monotonic */
    unsigned elapsedMs = (unsigned)((now - _lastTickNs) / 1000000ull);
    _lastTickNs = now;

    size_t n = wave_capture_read(_bins, sizeof _bins / sizeof _bins[0]);
    wave_meter_tick(&_meter, _bins, n, elapsedMs);

    WaveWatchdogInput watch = {
        .running = wave_capture_state() == WAVE_CAPTURE_RUNNING,
        .io_count = wave_capture_io_count(),
        .bins = n,
        .silent = wave_meter_is_silent(&_meter),
        .output_running = _outputRunning,
        .now_ns = now,
    };
    WaveWatchdogAction action = wave_watchdog_tick(&_watchdog, &watch);
    if (action == WAVE_WD_RESTART) {
        os_log(WaveLog(), "capture not delivering: restart (stall restarts %u, silence restart %d)",
               _watchdog.restarts, _watchdog.silent_restarted);
        [self restartCapture];
        return;
    }
    if (action == WAVE_WD_GIVE_UP) {
        /* Same path as an asynchronous FAILED: stop, keep wave.enabled, show the message. */
        os_log_error(WaveLog(), "capture did not recover: giving up");
        _captureFailed = YES;
        _captureNoData = wave_capture_io_count() == _ioAtStart;   /* nothing heard since this start */
        [self teardownCaptureUI];
        wave_capture_stop();
        [self refreshSection];
        return;
    }

    if (_visualizer.isVisible)
        [_visualizer tickWithElapsedMs:elapsedMs];

    WaveCaptureState state = wave_capture_state();   /* start is async: FAILED shows up here */
    if (state != _lastState) {
        BOOL wasRunning = _lastState == WAVE_CAPTURE_RUNNING;
        _lastState = state;
        BOOL restarting = _restartPending;
        if (state == WAVE_CAPTURE_RUNNING || state == WAVE_CAPTURE_FAILED)
            _restartPending = NO;
        if (state == WAVE_CAPTURE_FAILED) {
            /* Capture died asynchronously: stop the timer and hide the overlay (and the
             * fullscreen visualizer, firing onVisualizerClosed) so a flat/frozen view doesn't
             * linger, but leave wave.enabled on so the settings section keeps showing the
             * failure (toggling off then on retries cleanly). Handled before the hide path
             * below so a failure never goes through -updateCapture and reads as "paused".
             * Latch _captureFailed before wave_capture_stop(), which asynchronously moves
             * state to STOPPED — a later -refreshSection (e.g. the section built lazily
             * when the window opens) must not re-read a live, already-stale state. */
            _captureFailed = YES;
            _captureNoData = wave_capture_io_count() == _ioAtStart;   /* nothing heard since this start */
            [self teardownCaptureUI];
            wave_capture_stop();
            [self refreshSection];
            return;
        }
        if (wasRunning && state != WAVE_CAPTURE_RUNNING && !restarting && _visualizer.isVisible) {
            /* Capture stopped being usable while the fullscreen visualizer was up: hide it so
             * it doesn't keep showing a frozen/stale spectrum. */
            [_visualizer hide];
            [self visualizerDidClose];
            if (!_timer)
                return;   /* capture stopped (meter hidden): don't reschedule the timer below */
        }
        [self refreshSection];
    }

    /* While the fullscreen visualizer is showing, force the fast/active tick rate even if
     * the meter itself is silent: at the idle rate (0.25s) the sample ring (8192 frames)
     * overflows well before the next tick at 48kHz, and the visualizer's camera orbit stutters. */
    BOOL silent = wave_meter_is_silent(&_meter);
    BOOL needsActive = !silent || _visualizer.isVisible;
    [self scheduleTimer:needsActive ? kActiveInterval : kIdleInterval];

    /* wave_capture_output_running() makes several HAL IPC calls; only re-check it at most
     * every kOutputCheckIntervalNs while we're already past the hint threshold, instead of
     * every tick (which could otherwise run for hours during long silences). Also gate on
     * _lastState == RUNNING first: while capture is still starting (state STOPPED during
     * the first AudioDeviceStart / TCC prompt) there are no bins yet, so "silent" is
     * meaningless and the hint (and the HAL call behind it) must not fire. */
    BOOL hint = NO;
    if (_lastState == WAVE_CAPTURE_RUNNING && silent && wave_meter_silent_ms(&_meter) >= kDeniedHintMs) {
        if (now - _lastOutputCheckNs >= kOutputCheckIntervalNs) {
            _outputRunning = wave_capture_output_running() != 0;
            _lastOutputCheckNs = now;
        }
        hint = _outputRunning;
    }
    if (hint != _showDeniedHint) {
        _showDeniedHint = hint;
        [self refreshSection];
    }

    unsigned char heights[WAVE_BANDS];
    wave_meter_heights(&_meter, WaveOverlay.maxBarHeight, heights);
    BOOL unchanged = _hasHeights && silent == _lastSilent && memcmp(heights, _heights, sizeof heights) == 0;
    if (unchanged)
        return;   /* nothing changed: skip the redraw (stays flat and dim while silent) */
    memcpy(_heights, heights, sizeof heights);
    _lastSilent = silent;
    _hasHeights = YES;
    [_overlay setHeights:heights silent:silent];
}

#pragma mark - Settings section

- (NSString *)sectionTitle
{
    return NSLocalizedString(@"window.section.wave", nil);
}

- (NSImage *)sectionIcon
{
    return [NSImage imageWithSystemSymbolName:@"waveform" accessibilityDescription:nil];
}

- (BOOL)sectionFillsWidth
{
    return YES;
}

- (NSView *)sectionView
{
    if (_sectionView)
        return _sectionView;
    NSStackView *stack = TMTSectionStack();
    stack.spacing = 16;
    stack.alignment = NSLayoutAttributeWidth;
    _sectionView = stack;

    _enableBox = [NSButton checkboxWithTitle:NSLocalizedString(@"menu.wave.enable", nil)
                                      target:self action:@selector(toggleEnabled:)];
    _stateLabel = TMTThemeNote(@"");
    _settingsButton = [TMTButton ghostButtonWithTitle:NSLocalizedString(@"menu.wave.openSettings", nil)
                                               target:self action:@selector(openPrivacySettings:)];
    // Natural width: the card stack would otherwise stretch the button.
    _settingsRow = [NSStackView stackViewWithViews:@[ _settingsButton ]];

    _shortcutPopup = [[NSPopUpButton alloc] initWithFrame:NSZeroRect pullsDown:NO];
    for (NSInteger i = 0; i < kShortcutCount; i++) {
        [_shortcutPopup addItemWithTitle:kShortcuts[i].label ? @(kShortcuts[i].label)
                                                             : NSLocalizedString(@"menu.wave.shortcut.off", nil)];
        _shortcutPopup.lastItem.tag = kShortcutTagBase + i;
    }
    _shortcutPopup.target = self;
    _shortcutPopup.action = @selector(selectShortcut:);

    _sparklesBox = [NSButton checkboxWithTitle:NSLocalizedString(@"menu.wave.sparkles", nil)
                                        target:self action:@selector(toggleSparkles:)];
    _meterBox = [NSButton checkboxWithTitle:NSLocalizedString(@"menu.wave.meter", nil)
                                     target:self action:@selector(toggleMeterFromSettings:)];

    TMTStackAddFullWidth(stack, TMTThemeSectionHeader(@"waveform", NSLocalizedString(@"window.section.wave", nil), nil));
    TMTStackAddFullWidth(stack, TMTThemeCard(@[
        _enableBox, TMTThemeNote(NSLocalizedString(@"menu.wave.note", nil)), _stateLabel, _settingsRow,
    ]));
    TMTStackAddFullWidth(stack, TMTThemeCard(@[
        TMTThemeRow(NSLocalizedString(@"menu.wave.shortcut", nil), _shortcutPopup), _sparklesBox, _meterBox,
    ]));

    [self refreshSection];
    return _sectionView;
}

- (void)refreshSection
{
    if (!_enableBox)
        return;   // section not built yet
    BOOL supported = wave_capture_supported() != 0;
    BOOL enabled = [_defaults boolForKey:kEnabled];
    _enableBox.enabled = supported;
    _enableBox.state = supported && enabled ? NSControlStateValueOn : NSControlStateValueOff;

    NSString *state = nil;
    if (!supported)
        state = NSLocalizedString(@"menu.wave.unsupported", nil);
    else if (enabled && _captureFailed && _captureNoData)
        state = [NSString stringWithFormat:NSLocalizedString(@"menu.wave.noAudio", nil), TMTAppDisplayName()];
    else if (enabled && _captureFailed)
        state = NSLocalizedString(@"menu.wave.failed", nil);
    else if (enabled && _showDeniedHint)
        state = [NSString stringWithFormat:NSLocalizedString(@"menu.wave.permissionHint", nil), TMTAppDisplayName()];
    else if (enabled && !_timer)   /* enabled == _armed after -enable/-disable */
        state = NSLocalizedString(@"menu.wave.paused", nil);
    _stateLabel.stringValue = state ?: @"";
    _stateLabel.hidden = state == nil;
    _settingsRow.hidden = !(enabled && (_showDeniedHint || (_captureFailed && _captureNoData)));
    _shortcutPopup.enabled = supported;   // the shortcut also turns Wave on
    _sparklesBox.enabled = supported && enabled;
    _sparklesBox.state = [_defaults boolForKey:kSparkles] ? NSControlStateValueOn : NSControlStateValueOff;
    _meterBox.enabled = supported && enabled;
    _meterBox.state = [_defaults boolForKey:kMeterHidden] ? NSControlStateValueOff : NSControlStateValueOn;
    for (NSButton *box in @[ _enableBox, _sparklesBox, _meterBox ])
        TMTThemeTint(box);   // after `enabled` is set, so disabled titles dim
    // A shortcut that failed to register (taken by another app) shows no selection.
    if (_hotKeyFailed)
        [_shortcutPopup selectItem:nil];
    else
        [_shortcutPopup selectItemWithTag:kShortcutTagBase + [self shortcutIndex]];
}

- (void)selectShortcut:(NSPopUpButton *)sender
{
    [_defaults setInteger:sender.selectedTag - kShortcutTagBase forKey:kShortcut];
    if (wave_capture_supported())   /* live even with Wave off: the shortcut turns it on */
        [self registerHotKey];
    [self refreshSection];
}

- (void)toggleEnabled:(id)sender
{
    (void)sender;
    BOOL enabled = ![_defaults boolForKey:kEnabled];
    [_defaults setBool:enabled forKey:kEnabled];
    if (enabled)
        [self enable];
    else
        [self disable];
}

- (void)toggleSparkles:(id)sender
{
    (void)sender;
    BOOL on = ![_defaults boolForKey:kSparkles];
    [_defaults setBool:on forKey:kSparkles];
    _visualizer.sparklesEnabled = on;   /* applies live if the visualizer is open */
    [self refreshSection];
}

- (void)openPrivacySettings:(id)sender
{
    (void)sender;
    TMTPrivacyOpenPane(TMTPrivacyPaneSystemAudio);
}

@end
