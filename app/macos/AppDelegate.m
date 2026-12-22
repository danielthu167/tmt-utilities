// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import "AppDelegate.h"

#import "tmt_product.h"
#import "AppSettings.h"
#import "AppStatusItem.h"
#import "MainWindowController.h"
#import "ModuleStatusItem.h"
#import "HubLink.h"
#import "TMTAppPeers.h"
#import "TMTLanguage.h"
#import "TMTPrivacy.h"

#include <string.h>
#include "hub_catalog.h"
#import "HubDefaults.h"
#import "LaunchAtLogin.h"
#if TMT_IS_HUB
#import "HubAppsSection.h"
#import "HubRemote.h"
#import "HubReset.h"
#else
#import "LegacyMigration.h"
#endif
#if TMT_WITH_PULSE
#import "PulseStatusController.h"
#endif
#if TMT_WITH_CLIP
#import "ClipController.h"
#endif
#if TMT_WITH_SNAP
#import "SnapController.h"
#endif
#if TMT_WITH_REC
#import "RecController.h"
#import "RecWaveLink.h"
#endif
#if TMT_WITH_MIC
#import "MicController.h"
#endif
#if TMT_WITH_CAM
#import "CamController.h"
#endif
#if TMT_WITH_WAVE
#import "WaveController.h"
#import "WaveRecLink.h"
#endif
#if TMT_WITH_SWEEP
#import "SweepController.h"
#endif
#if TMT_WITH_TERM
#import "TermController.h"
#endif
#if TMT_WITH_BREAK
#import "BreakController.h"
#endif
#if TMT_WITH_CAL
#import "CalController.h"
#endif

// The product profile (TMT_PRODUCT, cmake/products.cmake) decides which modules exist;
// this is the only file that knows more than one of them.
@implementation AppDelegate {
    AppSettings *_settings;
    NSArray<id<TMTSettingsSection>> *_modules;   // registry, sidebar order
    AppStatusItem *_statusItem;           // Hub only
    TMTModuleStatusItem *_moduleItem;     // module apps (not Pulse)
    TMTHubLink *_hubLink;                 // module apps: the Hub channel
#if TMT_IS_HUB
    TMTHubRemote *_remote;                // Hub: the module apps' side of the channel
#endif
#if TMT_WITH_PULSE
    PulseStatusController *_pulse;
#endif
#if TMT_WITH_WAVE
    TMTWaveRecLink *_waveRecLink;         // Wave -> TMT Rec (R key)
#endif
#if TMT_WITH_REC
    TMTRecWaveLink *_recWaveLink;         // TMT Wave -> Rec
#endif
#if TMT_WITH_SNAP
    SnapController *_snap;
    NSMutableArray<NSURL *> *_pendingURLs;   // opened before startApp ran
#endif
    MainWindowController *_window;
    NSArray<NSRunningApplication *> *_waitingFor;   // older copies still quitting at launch
    BOOL _started;
}

static void *const kOlderCopyContext = (void *)&kOlderCopyContext;
static const int64_t kOlderCopyWaitSec = 10;


/// Sends a lifecycle message to every module that implements it.
static void TMTSend(NSArray *modules, SEL selector)
{
    for (id module in modules)
        if ([module respondsToSelector:selector])
            ((void (*)(id, SEL))[module methodForSelector:selector])(module, selector);
}

/// A copy started while an older one of this app is still quitting (language restart, update)
/// would lose its global hotkeys: they are exclusive and the old copy still holds them. So
/// startup waits for older copies to exit, at most kOlderCopyWaitSec.
- (void)applicationDidFinishLaunching:(NSNotification *)notification
{
    (void)notification;
    NSString *bundleId = NSBundle.mainBundle.bundleIdentifier;
    pid_t own = NSProcessInfo.processInfo.processIdentifier;
    NSMutableArray<NSRunningApplication *> *older = [NSMutableArray array];
    for (NSRunningApplication *app in bundleId ? [NSRunningApplication runningApplicationsWithBundleIdentifier:bundleId] : @[])
        if (app.processIdentifier != own && !app.terminated)
            [older addObject:app];
    if (older.count == 0) {
        [self startApp];
        return;
    }
    _waitingFor = [older copy];
    for (NSRunningApplication *app in _waitingFor)
        [app addObserver:self forKeyPath:@"terminated" options:0 context:kOlderCopyContext];
    [self startIfOlderCopiesExited];   // one may have exited before its observer was added
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, kOlderCopyWaitSec * NSEC_PER_SEC), dispatch_get_main_queue(), ^{
        [self finishWaiting];   // still there: start anyway, modules report taken shortcuts
    });
}

