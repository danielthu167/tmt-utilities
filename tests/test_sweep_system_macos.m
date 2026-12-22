// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
// Sweep system rows (argv, plist labels, launch / keychain / guide rows) with
// scratch files and fake attributes only: no TCC, launchd or keychain access.
// SweepStopUserJob (SMJobRemove), SweepResetPrivacy and SweepDeleteKeychainItem are
// intentionally not exercised here: they change real system state and are covered by
// the manual test.
#import <Foundation/Foundation.h>
#import <Security/Security.h>

#import "SweepSystem.h"

#include "test_util.h"

#include <unistd.h>

#define B @"com.example.probe"
#define SELF @"com.tmt.utilities.sweep"

static NSString *g_dir;

static NSString *write_plist(NSString *name, id root, NSPropertyListFormat format)
{
    NSString *path = [g_dir stringByAppendingPathComponent:name];
    NSData *data = [NSPropertyListSerialization dataWithPropertyList:root format:format options:0 error:NULL];
    [data writeToFile:path atomically:NO];
    return path;
}

static SweepItem *row_named(NSArray<SweepItem *> *rows, NSString *name)
{
    for (SweepItem *item in rows) {
        if ([item.url.lastPathComponent isEqualToString:name])
            return item;
    }
    return nil;
}

static void test_privacy_arguments(void)
{
    NSArray<NSString *> *args = SweepPrivacyResetArguments(B, SELF);
    CHECK([args isEqualToArray:(@[ @"reset", @"All", B ])]);
    CHECK(SweepPrivacyResetArguments(@"com.apple.Safari", SELF) == nil);
    CHECK(SweepPrivacyResetArguments(@"-x.y.z", SELF) == nil);
    CHECK(SweepPrivacyResetArguments(SELF, SELF) == nil);
    CHECK(SweepPrivacyResetArguments(@"bad", SELF) == nil);
}

static void test_run_quietly(void)
{
    CHECK(SweepRunQuietly([NSURL fileURLWithPath:@"/usr/bin/true"], @[], 5) == YES);
    CHECK(SweepRunQuietly([NSURL fileURLWithPath:@"/usr/bin/false"], @[], 5) == NO);
    NSDate *start = [NSDate date];
    CHECK(SweepRunQuietly([NSURL fileURLWithPath:@"/bin/sleep"], @[ @"5" ], 0.3) == NO);
    CHECK(-start.timeIntervalSinceNow < 2.0);
    CHECK(SweepRunQuietly([NSURL fileURLWithPath:@"/nonexistent/sweep-tool"], @[], 1) == NO);
}

static void test_launch_label(void)
{
    NSString *xml = write_plist(@"xml.plist", @{ @"Label": B }, NSPropertyListXMLFormat_v1_0);
    NSString *bin = write_plist(@"bin.plist", @{ @"Label": B ".bin" }, NSPropertyListBinaryFormat_v1_0);
    NSString *array = write_plist(@"array.plist", @[ B ], NSPropertyListXMLFormat_v1_0);
    NSString *nolabel = write_plist(@"nolabel.plist", @{ @"Program": @"/usr/bin/true" }, NSPropertyListXMLFormat_v1_0);
    NSString *text = [g_dir stringByAppendingPathComponent:@"text.plist"];
    [@"not a plist" writeToFile:text atomically:NO encoding:NSUTF8StringEncoding error:NULL];
    NSString *link = [g_dir stringByAppendingPathComponent:@"link.plist"];
    [NSFileManager.defaultManager createSymbolicLinkAtPath:link withDestinationPath:xml error:NULL];

    CHECK([SweepLaunchLabel(xml) isEqualToString:B]);
    CHECK([SweepLaunchLabel(bin) isEqualToString:B ".bin"]);
    CHECK(SweepLaunchLabel(text) == nil);
    CHECK(SweepLaunchLabel(array) == nil);
    CHECK(SweepLaunchLabel(nolabel) == nil);
    CHECK(SweepLaunchLabel(link) == nil);
    CHECK(SweepLaunchLabel([g_dir stringByAppendingPathComponent:@"missing.plist"]) == nil);
    for (NSString *p in @[ xml, bin, array, nolabel, text, link ])
        [NSFileManager.defaultManager removeItemAtPath:p error:NULL];
}

