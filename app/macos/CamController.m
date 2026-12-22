// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import "CamController.h"

#import <UserNotifications/UserNotifications.h>

#import "AppSettings.h"
#import "TMTPrivacy.h"
#import "TMTTheme.h"

#include "cam_platform.h"

static NSString *const kNotify = @"cam.notify";

@interface CamController () <UNUserNotificationCenterDelegate>
- (void)refresh;
@end

static void on_cam_change(void *ctx)
{
    CamController *controller = (__bridge CamController *)ctx;
    [controller refresh];
}

@implementation CamController {
    NSUserDefaults *_defaults;
    BOOL _started;
    BOOL _inUse;
    BOOL _hasCamera;

    NSStackView *_sectionView;
    NSTextField *_stateLabel;
    NSButton *_notifyBox;
    NSTextField *_deniedNote;     // notifications refused: shown with _deniedRow
    NSStackView *_deniedRow;
}

- (instancetype)initWithDefaults:(NSUserDefaults *)defaults
{
    if ((self = [super init])) {
        _defaults = defaults;
        // Off until the user turns it on: that is when notification permission is asked.
        [_defaults registerDefaults:@{ kNotify: @NO }];
    }
    return self;
}

- (void)dealloc
{
    cam_platform_stop();
}

#pragma mark - Lifecycle

- (void)start
{
    if (!cam_platform_supported() || cam_platform_start(on_cam_change, (__bridge void *)self) != 0)
        return;
    _started = YES;
    // Cam is the app's only notification sender; without a delegate macOS drops
    // banners while the app is frontmost (e.g. the settings window is open).
    UNUserNotificationCenter.currentNotificationCenter.delegate = self;
    // Read the initial state without notifying: a camera already on at launch is not news.
    _inUse = cam_platform_in_use() != 0;
    _hasCamera = cam_platform_has_camera() != 0;
    [self refreshSection];
    if ([_defaults boolForKey:kNotify])
        [self checkNotificationsAllowed];   // the section may never be built this launch
    if (self.statusChanged)
        self.statusChanged();
}

- (void)handleQuit
{
    cam_platform_stop();
}

#pragma mark - State

/// Re-reads the devices; the shared icon and the section change only when the state did.
- (void)refresh
{
    BOOL inUse = cam_platform_in_use() != 0;
    BOOL hasCamera = cam_platform_has_camera() != 0;
    if (inUse == _inUse && hasCamera == _hasCamera)
        return;
    BOOL turnedOn = inUse && !_inUse;
    _inUse = inUse;
    _hasCamera = hasCamera;
    if (turnedOn && [_defaults boolForKey:kNotify])
        [self postTurnedOnNotification];
    [self refreshSection];
    if (self.statusChanged)
        self.statusChanged();
}

static BOOL notifications_allowed(UNNotificationSettings *settings)
{
    return settings.authorizationStatus == UNAuthorizationStatusAuthorized ||
           settings.authorizationStatus == UNAuthorizationStatusProvisional;
}

/// Posts only when already allowed: permission is asked when the option is turned on.
- (void)postTurnedOnNotification
{
    UNUserNotificationCenter *center = UNUserNotificationCenter.currentNotificationCenter;
    [center getNotificationSettingsWithCompletionHandler:^(UNNotificationSettings *settings) {
        if (!notifications_allowed(settings))
            return;
        UNMutableNotificationContent *content = [[UNMutableNotificationContent alloc] init];
        content.title = NSLocalizedString(@"notification.cam.title", nil);
        content.body = NSLocalizedString(@"notification.cam.body", nil);
        UNNotificationRequest *request = [UNNotificationRequest requestWithIdentifier:@"cam.turnedOn"
                                                                              content:content trigger:nil];
        [center addNotificationRequest:request withCompletionHandler:nil];
    }];
}

- (void)userNotificationCenter:(UNUserNotificationCenter *)center
       willPresentNotification:(UNNotification *)notification
         withCompletionHandler:(void (^)(UNNotificationPresentationOptions))completionHandler
{
    (void)center;
    (void)notification;
    completionHandler(UNNotificationPresentationOptionBanner | UNNotificationPresentationOptionSound);
}

#pragma mark - Status source

/// The robot's antenna tip: red while a camera is in use, default otherwise.
/// What the Hub's robot shows (its antenna), via HubLink.
- (HubAppState)hubState
{
    if (!_started)
        return HUB_STATE_NONE;
    return _inUse ? HUB_STATE_CAM_IN_USE : HUB_STATE_CAM_IDLE;
}

- (nullable NSColor *)statusBadgeColor
{
    return _started && _inUse ? NSColor.systemRedColor : nil;
}

