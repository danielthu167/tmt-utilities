// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import <AppKit/AppKit.h>

NS_ASSUME_NONNULL_BEGIN

/// System Settings panes a TMT app points the user to for a permission.
typedef NS_ENUM(NSInteger, TMTPrivacyPane) {
    TMTPrivacyPaneAccessibility,
    TMTPrivacyPaneScreenCapture,
    TMTPrivacyPaneAllFiles,
    TMTPrivacyPaneInputMonitoring,
    TMTPrivacyPaneNotifications,
    TMTPrivacyPaneMicrophone,
    TMTPrivacyPaneSystemAudio,   // Screen & System Audio Recording › System Audio Recording Only
    TMTPrivacyPaneAutomation,
};

/// Opens System Settings on the exact pane (Notifications: this app's entry when supported).
void TMTPrivacyOpenPane(TMTPrivacyPane pane);

/// YES when opening pane first asks macOS to list the app: after its entry was reset, the
/// request is the only call that adds it back. Test seam for TMTPrivacyExplain.
BOOL TMTPrivacyPaneRegistersOnOpen(TMTPrivacyPane pane);

/// Explains why a permission is needed before anything is asked: a modal alert with
/// "Open System Settings" / "Cancel". Returns YES when the user chose to open the pane.
BOOL TMTPrivacyExplain(NSString *title, NSString *message, TMTPrivacyPane pane);

/// TMTPrivacyExplain for a permission that is missing when the user acts: the message also says
/// how to fix a stale grant (the switch is on for an older build of appName).
BOOL TMTPrivacyAlert(NSString *title, NSString *message, NSString *appName, TMTPrivacyPane pane);

/// One permission dialog at a time: YES the first time service (a tccutil name) is needed, so the
/// caller shows only the system prompt; NO afterwards, when the caller shows its own alert on every
/// blocked action. Reset to Defaults clears the record together with the permissions.
BOOL TMTPrivacyFirstAsk(NSString *service);

/// TMTPrivacyFirstAsk on the given settings. Test seam: the app calls the wrapper above.
BOOL TMTPrivacyFirstAskIn(NSUserDefaults *defaults, NSString *service);

/// Accessibility: YES when trusted; otherwise asks macOS to show its own prompt and returns NO.
BOOL TMTPrivacyRequestAccessibility(void);

/// Senders of System Settings › Privacy & Security "Quit & Reopen" (after a permission is turned
/// on or off): its extension, com.apple.settings.PrivacySecurity.extension, or System Settings
/// itself (a pid can resolve to its responsible app). Case-insensitive; nil = unknown = NO.
BOOL TMTPrivacyIsSettingsSender(NSString *_Nullable bundleId);

/// YES when a quit from senderBundleId with quitReason (kAEQuitReason, 0 = none) is that request:
/// a settings sender, and not kAEQuitAll / kAELogOut / kAEReallyLogOut / kAEShowRestartDialog /
/// kAEShowShutdownDialog / kAERestart / kAEShutDown.
BOOL TMTPrivacyIsQuitAndReopen(NSString *_Nullable senderBundleId, OSType quitReason);

/// event = NSAppleEventManager's currentAppleEvent, read in applicationShouldTerminate: (it is
/// gone by applicationWillTerminate:). YES only for a Quit event TMTPrivacyIsQuitAndReopen
/// accepts; NO for nil and any other event (terminate: during launch sees 'oapp').
/// The sender is resolved from the event's sender pid.
BOOL TMTPrivacyQuitEventIsQuitAndReopen(NSAppleEventDescriptor *_Nullable event);

/// TMTPrivacyQuitEventIsQuitAndReopen with the sender's bundle id already known. Test seam:
/// the app calls the wrapper above.
BOOL TMTPrivacyQuitEventIsQuitAndReopenFrom(NSAppleEventDescriptor *_Nullable event,
                                            NSString *_Nullable senderBundleId);

/// event = currentAppleEvent in applicationShouldHandleReopen:. YES for a Reopen from a settings
/// sender: System Settings reopening the app after Quit & Reopen, when it already came back.
BOOL TMTPrivacyReopenEventIsFromSettings(NSAppleEventDescriptor *_Nullable event);

/// TMTPrivacyReopenEventIsFromSettings with the sender's bundle id already known. Test seam:
/// the app calls the wrapper above.
BOOL TMTPrivacyReopenEventIsFromSettingsFrom(NSAppleEventDescriptor *_Nullable event,
                                             NSString *_Nullable senderBundleId);

/// Bundle id of the bundle around an executable (<bundle>/Contents/MacOS/<exe>); nil when the
/// path is empty or not inside a bundle. Sender lookup fallback for app extensions, which
/// NSRunningApplication does not always list.
NSString *_Nullable TMTPrivacyBundleIdOfExecutable(NSString *path);

NS_ASSUME_NONNULL_END
