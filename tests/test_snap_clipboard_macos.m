// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
// Snap clipboard contents, written to a private named pasteboard (the user's clipboard is untouched).
#import <AppKit/AppKit.h>

#include "snap_macos.h"
#include "test_util.h"

#include <stdlib.h>
#include <unistd.h>

static NSArray<NSURL *> *FileURLs(NSPasteboard *pb)
{
    return [pb readObjectsForClasses:@[ NSURL.class ]
                             options:@{ NSPasteboardURLReadingFileURLsOnlyKey: @YES }] ?: @[];
}

/// PNG, TIFF and the source marker: what every copy carries.
static void CheckImageTypes(NSPasteboard *pb)
{
    CHECK([pb dataForType:NSPasteboardTypePNG].length > 0);
    CHECK([pb dataForType:NSPasteboardTypeTIFF].length > 0);
    NSString *bundleID = NSBundle.mainBundle.bundleIdentifier;
    if (bundleID.length > 0)
        CHECK([[pb stringForType:@"org.nspasteboard.source"] isEqualToString:bundleID]);
}

int main(void)
{
    @autoreleasepool {
        CGColorSpaceRef space = CGColorSpaceCreateDeviceRGB();
        CGContextRef ctx = CGBitmapContextCreate(NULL, 4, 3, 8, 0, space, (CGBitmapInfo)kCGImageAlphaPremultipliedLast);
        CGContextSetRGBFillColor(ctx, 1, 0, 0, 1);
        CGContextFillRect(ctx, CGRectMake(0, 0, 4, 3));
        CGImageRef cg = CGBitmapContextCreateImage(ctx);
        SnapImage *image = snap_image_create_with_cgimage(cg);
        CGImageRelease(cg);
        CGContextRelease(ctx);
        CGColorSpaceRelease(space);
        CHECK(image != NULL);

        char path[] = "/tmp/tmt-snap-clip-XXXXXX.png";
        int fd = mkstemps(path, 4);
        CHECK(fd >= 0);
        close(fd);
        CHECK(snap_image_write_png(image, path, 2.0) == SNAP_OK);

        NSString *name = [NSString stringWithFormat:@"com.tmt.test.snap.%d", getpid()];
        NSPasteboard *pb = [NSPasteboard pasteboardWithName:name];

        // Saved file: still the image only. Chrome pastes any file URL as a file upload that
        // web pages reject; Clip adds the file while Photos or Finder is frontmost.
        CHECK(snap_image_copy_to_pasteboard(image, 2.0, path, name.UTF8String) == SNAP_OK);
        CheckImageTypes(pb);
        CHECK(FileURLs(pb).count == 0);
        CHECK(pb.pasteboardItems.count == 1);

        // Nothing saved: image only, as before.
        CHECK(snap_image_copy_to_pasteboard(image, 2.0, NULL, name.UTF8String) == SNAP_OK);
        CheckImageTypes(pb);
        CHECK(FileURLs(pb).count == 0);

        CHECK(snap_image_copy_to_pasteboard(NULL, 2.0, path, name.UTF8String) == SNAP_ERR_INVALID);

        [pb releaseGlobally];
        unlink(path);
        snap_image_release(image);
    }
    return TEST_RESULT();
}
