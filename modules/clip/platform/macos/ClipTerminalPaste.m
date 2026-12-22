// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import "ClipTerminalPaste.h"

#include "clip_paste.h"
#include "clip_terminal.h"

#include <stdlib.h>
#include <string.h>

// Exact bundle ids. Termius and other SSH clients are left out on purpose: their shell runs on
// another machine, where a local path means nothing.
static NSString *const kTerminalHosts[] = {
    // Dedicated terminals.
    @"com.apple.Terminal",
    @"com.googlecode.iterm2",
    @"com.mitchellh.ghostty",
    @"dev.warp.Warp-Stable",
    @"net.kovidgoyal.kitty",
    @"com.github.wez.wezterm",
    @"org.alacritty",
    @"co.zeit.hyper",
    @"org.tabby",
    // Code editors with an integrated terminal.
    @"com.microsoft.VSCode",
    @"com.microsoft.VSCodeInsiders",
    @"com.todesktop.230313mzl4w4u92", // Cursor
    @"com.google.antigravity-ide",
    @"com.exafunction.windsurf",
    @"com.vscodium",
};

@implementation ClipTerminalPaste

+ (BOOL)isTerminalHost:(NSString *)bundleID
{
    if (bundleID.length == 0)
        return NO;
    for (size_t i = 0; i < sizeof kTerminalHosts / sizeof kTerminalHosts[0]; i++) {
        if ([bundleID isEqualToString:kTerminalHosts[i]])
            return YES;
    }
    return NO;
}

/// Deletes the copies written so far: a failed build leaves no stray files behind.
static void RemoveCopies(NSArray<NSString *> *paths)
{
    for (NSString *path in paths)
        [NSFileManager.defaultManager removeItemAtPath:path error:NULL];
}

/// Writes each PNG as `<directory>/clip-<n>.png` (n from 1) and returns the paths; nil, with
/// no copy left behind, when one cannot be written.
static NSArray<NSString *> *WriteCopies(NSArray<NSData *> *pngs, NSString *directory)
{
    NSMutableArray<NSString *> *paths = [NSMutableArray arrayWithCapacity:pngs.count];
    for (NSUInteger i = 0; i < pngs.count; i++) {
        NSString *path = [directory stringByAppendingPathComponent:
                                        [NSString stringWithFormat:@"clip-%lu.png", (unsigned long)(i + 1)]];
        [paths addObject:path]; // a failed write can leave a partial file behind
        if (![pngs[i] writeToFile:path atomically:NO]) {
            RemoveCopies(paths);
            return nil;
        }
    }
    return paths;
}

/// The paths as one line of text (clip_terminal_paths_line); nil when it cannot be built.
static NSString *PathsLine(NSArray<NSString *> *paths)
{
    // The line is text the terminal reads, so it carries the paths as UTF-8.
    const char **cpaths = calloc(paths.count, sizeof *cpaths);
    if (!cpaths)
        return nil;
    size_t cap = 1;
    for (NSUInteger i = 0; i < paths.count; i++) {
        cpaths[i] = paths[i].UTF8String;
        cap += 2 * strlen(cpaths[i]) + 1;
    }
    NSMutableData *buffer = [NSMutableData dataWithLength:cap];
    size_t len = clip_terminal_paths_line(cpaths, paths.count, buffer.mutableBytes, cap);
    free(cpaths);
    return len > 0 ? [[NSString alloc] initWithBytes:buffer.bytes length:len encoding:NSUTF8StringEncoding] : nil;
}

+ (NSArray<NSPasteboardItem *> *)itemsForImagePNGs:(NSArray<NSData *> *)pngs directory:(NSString *)directory
{
    if (pngs.count == 0)
        return nil;

    NSArray<NSString *> *paths = WriteCopies(pngs, directory);
    NSString *line = paths ? PathsLine(paths) : nil;
    if (!line) {
        RemoveCopies(paths);
        return nil;
    }
    NSMutableArray<NSPasteboardItem *> *items = [NSMutableArray arrayWithCapacity:pngs.count];
    for (NSUInteger i = 0; i < pngs.count; i++) {
        NSPasteboardItem *item = [[NSPasteboardItem alloc] init];
        [item setData:pngs[i] forType:NSPasteboardTypePNG];
        [item setString:[NSURL fileURLWithPath:paths[i]].absoluteString forType:NSPasteboardTypeFileURL];
        [items addObject:item];
    }
    [items.firstObject setString:line forType:NSPasteboardTypeString];
    return items;
}

