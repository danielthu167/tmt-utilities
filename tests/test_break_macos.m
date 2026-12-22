// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
// Break app-layer storage and music item (no UI; never opens anything).
#import <AppKit/AppKit.h>

#import "BreakMusic.h"
#import "BreakStore.h"

#include <unistd.h>

#include "test_util.h"

static NSURL *TempDir(void)
{
    NSString *name = [NSString stringWithFormat:@"tmt-break-test-%d", getpid()];
    return [NSURL fileURLWithPath:[NSTemporaryDirectory() stringByAppendingPathComponent:name] isDirectory:YES];
}

static NSURL *WriteFile(NSURL *dir, NSString *name)
{
    NSURL *url = [dir URLByAppendingPathComponent:name];
    [[@"test" dataUsingEncoding:NSUTF8StringEncoding] writeToURL:url atomically:YES];
    return url;
}

static void TestStore(NSURL *root)
{
    NSURL *dir = [root URLByAppendingPathComponent:@"Store/Break" isDirectory:YES];
    BreakStore *store = [[BreakStore alloc] initWithDirectory:dir];
    BreakStats missing;
    CHECK(![store load:&missing]);

    BreakStats s = {20260929u, 3600000u, 3, 1200000u, 1790000000};
    CHECK([store save:&s]);
    NSString *text = [NSString stringWithContentsOfURL:[dir URLByAppendingPathComponent:@"stats.txt"]
                                              encoding:NSUTF8StringEncoding error:nil];
    CHECK(text && [text isEqualToString:@"break-stats 1 20260929 3600000 3 1200000 1790000000\n"]);

    BreakStats back = {0, 0, 0, 0, 0};
    CHECK([store load:&back]);
    CHECK(back.day == 20260929u && back.worked_ms == 3600000u && back.breaks == 3 &&
          back.streak_ms == 1200000u && back.saved_unix == 1790000000);

    [[@"garbage" dataUsingEncoding:NSUTF8StringEncoding] writeToURL:[dir URLByAppendingPathComponent:@"stats.txt"]
                                                          atomically:YES];
    CHECK(![store load:&back]);

    CHECK([BreakStore defaultDirectory] != nil);
    CHECK([[BreakStore defaultDirectory].lastPathComponent isEqualToString:@"Break"]);
}

static void TestKinds(NSURL *dir)
{
    CHECK([BreakMusic kindOfURL:WriteFile(dir, @"calm.mp3")] == BreakMusicKindAudio);
    CHECK([BreakMusic kindOfURL:WriteFile(dir, @"list.m3u")] == BreakMusicKindPlaylist);
    CHECK([BreakMusic kindOfURL:[NSURL fileURLWithPath:@"/System/Applications/Calculator.app"]] == BreakMusicKindApp);
    CHECK([BreakMusic kindOfURL:WriteFile(dir, @"notes.txt")] == BreakMusicKindNone);
    CHECK([BreakMusic kindOfURL:[NSURL URLWithString:@"https://example.com/a.mp3"]] == BreakMusicKindNone);
    CHECK([BreakMusic allowedTypes].count == 3);
}

static void TestChoice(NSURL *dir, NSUserDefaults *defaults)
{
    BreakMusic *music = [[BreakMusic alloc] initWithDefaults:defaults];
    CHECK(!music.hasChoice);
    CHECK(music.resolvedURL == nil);
    CHECK(!music.playOnBreak);
    music.playOnBreak = YES;
    CHECK([defaults boolForKey:@"break.music.enabled"]);

    NSURL *calm = WriteFile(dir, @"calm-choice.mp3");
    CHECK([music chooseURL:calm]);
    CHECK(music.hasChoice);
    CHECK([music.displayName isEqualToString:@"calm-choice.mp3"]);

    NSURL *rain = [dir URLByAppendingPathComponent:@"rain.mp3"];
    CHECK([NSFileManager.defaultManager moveItemAtURL:calm toURL:rain error:nil]);
    BreakMusic *again = [[BreakMusic alloc] initWithDefaults:defaults];   // reads the stored bookmark
    CHECK([again.resolvedURL.lastPathComponent isEqualToString:@"rain.mp3"]);
    CHECK([again.displayName isEqualToString:@"rain.mp3"]);

    CHECK([NSFileManager.defaultManager removeItemAtURL:rain error:nil]);
    CHECK(again.resolvedURL == nil);
    CHECK(again.hasChoice);
    [again clear];
    CHECK(!again.hasChoice);
    CHECK(!music.hasChoice);

    CHECK(![music chooseURL:WriteFile(dir, @"notes-choice.txt")]);
    CHECK(!music.hasChoice);
    CHECK([music chooseURL:[NSURL fileURLWithPath:@"/System/Applications/Calculator.app"]]);
    CHECK(music.displayName.length > 0);
}

int main(void)
{
    @autoreleasepool {
        NSURL *root = TempDir();
        [NSFileManager.defaultManager removeItemAtURL:root error:nil];
        [NSFileManager.defaultManager createDirectoryAtURL:root withIntermediateDirectories:YES attributes:nil error:nil];
        NSString *suite = [NSString stringWithFormat:@"com.tmt.test.break.%d", getpid()];
        NSUserDefaults *defaults = [[NSUserDefaults alloc] initWithSuiteName:suite];

        TestStore(root);
        TestKinds(root);
        TestChoice(root, defaults);

        [defaults removePersistentDomainForName:suite];
        [NSFileManager.defaultManager removeItemAtURL:root error:nil];
    }
    return TEST_RESULT();
}
