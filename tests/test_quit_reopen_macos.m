// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
// System Settings' "Quit & Reopen" detection: sender ids, quit reasons, Apple Event readers.
#import "TMTPrivacy.h"
#include "test_util.h"

#include <unistd.h>

static NSString *const kExt = @"com.apple.settings.PrivacySecurity.extension";
static NSString *const kSettings = @"com.apple.systempreferences";

static const OSType kReasons[] = {
    kAEQuitAll, kAELogOut, kAEReallyLogOut, kAEShowRestartDialog,
    kAEShowShutdownDialog, kAERestart, kAEShutDown,
};

static void test_senders(void)
{
    CHECK(TMTPrivacyIsSettingsSender(kExt));
    CHECK(TMTPrivacyIsSettingsSender(kSettings));
    CHECK(TMTPrivacyIsSettingsSender(@"com.apple.settings.privacysecurity.extension"));

    CHECK(!TMTPrivacyIsSettingsSender(nil));
    CHECK(!TMTPrivacyIsSettingsSender(@""));
    NSArray *others = @[
        @"com.apple.loginwindow", @"com.apple.dock", @"com.apple.ActivityMonitor",
        @"com.tmt.utilities", @"com.tmt.utilities.beta", @"com.tmt.utilities.sweep",
        @"com.tmt.utilities.sweep.beta", @"com.tmt.utilities.snap.beta",
        @"com.apple.systempreferences.GeneralSettings",
        @"com.apple.settings.PrivacySecurity.extension.x",
    ];
    for (NSString *other in others)
        CHECK(!TMTPrivacyIsSettingsSender(other));
}

static void test_quit_reasons(void)
{
    CHECK(TMTPrivacyIsQuitAndReopen(kExt, 0));
    CHECK(TMTPrivacyIsQuitAndReopen(kSettings, 0));
    for (size_t i = 0; i < sizeof kReasons / sizeof kReasons[0]; i++) {
        CHECK(!TMTPrivacyIsQuitAndReopen(kExt, kReasons[i]));
        CHECK(!TMTPrivacyIsQuitAndReopen(kSettings, kReasons[i]));
    }
    CHECK(!TMTPrivacyIsQuitAndReopen(@"com.apple.loginwindow", 0));
    CHECK(!TMTPrivacyIsQuitAndReopen(@"com.apple.loginwindow", kAEReallyLogOut));
    CHECK(!TMTPrivacyIsQuitAndReopen(nil, 0));
}

static NSAppleEventDescriptor *make_event(AEEventID eventID)
{
    NSAppleEventDescriptor *target = [NSAppleEventDescriptor descriptorWithProcessIdentifier:getpid()];
    return [NSAppleEventDescriptor appleEventWithEventClass:kCoreEventClass
                                                    eventID:eventID
                                           targetDescriptor:target
                                                   returnID:kAutoGenerateReturnID
                                              transactionID:kAnyTransactionID];
}

static NSAppleEventDescriptor *quit_with_reason(NSAppleEventDescriptor *reason)
{
    NSAppleEventDescriptor *event = make_event(kAEQuitApplication);
    [event setParamDescriptor:reason forKeyword:kAEQuitReason];
    return event;
}

/// The pure readers, with the sender injected (a built event carries no sender pid).
static void test_event_readers_with_sender(void)
{
    NSAppleEventDescriptor *quit = make_event(kAEQuitApplication);
    NSAppleEventDescriptor *open = make_event(kAEOpenApplication);
    NSAppleEventDescriptor *reopen = make_event(kAEReopenApplication);

    // Settings sender + Quit + no reason: Quit & Reopen.
    CHECK(TMTPrivacyQuitEventIsQuitAndReopenFrom(quit, kExt));
    CHECK(TMTPrivacyQuitEventIsQuitAndReopenFrom(quit, kSettings));
    // Log out / restart / shut down reasons: a real quit.
    for (size_t i = 0; i < sizeof kReasons / sizeof kReasons[0]; i++) {
        CHECK(!TMTPrivacyQuitEventIsQuitAndReopenFrom(
            quit_with_reason([NSAppleEventDescriptor descriptorWithEnumCode:kReasons[i]]), kExt));
        CHECK(!TMTPrivacyQuitEventIsQuitAndReopenFrom(
            quit_with_reason([NSAppleEventDescriptor descriptorWithTypeCode:kReasons[i]]), kExt));
    }
    // The same reasons set as an attribute instead of a parameter.
    for (size_t i = 0; i < sizeof kReasons / sizeof kReasons[0]; i++) {
        NSAppleEventDescriptor *event = make_event(kAEQuitApplication);
        [event setAttributeDescriptor:[NSAppleEventDescriptor descriptorWithEnumCode:kReasons[i]]
                           forKeyword:kAEQuitReason];
        CHECK(!TMTPrivacyQuitEventIsQuitAndReopenFrom(event, kExt));
        CHECK(!TMTPrivacyQuitEventIsQuitAndReopenFrom(event, kSettings));
    }
    // Other events or senders.
    CHECK(!TMTPrivacyQuitEventIsQuitAndReopenFrom(open, kExt));
    CHECK(!TMTPrivacyQuitEventIsQuitAndReopenFrom(reopen, kExt));
    CHECK(!TMTPrivacyQuitEventIsQuitAndReopenFrom(quit, @"com.apple.loginwindow"));
    CHECK(!TMTPrivacyQuitEventIsQuitAndReopenFrom(quit, @"com.tmt.utilities.beta"));
    CHECK(!TMTPrivacyQuitEventIsQuitAndReopenFrom(quit, nil));
    CHECK(!TMTPrivacyQuitEventIsQuitAndReopenFrom(nil, kExt));

    // Reopen from a settings sender: System Settings reopening the app.
    CHECK(TMTPrivacyReopenEventIsFromSettingsFrom(reopen, kExt));
    CHECK(TMTPrivacyReopenEventIsFromSettingsFrom(reopen, kSettings));
    CHECK(!TMTPrivacyReopenEventIsFromSettingsFrom(reopen, @"com.apple.dock"));
    CHECK(!TMTPrivacyReopenEventIsFromSettingsFrom(reopen, nil));
    CHECK(!TMTPrivacyReopenEventIsFromSettingsFrom(quit, kExt));
    CHECK(!TMTPrivacyReopenEventIsFromSettingsFrom(open, kExt));
    CHECK(!TMTPrivacyReopenEventIsFromSettingsFrom(nil, kExt));
}