- (void)observeValueForKeyPath:(NSString *)keyPath
                      ofObject:(id)object
                        change:(NSDictionary<NSKeyValueChangeKey, id> *)change
                       context:(void *)context
{
    if (context != kOlderCopyContext) {
        [super observeValueForKeyPath:keyPath ofObject:object change:change context:context];
        return;
    }
    dispatch_async(dispatch_get_main_queue(), ^{ [self startIfOlderCopiesExited]; });
}

- (void)startIfOlderCopiesExited
{
    for (NSRunningApplication *app in _waitingFor)
        if (!app.terminated)
            return;
    [self finishWaiting];
}

/// Runs startApp exactly once, whether the older copies exited or the wait timed out.
- (void)finishWaiting
{
    if (_started)
        return;
    for (NSRunningApplication *app in _waitingFor)
        [app removeObserver:self forKeyPath:@"terminated" context:kOlderCopyContext];
    _waitingFor = nil;
    [self startApp];
}

- (void)startApp
{
    if (_started)
        return;
    _started = YES;
    NSUserDefaults *defaults = NSUserDefaults.standardUserDefaults;
#if !TMT_IS_HUB
    // Before any module reads its settings.
    [TMTLegacyMigration runForAppId:@(TMT_PRODUCT_ID) defaults:defaults];
    const HubAppDefaults *appDef = hub_defaults_app(HubDefaultsShared(), TMT_PRODUCT_ID);
    BOOL defaultIcon = appDef ? (appDef->show_icon != 0) : (hub_app_icon_default(TMT_PRODUCT_ID) != 0);
    [defaults registerDefaults:@{ TMTHubMenuBarIconKey: @(defaultIcon) }];
    BOOL menuBarIcon = [defaults boolForKey:TMTHubMenuBarIconKey];
#endif
    // Module apps use their own per-app value; the Hub (not in the catalog) keeps the common one.
    // Beta never registers: it cannot run side by side with the prod app.
    const HubAppDefaults *ownDef = hub_defaults_app(HubDefaultsShared(), TMT_PRODUCT_ID);
    if (!TMTPeerBetaChannel() &&
        (ownDef ? ownDef->launch_at_login : HubDefaultsShared()->launch_at_login)) {
        static NSString *const kFirstRunKey = @"tmt.firstRunDone";
        if (![defaults boolForKey:kFirstRunKey]) {
            [defaults setBool:YES forKey:kFirstRunKey];
            [LaunchAtLogin setEnabled:YES error:NULL];
        }
    }
    _settings = [[AppSettings alloc] initWithDefaults:defaults];
    NSMutableArray<id<TMTSettingsSection>> *modules = [NSMutableArray array];
    id micSlot = NSNull.null, camSlot = NSNull.null, breakSlot = NSNull.null,
       calSlot = NSNull.null;

#if TMT_WITH_PULSE
    _pulse = [[PulseStatusController alloc] initWithSettings:_settings];
    _pulse.menuBarVisible = menuBarIcon;   // before -start: a hidden Pulse never flashes
    [modules addObject:_pulse];
#endif
#if TMT_WITH_CLIP
    [modules addObject:[[ClipController alloc] initWithDefaults:defaults]];
#endif
#if TMT_WITH_SNAP
    SnapController *snap = [[SnapController alloc] initWithDefaults:defaults];
    _snap = snap;
    [modules addObject:snap];
#endif
#if TMT_WITH_REC
    RecController *rec = [[RecController alloc] initWithDefaults:defaults];
    [modules addObject:rec];
#endif
#if TMT_WITH_MIC
    micSlot = [[MicController alloc] initWithDefaults:defaults];
    [modules addObject:micSlot];
#endif
#if TMT_WITH_CAM
    camSlot = [[CamController alloc] initWithDefaults:defaults];
    [modules addObject:camSlot];
#endif
#if TMT_WITH_WAVE
    WaveController *wave = [[WaveController alloc] initWithDefaults:defaults];
    [modules addObject:wave];
#endif
#if TMT_WITH_SWEEP
    [modules addObject:[[SweepController alloc] init]];
#endif
#if TMT_WITH_TERM
    [modules addObject:[[TermController alloc] initWithDefaults:defaults]];
#endif
#if TMT_WITH_BREAK
    breakSlot = [[BreakController alloc] initWithDefaults:defaults];
    [modules addObject:breakSlot];
#endif
#if TMT_WITH_CAL
    calSlot = [[CalController alloc] initWithDefaults:defaults];
    [modules addObject:calSlot];
#endif
    _modules = [modules copy];
    TMTSend(_modules, @selector(start));
    // A language restart waits until no module is in the middle of something.
    NSArray *busyModules = _modules;
    TMTLanguage.busy = ^BOOL {
        SEL isBusy = NSSelectorFromString(@"isBusy");
        for (id module in busyModules)
            if ([module respondsToSelector:isBusy] &&
                ((BOOL (*)(id, SEL))[module methodForSelector:isBusy])(module, isBusy))
                return YES;
        return NO;
    };

    // Features that span two module apps (each module is its own app now).
#if TMT_WITH_WAVE
    // Wave's fullscreen R key records that screen through TMT Rec.
    _waveRecLink = [[TMTWaveRecLink alloc] initWithWave:wave];
#endif
#if TMT_WITH_REC
    // Before the Hub link below announces Rec: a cold-launched Rec gets Wave's request then.
    _recWaveLink = [[TMTRecWaveLink alloc] initWithRec:rec];
#endif
#if TMT_WITH_SNAP
    // Snap window pick sees TMT Wave's fullscreen view despite its screen-saver level.
    snap.pickableWindowIDs = ^NSArray<NSNumber *> *{ return TMTPeerFullscreenWindowIDs(@"wave"); };
#endif

    TMTGeneralSection *general = [[TMTGeneralSection alloc] init];
    NSMutableArray<id<TMTSettingsSection>> *sections = [NSMutableArray arrayWithObject:general];
    [sections addObjectsFromArray:_modules];
#if TMT_IS_HUB
    _remote = [[TMTHubRemote alloc] init];
    general.remote = _remote;
    [sections addObject:[[HubAppsSection alloc] initWithRemote:_remote]];
#endif
    [sections addObject:[[TMTAboutSection alloc] init]];
    _window = [[MainWindowController alloc] initWithSections:sections];
    __weak MainWindowController *weakWindow = _window;
#if TMT_WITH_CAL
    // The calendar's gear opens this window on the Cal section.
    CalController *cal = calSlot;
    __weak CalController *weakCal = cal;
    cal.openWindow = ^{
        CalController *strongCal = weakCal;
        if (strongCal)
            [weakWindow showSection:strongCal];
    };
#endif
#if TMT_IS_HUB
    // The robot is the Hub's own icon; its mouth/antenna show the Mic/Cam apps' state
    // (the Hub has no modules: micSlot/camSlot stay empty here).
    (void)micSlot;
    (void)camSlot;
    (void)breakSlot;
    (void)calSlot;
    _statusItem = [[AppStatusItem alloc] initWithSources:@[ _remote.micSource, _remote.camSource ]
                                                 onClick:^{ [weakWindow showWindowAndActivate]; }];
#else
    // A module app shows a small icon of its own (Pulse has its metrics item instead).
    // Products: keep in sync with TMT_ALL_MODULES in cmake/products.cmake. Title keys are the
    // modules' own localized section titles.
    static const struct { const char *product, *symbol, *titleKey; } kModuleIcons[] = {
        {"clip", "doc.on.clipboard", "window.section.clip"},
        {"snap", "camera.viewfinder", "window.section.snap"},
        {"rec", "record.circle", "window.section.rec"},
        {"mic", "mic.fill", "window.section.mic"},
        {"cam", "video.fill", "window.section.cam"},
        {"wave", "waveform", "window.section.wave"},
        {"sweep", "trash", "sweep.section"},
        {"term", "terminal", "window.section.term"},
        {"break", "cup.and.saucer", "window.section.break"},
        {"cal", "calendar", "window.section.cal"},
    };
    for (size_t i = 0; i < sizeof kModuleIcons / sizeof kModuleIcons[0]; i++) {
        if (strcmp(kModuleIcons[i].product, TMT_PRODUCT_ID) != 0)
            continue;
        id source = [micSlot conformsToProtocol:@protocol(TMTStatusSource)] ? micSlot
                  : [camSlot conformsToProtocol:@protocol(TMTStatusSource)] ? camSlot
                  : [breakSlot conformsToProtocol:@protocol(TMTStatusSource)] ? breakSlot
                  : [calSlot conformsToProtocol:@protocol(TMTStatusSource)] ? calSlot : nil;
        _moduleItem = [[TMTModuleStatusItem alloc] initWithSymbol:@(kModuleIcons[i].symbol)
                                                     autosaveName:@(TMT_PRODUCT_ID)
                                                            title:NSLocalizedString(@(kModuleIcons[i].titleKey), nil)
                                                           source:source
                                                          onClick:^{ [weakWindow showWindowAndActivate]; }];
        [_moduleItem setVisible:menuBarIcon];
        break;
    }

    // The Hub channel: this app's icon (Pulse: its metrics items) and Mic/Cam state.
    BOOL (^iconVisible)(void) = nil;
    void (^setIconVisible)(BOOL) = nil;
#if TMT_WITH_PULSE
    __weak PulseStatusController *weakPulse = _pulse;
    iconVisible = ^BOOL { return weakPulse.menuBarVisible; };
    setIconVisible = ^(BOOL visible) { weakPulse.menuBarVisible = visible; };
#endif
    if (_moduleItem) {
        __weak TMTModuleStatusItem *weakItem = _moduleItem;
        iconVisible = ^BOOL { return [weakItem isVisible]; };
        setIconVisible = ^(BOOL visible) { [weakItem setVisible:visible]; };
    }
    if (iconVisible) {
        id stateSource = [micSlot conformsToProtocol:@protocol(TMTHubStateSource)] ? micSlot
                       : [camSlot conformsToProtocol:@protocol(TMTHubStateSource)] ? camSlot : nil;
        _hubLink = [[TMTHubLink alloc] initWithAppId:@(TMT_PRODUCT_ID)
                                         iconVisible:iconVisible
                                      setIconVisible:setIconVisible
                                              source:stateSource];
        // ⌘-drag removal, reopen and Hub switches all persist and announce through the link.
        __weak TMTHubLink *weakLink = _hubLink;
        _moduleItem.onVisibleChange = ^(BOOL visible) {
            (void)visible;
            [weakLink iconChanged];
        };
    }
#endif

    [NSWorkspace.sharedWorkspace.notificationCenter addObserver:self
                                                       selector:@selector(didWake:)
                                                           name:NSWorkspaceDidWakeNotification
                                                         object:nil];
    // A tool, not a background utility (hub_catalog): opening it means using it now.
    const HubApp *catalogEntry = hub_app_find(TMT_PRODUCT_ID);
    if (catalogEntry && !catalogEntry->background)
        [_window showWindowAndActivate];
#if TMT_WITH_SNAP
    // Snap is a background app (hub_catalog): a launch from its link shows no window, only the link's work.
    NSArray<NSURL *> *pending = [_pendingURLs copy];
    _pendingURLs = nil;
    for (NSURL *url in pending)
        [_snap handleURL:url];
#endif
}

