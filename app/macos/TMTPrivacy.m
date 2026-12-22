// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import "TMTPrivacy.h"

#include <libproc.h>

static NSString *const kSecurityPane = @"x-apple.systempreferences:com.apple.preference.security";
static NSString *const kNotificationsPane = @"x-apple.systempreferences:com.apple.preference.notifications";

static BOOL open_url(NSString *string)
{
    NSURL *url = [NSURL URLWithString:string];
    return url && [NSWorkspace.sharedWorkspace openURL:url];
}

void TMTPrivacyOpenPane(TMTPrivacyPane pane)
{
    NSString *anchor = nil;
    switch (pane) {
    case TMTPrivacyPaneAccessibility:    anchor = @"Privacy_Accessibility"; break;
    case TMTPrivacyPaneScreenCapture:    anchor = @"Privacy_ScreenCapture"; break;
    case TMTPrivacyPaneAllFiles:         anchor = @"Privacy_AllFiles"; break;
    case TMTPrivacyPaneInputMonitoring:  anchor = @"Privacy_ListenEvent"; break;
    case TMTPrivacyPaneMicrophone:       anchor = @"Privacy_Microphone"; break;
    case TMTPrivacyPaneAutomation:       anchor = @"Privacy_Automation"; break;
    // System audio has no anchor of its own: it is a section of the Screen Recording page.
    case TMTPrivacyPaneSystemAudio:      anchor = @"Privacy_ScreenCapture"; break;
    case TMTPrivacyPaneNotifications: {
        NSString *bundleID = NSBundle.mainBundle.bundleIdentifier;
        if (!bundleID || !open_url([kNotificationsPane stringByAppendingFormat:@"?id=%@", bundleID]))
            open_url(kNotificationsPane);
        return;
    }
    }
    open_url(anchor ? [kSecurityPane stringByAppendingFormat:@"?%@", anchor] : kSecurityPane);
}

BOOL TMTPrivacyPaneRegistersOnOpen(TMTPrivacyPane pane)
{
    return pane == TMTPrivacyPaneScreenCapture;
}

BOOL TMTPrivacyExplain(NSString *title, NSString *message, TMTPrivacyPane pane)
{
    NSAlert *alert = [[NSAlert alloc] init];
    alert.messageText = title;
    alert.informativeText = message;
    [alert addButtonWithTitle:NSLocalizedString(@"alert.privacy.open", nil)];
    [alert addButtonWithTitle:NSLocalizedString(@"alert.cancel", nil)];
    [NSApp activateIgnoringOtherApps:YES];
    if ([alert runModal] != NSAlertFirstButtonReturn)
        return NO;
    // Ours is dismissed by now; macOS prompts only when no decision is on record.
    if (TMTPrivacyPaneRegistersOnOpen(pane))
        CGRequestScreenCaptureAccess();
    TMTPrivacyOpenPane(pane);
    return YES;
}

BOOL TMTPrivacyAlert(NSString *title, NSString *message, NSString *appName, TMTPrivacyPane pane)
{
    NSString *stale = [NSString stringWithFormat:NSLocalizedString(@"alert.privacy.stale", nil), appName];
    return TMTPrivacyExplain(title, [NSString stringWithFormat:@"%@\n\n%@", message, stale], pane);
}

BOOL TMTPrivacyFirstAskIn(NSUserDefaults *defaults, NSString *service)
{
    if (!service.length)
        return NO;
    NSString *key = [@"privacy.asked." stringByAppendingString:service];
    if ([defaults boolForKey:key])
        return NO;
    [defaults setBool:YES forKey:key];
    return YES;
}

BOOL TMTPrivacyFirstAsk(NSString *service)
{
    return TMTPrivacyFirstAskIn(NSUserDefaults.standardUserDefaults, service);
}

BOOL TMTPrivacyRequestAccessibility(void)
{
    NSDictionary *options = @{ (__bridge NSString *)kAXTrustedCheckOptionPrompt: @YES };
    return AXIsProcessTrustedWithOptions((__bridge CFDictionaryRef)options);
}