/// The wrappers that resolve the real sender: a built event has no sender pid, so never YES.
static void test_event_readers_real_sender(void)
{
    CHECK(!TMTPrivacyQuitEventIsQuitAndReopen(nil));
    CHECK(!TMTPrivacyReopenEventIsFromSettings(nil));
    CHECK(!TMTPrivacyQuitEventIsQuitAndReopen(make_event(kAEOpenApplication)));
    CHECK(!TMTPrivacyQuitEventIsQuitAndReopen(make_event(kAEReopenApplication)));
    CHECK(!TMTPrivacyQuitEventIsQuitAndReopen(make_event(kAEQuitApplication)));
    CHECK(!TMTPrivacyQuitEventIsQuitAndReopen(
        quit_with_reason([NSAppleEventDescriptor descriptorWithEnumCode:kAEReallyLogOut])));
    CHECK(!TMTPrivacyQuitEventIsQuitAndReopen(
        quit_with_reason([NSAppleEventDescriptor descriptorWithTypeCode:kAELogOut])));
    CHECK(!TMTPrivacyReopenEventIsFromSettings(make_event(kAEQuitApplication)));
    CHECK(!TMTPrivacyReopenEventIsFromSettings(make_event(kAEReopenApplication)));
}

static void test_bundle_of_executable(void)
{
    NSFileManager *fm = NSFileManager.defaultManager;
    NSString *root = [NSTemporaryDirectory()
        stringByAppendingPathComponent:[NSString stringWithFormat:@"quit-reopen-%d", (int)getpid()]];
    NSString *contents = [root stringByAppendingPathComponent:@"Sender.appex/Contents"];
    NSString *macos = [contents stringByAppendingPathComponent:@"MacOS"];
    CHECK([fm createDirectoryAtPath:macos withIntermediateDirectories:YES attributes:nil error:NULL]);
    NSDictionary *info = @{ @"CFBundleIdentifier": @"com.example.sender",
                            @"CFBundleExecutable": @"Sender",
                            @"CFBundlePackageType": @"XPC!" };
    CHECK([info writeToURL:[NSURL fileURLWithPath:[contents stringByAppendingPathComponent:@"Info.plist"]]
                     error:NULL]);
    NSString *exe = [macos stringByAppendingPathComponent:@"Sender"];
    CHECK([fm createFileAtPath:exe contents:[NSData data] attributes:nil]);

    NSString *found = TMTPrivacyBundleIdOfExecutable(exe);
    CHECK([found isEqualToString:@"com.example.sender"]);
    CHECK(TMTPrivacyBundleIdOfExecutable(@"/usr/bin/true") == nil);
    CHECK(TMTPrivacyBundleIdOfExecutable(@"") == nil);

    [fm removeItemAtPath:root error:NULL];
}

static void test_first_ask(void)
{
    NSString *suite = [NSString stringWithFormat:@"test.tmt.privacy.%d", getpid()];
    NSUserDefaults *defaults = [[NSUserDefaults alloc] initWithSuiteName:suite];
    CHECK(TMTPrivacyFirstAskIn(defaults, @"ScreenCapture"));    // system prompt the first time
    CHECK(!TMTPrivacyFirstAskIn(defaults, @"ScreenCapture"));   // then ours
    CHECK(TMTPrivacyFirstAskIn(defaults, @"Accessibility"));    // per permission
    CHECK(!TMTPrivacyFirstAskIn(defaults, @""));
    [defaults removePersistentDomainForName:suite];
}

static void test_registers_on_open(void)
{
    // Only Screen Recording lists an app solely through its request call.
    CHECK(TMTPrivacyPaneRegistersOnOpen(TMTPrivacyPaneScreenCapture));
    const TMTPrivacyPane others[] = {
        TMTPrivacyPaneAccessibility, TMTPrivacyPaneAllFiles, TMTPrivacyPaneInputMonitoring,
        TMTPrivacyPaneNotifications, TMTPrivacyPaneMicrophone, TMTPrivacyPaneSystemAudio,
    };
    for (size_t i = 0; i < sizeof others / sizeof others[0]; i++)
        CHECK(!TMTPrivacyPaneRegistersOnOpen(others[i]));
}

int main(void)
{
    @autoreleasepool {
        test_first_ask();
        test_registers_on_open();
        test_senders();
        test_quit_reasons();
        test_event_readers_with_sender();
        test_event_readers_real_sender();
        test_bundle_of_executable();
    }
    return TEST_RESULT();
}