static void test_launch_rows(void)
{
    NSArray<NSString *> *others = @[ B ".pro" ];
    NSString *exact = write_plist(B ".plist", @{ @"Label": B }, NSPropertyListXMLFormat_v1_0);
    write_plist(B ".agent.plist", @{ @"Label": @"com.apple.Finder" }, NSPropertyListXMLFormat_v1_0);
    write_plist(B ".pro.plist", @{ @"Label": B ".pro" }, NSPropertyListXMLFormat_v1_0);
    write_plist(@"com.example.probex.plist", @{ @"Label": @"com.example.probex" }, NSPropertyListXMLFormat_v1_0);
    [NSFileManager.defaultManager createSymbolicLinkAtPath:[g_dir stringByAppendingPathComponent:B ".link.plist"]
                                       withDestinationPath:exact error:NULL];

    NSArray<SweepItem *> *rows = SweepLaunchRows(g_dir, SWEEP_SYS_LAUNCH_USER, B, SELF, others);
    CHECK(rows.count == 3);
    SweepItem *e = row_named(rows, B ".plist");
    CHECK(e && e.kind == SweepItemKindSystem && e.systemKind == SWEEP_SYS_LAUNCH_USER);
    CHECK(e && e.match == SWEEP_MATCH_EXACT && e.checked && e.isSelectable && e.inSelectAll);
    CHECK(e && [e.jobLabel isEqualToString:B]);
    SweepItem *agent = row_named(rows, B ".agent.plist");
    CHECK(agent && agent.match == SWEEP_MATCH_PREFIX && !agent.checked && agent.jobLabel == nil);
    CHECK(row_named(rows, B ".pro.plist") == nil);
    CHECK(row_named(rows, @"com.example.probex.plist") == nil);
    SweepItem *link = row_named(rows, B ".link.plist");
    CHECK(link && link.jobLabel == nil);

    NSArray<SweepItem *> *admin = SweepLaunchRows(g_dir, SWEEP_SYS_LAUNCH_ADMIN, B, SELF, others);
    CHECK(admin.count == 3);
    for (SweepItem *item in admin) {
        CHECK(item.systemKind == SWEEP_SYS_LAUNCH_ADMIN && !item.isSelectable && !item.checked);
        CHECK(!item.inSelectAll && item.jobLabel == nil);
    }
    CHECK(SweepLaunchRows([g_dir stringByAppendingPathComponent:@"missing"], SWEEP_SYS_LAUNCH_USER, B, SELF, others).count == 0);
}

static NSDictionary *kc(NSString *service, NSString *group, NSString *account, BOOL ref)
{
    NSMutableDictionary *d = [NSMutableDictionary dictionary];
    if (service)
        d[(__bridge id)kSecAttrService] = service;
    if (group)
        d[(__bridge id)kSecAttrAccessGroup] = group;
    if (account)
        d[(__bridge id)kSecAttrAccount] = account;
    if (ref)
        d[(__bridge id)kSecValuePersistentRef] = [(service ?: group ?: @"x") dataUsingEncoding:NSUTF8StringEncoding];
    return d;
}

static void test_keychain_rows(void)
{
    NSArray<NSDictionary *> *attrs = @[
        kc(B, nil, @"alice", YES),
        kc(B ".sync", nil, @"bob", YES),
        kc(B ".pro", nil, @"carol", YES),
        kc(@"com.apple.x", nil, @"dave", YES),
        kc(B, nil, @"noref", NO),
        kc(nil, nil, @"empty", YES),
        kc(nil, @"ABCDE12345." B, @"grp", YES),
    ];
    NSArray<SweepItem *> *rows = SweepKeychainRows(attrs, B, SELF, @[ B ".pro" ]);
    CHECK(rows.count == 3);
    if (rows.count == 3) {
        CHECK(rows[0].systemKind == SWEEP_SYS_KEYCHAIN && rows[0].match == SWEEP_MATCH_EXACT);
        CHECK([rows[0].service isEqualToString:B] && [rows[0].account isEqualToString:@"alice"]);
        CHECK(rows[0].keychainRef.length > 0 && rows[0].url == nil);
        CHECK(rows[1].match == SWEEP_MATCH_PREFIX && [rows[1].account isEqualToString:@"bob"]);
        CHECK([rows[2].account isEqualToString:@"grp"]);
    }
    for (SweepItem *item in rows)
        CHECK(!item.checked && item.isSelectable && !item.inSelectAll);

    NSArray<SweepItem *> *tmt = SweepKeychainRows(@[ kc(@"com.tmt.utilities.term", nil, @"x", YES) ],
                                                  @"com.tmt.utilities", SELF, @[]);
    CHECK(tmt.count == 0);
}

static void test_guide_rows(void)
{
    NSArray<SweepItem *> *two = SweepGuideRows(NO);
    NSArray<SweepItem *> *three = SweepGuideRows(YES);
    CHECK(two.count == 2 && three.count == 3);
    for (SweepItem *item in [two arrayByAddingObjectsFromArray:three]) {
        CHECK(item.systemKind == SWEEP_SYS_GUIDE && !item.isSelectable && !item.checked);
        CHECK(item.guide != SweepGuideNone && item.url == nil);
    }
    if (three.count == 3) {
        CHECK(three[0].guide == SweepGuideLoginItems);
        CHECK(three[1].guide == SweepGuideNotifications);
        CHECK(three[2].guide == SweepGuideMenuBar);
    }
    SweepItem *header = [SweepItem headerItem];
    CHECK(header.kind == SweepItemKindHeader && !header.isSelectable && !header.checked);
}

int main(void)
{
    @autoreleasepool {
        g_dir = [NSTemporaryDirectory() stringByAppendingPathComponent:
                 [NSString stringWithFormat:@"sweep-test-%d", (int)getpid()]];
        [NSFileManager.defaultManager removeItemAtPath:g_dir error:NULL];
        [NSFileManager.defaultManager createDirectoryAtPath:g_dir withIntermediateDirectories:YES
                                                 attributes:nil error:NULL];
        test_privacy_arguments();
        test_run_quietly();
        test_launch_label();
        test_launch_rows();
        test_keychain_rows();
        test_guide_rows();
        [NSFileManager.defaultManager removeItemAtPath:g_dir error:NULL];
        CHECK(![NSFileManager.defaultManager fileExistsAtPath:g_dir]);
    }
    return TEST_RESULT();
}