BOOL TMTPrivacyIsSettingsSender(NSString *bundleId)
{
    if (!bundleId.length)
        return NO;
    for (NSString *known in @[ @"com.apple.settings.PrivacySecurity.extension", @"com.apple.systempreferences" ]) {
        if ([bundleId caseInsensitiveCompare:known] == NSOrderedSame)
            return YES;
    }
    return NO;
}

BOOL TMTPrivacyIsQuitAndReopen(NSString *senderBundleId, OSType quitReason)
{
    switch (quitReason) {
    case kAEQuitAll:
    case kAELogOut:
    case kAEReallyLogOut:
    case kAEShowRestartDialog:
    case kAEShowShutdownDialog:
    case kAERestart:
    case kAEShutDown:
        return NO;
    default:
        break;
    }
    return TMTPrivacyIsSettingsSender(senderBundleId);
}

NSString *TMTPrivacyBundleIdOfExecutable(NSString *path)
{
    if (!path.length)
        return nil;
    NSURL *macos = [NSURL fileURLWithPath:path].URLByDeletingLastPathComponent;
    if (![macos.lastPathComponent isEqualToString:@"MacOS"])
        return nil;
    NSURL *contents = macos.URLByDeletingLastPathComponent;
    if (![contents.lastPathComponent isEqualToString:@"Contents"])
        return nil;
    NSString *bundleId = [NSBundle bundleWithURL:contents.URLByDeletingLastPathComponent].bundleIdentifier;
    return bundleId.length ? bundleId : nil;
}

/// Bundle id of the process that sent the event: its running app, else the bundle around its
/// executable (app extensions). nil when the event names no sender.
static NSString *SenderBundleId(NSAppleEventDescriptor *event)
{
    if (!event)
        return nil;
    pid_t pid = [event attributeDescriptorForKeyword:keySenderPIDAttr].int32Value;
    if (pid <= 0)
        return nil;
    NSString *bundleId = [NSRunningApplication runningApplicationWithProcessIdentifier:pid].bundleIdentifier;
    if (bundleId.length)
        return bundleId;
    char path[PROC_PIDPATHINFO_MAXSIZE];
    int length = proc_pidpath(pid, path, sizeof path);
    if (length <= 0)
        return nil;
    NSString *exe = [NSFileManager.defaultManager stringWithFileSystemRepresentation:path length:(NSUInteger)length];
    return exe ? TMTPrivacyBundleIdOfExecutable(exe) : nil;
}

static BOOL IsCoreEvent(NSAppleEventDescriptor *event, AEEventID eventID)
{
    return event && event.eventClass == kCoreEventClass && event.eventID == eventID;
}

BOOL TMTPrivacyQuitEventIsQuitAndReopenFrom(NSAppleEventDescriptor *event, NSString *senderBundleId)
{
    if (!IsCoreEvent(event, kAEQuitApplication))
        return NO;
    // The reason comes as a parameter; some senders set it as an attribute instead.
    NSAppleEventDescriptor *reason = [event paramDescriptorForKeyword:kAEQuitReason];
    if (!reason)
        reason = [event attributeDescriptorForKeyword:kAEQuitReason];
    return TMTPrivacyIsQuitAndReopen(senderBundleId, reason ? reason.enumCodeValue : 0);
}

BOOL TMTPrivacyQuitEventIsQuitAndReopen(NSAppleEventDescriptor *event)
{
    if (!IsCoreEvent(event, kAEQuitApplication))   // skips the sender pid lookup for other events
        return NO;
    return TMTPrivacyQuitEventIsQuitAndReopenFrom(event, SenderBundleId(event));
}

BOOL TMTPrivacyReopenEventIsFromSettingsFrom(NSAppleEventDescriptor *event, NSString *senderBundleId)
{
    return IsCoreEvent(event, kAEReopenApplication) && TMTPrivacyIsSettingsSender(senderBundleId);
}

BOOL TMTPrivacyReopenEventIsFromSettings(NSAppleEventDescriptor *event)
{
    if (!IsCoreEvent(event, kAEReopenApplication))   // skips the sender pid lookup for other events
        return NO;
    return TMTPrivacyReopenEventIsFromSettingsFrom(event, SenderBundleId(event));
}