/// The parts split into runs of the same kind, in pick order (clip_paste_runs): each run is an
/// NSRange over `parts`. nil when a part is neither an NSData (image) nor an NSString (text).
static NSArray<NSValue *> *PartRuns(NSArray *parts)
{
    NSUInteger count = parts.count;
    int *kinds = calloc(count ? count : 1, sizeof *kinds);
    size_t *ends = calloc(count ? count : 1, sizeof *ends);
    NSMutableArray<NSValue *> *runs = nil;
    if (kinds && ends) {
        BOOL ok = YES;
        for (NSUInteger i = 0; i < count && ok; i++) {
            if ([parts[i] isKindOfClass:NSData.class])
                kinds[i] = 1;
            else if (![parts[i] isKindOfClass:NSString.class])
                ok = NO;
        }
        size_t n = ok ? clip_paste_runs(kinds, count, ends, count) : 0;
        runs = ok ? [NSMutableArray arrayWithCapacity:n] : nil;
        size_t start = 0;
        for (size_t k = 0; k < n; k++) {
            [runs addObject:[NSValue valueWithRange:NSMakeRange(start, ends[k] - start)]];
            start = ends[k];
        }
    }
    free(kinds);
    free(ends);
    return runs;
}

/// Writes a run's PNGs as clip-<n>.png, n counting every copy of the pick (`written`); nil,
/// with every copy removed, when one cannot be written.
static NSArray<NSString *> *WriteRun(NSArray *run, NSString *directory, NSMutableArray<NSString *> *written)
{
    NSMutableArray<NSString *> *paths = [NSMutableArray arrayWithCapacity:run.count];
    for (NSData *png in run) {
        NSString *path = [directory stringByAppendingPathComponent:
            [NSString stringWithFormat:@"clip-%lu.png", (unsigned long)(written.count + 1)]];
        [written addObject:path]; // a failed write can leave a partial file behind
        if (![png writeToFile:path atomically:NO]) {
            RemoveCopies(written);
            return nil;
        }
        [paths addObject:path];
    }
    return paths;
}

/// One paste per run of the pick (images and text both present), each built by `build` from the
/// run, whether it is images, and its copies' paths; nil when any step fails.
static NSArray *RunPastes(NSArray *parts, NSString *directory, id (^build)(NSArray *run, NSArray<NSString *> *paths))
{
    NSArray<NSValue *> *runs = PartRuns(parts);
    if (runs.count < 2)
        return nil;   // not a mix of images and text
    NSMutableArray *pastes = [NSMutableArray arrayWithCapacity:runs.count];
    NSMutableArray<NSString *> *written = [NSMutableArray array];
    for (NSValue *value in runs) {
        NSArray *run = [parts subarrayWithRange:value.rangeValue];
        BOOL images = [run.firstObject isKindOfClass:NSData.class];
        NSArray<NSString *> *paths = images ? WriteRun(run, directory, written) : nil;
        id paste = images && !paths ? nil : build(run, paths);
        if (!paste) {
            RemoveCopies(written);
            return nil;
        }
        [pastes addObject:paste];
    }
    return pastes;
}

+ (NSArray<NSString *> *)terminalPastesForMixedParts:(NSArray *)parts directory:(NSString *)directory
{
    NSArray<NSString *> *pastes = RunPastes(parts, directory, ^id(NSArray *run, NSArray<NSString *> *paths) {
        return paths ? PathsLine(paths) : [run componentsJoinedByString:@"\n"];
    });
    // Runs land one after another in the prompt, so text would glue onto a neighbouring image.
    // The space goes on the text run only: an image run must stay a bare path line for the
    // terminal app to attach it, and a newline would submit in chat CLIs such as Claude Code.
    // Runs alternate kinds, starting with the first part's.
    BOOL firstIsImage = [parts.firstObject isKindOfClass:NSData.class];
    NSMutableArray<NSString *> *spaced = pastes ? [NSMutableArray arrayWithCapacity:pastes.count] : nil;
    for (NSUInteger i = 0; i < pastes.count; i++) {
        BOOL image = (i % 2 == 0) == firstIsImage;
        NSString *paste = pastes[i];
        if (!image && i > 0)
            paste = [@" " stringByAppendingString:paste];
        if (!image && i + 1 < pastes.count)
            paste = [paste stringByAppendingString:@" "];
        [spaced addObject:paste];
    }
    return spaced;
}