- (nullable NSString *)statusDescription
{
    return _started && _inUse ? NSLocalizedString(@"menu.cam.status.inUse", nil) : nil;
}

#pragma mark - Settings section

- (NSString *)sectionTitle
{
    return NSLocalizedString(@"window.section.cam", nil);
}

- (NSImage *)sectionIcon
{
    return [NSImage imageWithSystemSymbolName:@"video" accessibilityDescription:nil];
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

    _stateLabel = TMTThemeLabel(@"", 12, NSFontWeightMedium, TMTTheme.accent);

    _notifyBox = [NSButton checkboxWithTitle:NSLocalizedString(@"menu.cam.notify", nil)
                                      target:self action:@selector(toggleNotify:)];
    TMTThemeTint(_notifyBox);

    TMTStackAddFullWidth(stack, TMTThemeSectionHeader(@"video", NSLocalizedString(@"window.section.cam", nil), _stateLabel));
    _deniedNote = TMTThemeNote([NSString stringWithFormat:NSLocalizedString(@"menu.cam.notifyDenied", nil),
                                                          TMTAppDisplayName()]);
    NSButton *settings = [TMTButton ghostButtonWithTitle:NSLocalizedString(@"menu.cam.notifySettings", nil)
                                                  target:self action:@selector(openNotificationSettings:)];
    // Natural width: the card stack would otherwise stretch the button.
    _deniedRow = [NSStackView stackViewWithViews:@[ _deniedNote, settings ]];
    _deniedRow.orientation = NSUserInterfaceLayoutOrientationVertical;
    _deniedRow.alignment = NSLayoutAttributeLeading;
    _deniedRow.hidden = YES;

    TMTStackAddFullWidth(stack, TMTThemeCard(@[
        TMTThemeNote(NSLocalizedString(@"menu.cam.note", nil)), _notifyBox, _deniedRow,
    ]));

    [self refreshSection];
    return _sectionView;
}

- (void)refreshSection
{
    if (!_stateLabel)
        return;   // section not built yet
    _stateLabel.stringValue = NSLocalizedString(!_started || !_hasCamera ? @"menu.cam.noCamera"
                                                : _inUse ? @"menu.cam.status.inUse" : @"menu.cam.status.idle", nil);
    _notifyBox.state = [_defaults boolForKey:kNotify] ? NSControlStateValueOn : NSControlStateValueOff;
    if ([_defaults boolForKey:kNotify])
        [self checkNotificationsAllowed];
}

/// The option is on but cannot work: never asked yet (saved on by an older version) → show
/// it off so ticking it asks; turned off in System Settings → switch it off and say why.
- (void)checkNotificationsAllowed
{
    [UNUserNotificationCenter.currentNotificationCenter getNotificationSettingsWithCompletionHandler:^(UNNotificationSettings *settings) {
        UNAuthorizationStatus status = settings.authorizationStatus;
        if (status != UNAuthorizationStatusDenied && status != UNAuthorizationStatusNotDetermined)
            return;
        dispatch_async(dispatch_get_main_queue(), ^{
            if (![self->_defaults boolForKey:kNotify])
                return;   // unticked meanwhile: nothing left to explain
            [self->_defaults setBool:NO forKey:kNotify];
            [self setNotifyDenied:status == UNAuthorizationStatusDenied];
        });
    }];
}

- (void)setNotifyDenied:(BOOL)denied
{
    if (denied)
        [_defaults setBool:NO forKey:kNotify];
    _deniedRow.hidden = !denied;
    _notifyBox.state = [_defaults boolForKey:kNotify] ? NSControlStateValueOn : NSControlStateValueOff;
}

- (void)toggleNotify:(id)sender
{
    (void)sender;
    if ([_defaults boolForKey:kNotify]) {
        [_defaults setBool:NO forKey:kNotify];
        [self setNotifyDenied:NO];
        return;
    }
    // Turned on: this is when notifications are needed, so ask now (a no-op once decided).
    [UNUserNotificationCenter.currentNotificationCenter
        requestAuthorizationWithOptions:UNAuthorizationOptionAlert | UNAuthorizationOptionSound
                      completionHandler:^(BOOL granted, NSError *error) {
        (void)error;
        dispatch_async(dispatch_get_main_queue(), ^{
            if (granted)
                [self->_defaults setBool:YES forKey:kNotify];
            [self setNotifyDenied:!granted];
        });
    }];
}

- (void)openNotificationSettings:(id)sender
{
    (void)sender;
    TMTPrivacyOpenPane(TMTPrivacyPaneNotifications);
}

@end