/// Links in this app's URL scheme (Info.plist CFBundleURLTypes); only Snap has one.
- (void)application:(NSApplication *)application openURLs:(NSArray<NSURL *> *)urls
{
    (void)application;
#if TMT_WITH_SNAP
    if (!_started) {
        _pendingURLs = _pendingURLs ?: [NSMutableArray array];
        [_pendingURLs addObjectsFromArray:urls];
        return;
    }
    for (NSURL *url in urls)
        [_snap handleURL:url];
#else
    (void)urls;
#endif
}

/// Relaunch from Finder / Spotlight / the Hub while running: open the main window, and bring
/// back a module icon the user ⌘-dragged out of the menu bar; not System Settings' reopen after
/// Quit & Reopen.
- (BOOL)applicationShouldHandleReopen:(NSApplication *)sender hasVisibleWindows:(BOOL)flag
{
    (void)sender;
    (void)flag;
    // System Settings' own reopen after Quit & Reopen finds the copy that already came back:
    // not a request to show anything.
    if (TMTPrivacyReopenEventIsFromSettings(NSAppleEventManager.sharedAppleEventManager.currentAppleEvent))
        return NO;
    [_moduleItem show];   // announced through onVisibleChange
#if TMT_WITH_PULSE && !TMT_IS_HUB
    if (!_pulse.menuBarVisible) {
        _pulse.menuBarVisible = YES;
        [_hubLink iconChanged];
    }
#endif
    [_window showWindowAndActivate];
    return NO;
}

/// Quit & Reopen in System Settings › Privacy & Security quits the app with a Quit Apple Event;
/// System Settings reopens it ~3 s later only if it is still open by then. Start again here so
/// the app always comes back. The event is current only here. Other quits stay quits; none waits.
- (NSApplicationTerminateReply)applicationShouldTerminate:(NSApplication *)sender
{
    (void)sender;
    NSAppleEventDescriptor *event = NSAppleEventManager.sharedAppleEventManager.currentAppleEvent;
#if TMT_IS_HUB
    // A Reset to Defaults stopped halfway leaves apps quit and half reset; logout and shutdown
    // still go through.
    if (TMTHubReset.running && ![TMTHubReset isSessionEndQuit:event])
        return NSTerminateCancel;
#endif
    if (TMTPrivacyQuitEventIsQuitAndReopen(event))
        [TMTLanguage relaunchAfterQuit];
    return NSTerminateNow;
}

- (void)applicationWillTerminate:(NSNotification *)notification
{
    (void)notification;
    TMTSend(_modules, @selector(handleQuit));
}

- (void)didWake:(NSNotification *)notification
{
    (void)notification;
    TMTSend(_modules, @selector(handleWake));
}

@end