+ (NSArray<NSArray<NSPasteboardItem *> *> *)pastesForMixedParts:(NSArray *)parts directory:(NSString *)directory
{
    // Chromium reads raw image data from the first item only and pastes a file URL there as a
    // file name, so every image is its own paste holding just its PNG.
    NSArray *runPastes = RunPastes(parts, directory, ^id(NSArray *run, NSArray<NSString *> *paths) {
        NSMutableArray<NSArray<NSPasteboardItem *> *> *pastes = [NSMutableArray arrayWithCapacity:run.count];
        for (NSUInteger i = 0; i < (paths ? run.count : 1); i++) {
            NSPasteboardItem *item = [[NSPasteboardItem alloc] init];
            if (!paths)
                [item setString:[run componentsJoinedByString:@"\n"] forType:NSPasteboardTypeString];
            else
                [item setData:run[i] forType:NSPasteboardTypePNG];
            [pastes addObject:@[ item ]];
        }
        return pastes;
    });
    if (!runPastes)
        return nil;
    NSMutableArray<NSArray<NSPasteboardItem *> *> *flat = [NSMutableArray array];
    for (NSArray *pastes in runPastes)
        [flat addObjectsFromArray:pastes];
    return flat;
}

/// One path escaped the way terminals paste a dropped file; nil when it cannot be.
static NSString *EscapedPath(NSString *path)
{
    const char *cpath = path.UTF8String;
    if (!cpath)
        return nil;
    size_t cap = 2 * strlen(cpath) + 1;
    NSMutableData *buffer = [NSMutableData dataWithLength:cap];
    size_t len = clip_terminal_paths_line(&cpath, 1, buffer.mutableBytes, cap);
    return len > 0 ? [[NSString alloc] initWithBytes:buffer.bytes length:len encoding:NSUTF8StringEncoding] : nil;
}

+ (NSPasteboardItem *)itemForMixedParts:(NSArray *)parts directory:(NSString *)directory
{
    if (parts.count == 0)
        return nil;

    NSMutableAttributedString *rich = [[NSMutableAttributedString alloc] init];
    NSMutableArray<NSString *> *lines = [NSMutableArray arrayWithCapacity:parts.count];
    NSMutableArray<NSString *> *paths = [NSMutableArray array];
    for (id part in parts) {
        if (rich.length > 0)
            [rich appendAttributedString:[[NSAttributedString alloc] initWithString:@"\n"]];
        if ([part isKindOfClass:NSString.class]) {
            [rich appendAttributedString:[[NSAttributedString alloc] initWithString:part]];
            [lines addObject:part];
            continue;
        }
        if (![part isKindOfClass:NSData.class]) {
            RemoveCopies(paths);
            return nil;
        }
        NSString *name = [NSString stringWithFormat:@"clip-%lu.png", (unsigned long)(paths.count + 1)];
        NSString *path = [directory stringByAppendingPathComponent:name];
        [paths addObject:path]; // a failed write can leave a partial file behind
        NSString *escaped = [part writeToFile:path atomically:NO] ? EscapedPath(path) : nil;
        if (!escaped) {
            RemoveCopies(paths);
            return nil;
        }
        NSFileWrapper *wrapper = [[NSFileWrapper alloc] initRegularFileWithContents:part];
        wrapper.preferredFilename = name;
        NSTextAttachment *attachment = [[NSTextAttachment alloc] initWithFileWrapper:wrapper];
        [rich appendAttributedString:[NSAttributedString attributedStringWithAttachment:attachment]];
        [lines addObject:escaped];
    }

    NSData *rtfd = [rich RTFDFromRange:NSMakeRange(0, rich.length) documentAttributes:@{}];
    if (!rtfd) {
        RemoveCopies(paths);
        return nil;
    }
    NSPasteboardItem *item = [[NSPasteboardItem alloc] init];
    [item setData:rtfd forType:NSPasteboardTypeRTFD];
    [item setString:[lines componentsJoinedByString:@"\n"] forType:NSPasteboardTypeString];
    return item;
}

@end
