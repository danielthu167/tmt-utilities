// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
// Clip's multi-image pick for terminal apps, written to a private named pasteboard (the user's
// clipboard is untouched).
#import <AppKit/AppKit.h>

#include "ClipTerminalPaste.h"
#include "test_util.h"

#include <stdlib.h>
#include <unistd.h>

static NSData *MakePNG(size_t w, size_t h)
{
    CGColorSpaceRef space = CGColorSpaceCreateDeviceRGB();
    CGContextRef ctx = CGBitmapContextCreate(NULL, w, h, 8, 0, space, (CGBitmapInfo)kCGImageAlphaPremultipliedLast);
    CGContextSetRGBFillColor(ctx, 0, 0.5, 1, 1);
    CGContextFillRect(ctx, CGRectMake(0, 0, w, h));
    CGImageRef cg = CGBitmapContextCreateImage(ctx);
    NSBitmapImageRep *rep = [[NSBitmapImageRep alloc] initWithCGImage:cg];
    CGImageRelease(cg);
    CGContextRelease(ctx);
    CGColorSpaceRelease(space);
    return [rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
}

int main(void)
{
    @autoreleasepool {
        NSArray<NSData *> *pngs = @[ MakePNG(4, 3), MakePNG(7, 5), MakePNG(2, 9) ];
        for (NSData *png in pngs)
            CHECK(png.length > 0);

        // The space in the folder name checks the escaping end to end.
        NSString *pattern = [NSTemporaryDirectory() stringByAppendingPathComponent:@"tmt clip term-XXXXXX"];
        char tmpl[PATH_MAX];
        strlcpy(tmpl, pattern.fileSystemRepresentation, sizeof tmpl);
        CHECK(mkdtemp(tmpl) != NULL);
        // The temporary folder may resolve through a symlink: compare standardized paths.
        NSString *dir = [NSFileManager.defaultManager stringWithFileSystemRepresentation:tmpl length:strlen(tmpl)];

        NSArray<NSPasteboardItem *> *items = [ClipTerminalPaste itemsForImagePNGs:pngs directory:dir];
        CHECK(items.count == 3);
        if (items.count == 3) {
            NSString *marker = @"com.tmt.utilities.clip";
            [items.firstObject setData:[NSData data] forType:marker];

            NSString *pbName = [NSString stringWithFormat:@"com.tmt.test.clipterm.%d", getpid()];
            NSPasteboard *pb = [NSPasteboard pasteboardWithName:pbName];
            [pb clearContents];
            CHECK([pb writeObjects:items]);

            NSMutableArray<NSString *> *escaped = [NSMutableArray array];
            NSArray<NSPasteboardItem *> *read = pb.pasteboardItems;
            CHECK(read.count == 3);
            for (NSUInteger i = 0; i < read.count && i < 3; i++) {
                NSPasteboardItem *item = read[i];
                CHECK([[item dataForType:NSPasteboardTypePNG] isEqualToData:pngs[i]]);
                NSString *expected = [dir stringByAppendingPathComponent:
                                              [NSString stringWithFormat:@"clip-%lu.png", (unsigned long)(i + 1)]];
                NSString *urlString = [item stringForType:NSPasteboardTypeFileURL];
                NSString *path = urlString ? [NSURL URLWithString:urlString].path : nil;
                CHECK([path.stringByStandardizingPath isEqualToString:expected.stringByStandardizingPath]);
                CHECK([[NSData dataWithContentsOfFile:expected] isEqualToData:pngs[i]]);
                CHECK((i == 0) == ([item stringForType:NSPasteboardTypeString] != nil));
                [escaped addObject:[expected stringByReplacingOccurrencesOfString:@" " withString:@"\\ "]];
            }

            // What VS Code's terminal pastes.
            NSString *line = [pb stringForType:NSPasteboardTypeString];
            CHECK([line isEqualToString:[escaped componentsJoinedByString:@" "]]);
            // What Claude Code reads as its image.
            CHECK([[pb dataForType:NSPasteboardTypePNG] isEqualToData:pngs[0]]);

            NSArray<NSURL *> *urls = [pb readObjectsForClasses:@[ NSURL.class ]
                                                       options:@{ NSPasteboardURLReadingFileURLsOnlyKey: @YES }] ?: @[];
            CHECK(urls.count == 3);
            for (NSUInteger i = 0; i < urls.count && i < 3; i++) {
                NSString *expected = [dir stringByAppendingPathComponent:
                                              [NSString stringWithFormat:@"clip-%lu.png", (unsigned long)(i + 1)]];
                CHECK([urls[i].path.stringByStandardizingPath isEqualToString:expected.stringByStandardizingPath]);
            }
            CHECK(read.count > 0 && [read.firstObject.types containsObject:marker]);

            [pb releaseGlobally];
        }

        CHECK([ClipTerminalPaste itemsForImagePNGs:@[] directory:dir] == nil);
        CHECK([ClipTerminalPaste itemsForImagePNGs:pngs
                                         directory:[dir stringByAppendingPathComponent:@"missing"]] == nil);

        // A mixed pick: one item with rich text for editors and a text line for terminals.
        {
            NSArray *parts = @[ @"a", pngs[0], @"b c" ];
            NSPasteboardItem *item = [ClipTerminalPaste itemForMixedParts:parts directory:dir];
            CHECK(item != nil);
            NSString *copy = [dir stringByAppendingPathComponent:@"clip-1.png"];
            CHECK([[NSData dataWithContentsOfFile:copy] isEqualToData:pngs[0]]);
            NSString *escaped = [copy stringByReplacingOccurrencesOfString:@" " withString:@"\\ "];
            NSString *expected = [NSString stringWithFormat:@"a\n%@\nb c", escaped];
            CHECK([[item stringForType:NSPasteboardTypeString] isEqualToString:expected]);

            NSData *rtfd = [item dataForType:NSPasteboardTypeRTFD];
            CHECK(rtfd.length > 0);
            NSAttributedString *rich = rtfd ? [[NSAttributedString alloc] initWithRTFD:rtfd documentAttributes:NULL] : nil;
            __block NSUInteger attachments = 0;
            [rich enumerateAttribute:NSAttachmentAttributeName inRange:NSMakeRange(0, rich.length) options:0
                          usingBlock:^(id value, NSRange range, BOOL *stop) {
                (void)range; (void)stop;
                if (value)
                    attachments++;
            }];
            CHECK(attachments == 1);
            CHECK([rich.string hasPrefix:@"a\n"]);
            CHECK([rich.string hasSuffix:@"\nb c"]);

            // Pasted into a terminal: one paste per run, in pick order.
            NSArray *twoImages = @[ pngs[0], @"a", pngs[1], @"b c" ];
            NSArray<NSString *> *pastes = [ClipTerminalPaste terminalPastesForMixedParts:twoImages directory:dir];
            NSString *copy2 = [dir stringByAppendingPathComponent:@"clip-2.png"];
            NSString *escaped2 = [copy2 stringByReplacingOccurrencesOfString:@" " withString:@"\\ "];
            CHECK(pastes.count == 4);
            if (pastes.count == 4) {
                CHECK([pastes[0] isEqualToString:escaped]);
                // Text runs carry the space next to an image; image runs stay bare paths.
                CHECK([pastes[1] isEqualToString:@" a "]);
                CHECK([pastes[2] isEqualToString:escaped2]);
                CHECK([pastes[3] isEqualToString:@" b c"]);
            }
            NSArray *runs = [ClipTerminalPaste pastesForMixedParts:twoImages directory:dir];
            CHECK(runs.count == 4);
            if (runs.count == 4) {
                NSPasteboardItem *first = [runs[0] firstObject];
                CHECK([first.types containsObject:NSPasteboardTypePNG]);
                CHECK(![first.types containsObject:NSPasteboardTypeString]);
                CHECK([[[runs[1] firstObject] stringForType:NSPasteboardTypeString] isEqualToString:@"a"]);
            }
            CHECK([[NSData dataWithContentsOfFile:copy2] isEqualToData:pngs[1]]);
            // Two images in a row: each its own paste, PNG only (no file URL Chromium would
            // paste as a file name).
            NSArray *imageRun = @[ pngs[0], pngs[1], @"a" ];
            NSArray *runPastes = [ClipTerminalPaste pastesForMixedParts:imageRun directory:dir];
            CHECK(runPastes.count == 3);
            for (NSUInteger i = 0; runPastes.count == 3 && i < 2; i++) {
                CHECK([runPastes[i] count] == 1);
                NSPasteboardItem *item = [runPastes[i] firstObject];
                CHECK([[item dataForType:NSPasteboardTypePNG] isEqualToData:pngs[i]]);
                CHECK(![item.types containsObject:NSPasteboardTypeFileURL]);
            }
            NSArray *imageOnly = @[ pngs[0] ];
            CHECK([ClipTerminalPaste terminalPastesForMixedParts:imageOnly directory:dir] == nil);

            CHECK([ClipTerminalPaste itemForMixedParts:@[] directory:dir] == nil);
            NSArray *textAndImage = @[ @"a", pngs[0] ];
            CHECK([ClipTerminalPaste itemForMixedParts:textAndImage
                                             directory:[dir stringByAppendingPathComponent:@"missing"]] == nil);
        }

        [NSFileManager.defaultManager removeItemAtPath:dir error:NULL];

        NSArray<NSString *> *hosts = @[
            @"com.apple.Terminal", @"com.googlecode.iterm2", @"com.mitchellh.ghostty",
            @"dev.warp.Warp-Stable", @"net.kovidgoyal.kitty", @"com.github.wez.wezterm",
            @"org.alacritty", @"co.zeit.hyper", @"org.tabby",
            @"com.microsoft.VSCode", @"com.microsoft.VSCodeInsiders", @"com.todesktop.230313mzl4w4u92",
            @"com.google.antigravity-ide", @"com.exafunction.windsurf", @"com.vscodium",
        ];
        for (NSString *host in hosts) {
            if (![ClipTerminalPaste isTerminalHost:host]) {
                fprintf(stderr, "not a terminal host: %s\n", host.UTF8String);
                g_test_failures++;
            }
        }
        NSArray<NSString *> *others = @[
            @"com.apple.finder", @"com.apple.mail", @"com.termius-dmg.mac", @"com.apple.terminal", @"",
        ];
        for (NSString *other in others)
            CHECK(![ClipTerminalPaste isTerminalHost:other]);
        CHECK(![ClipTerminalPaste isTerminalHost:nil]);
    }
    return TEST_RESULT();
}
