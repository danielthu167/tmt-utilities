// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
// Clip adding image data to a Universal Clipboard file-only item, written to a
// private named pasteboard (the user's clipboard is untouched).
#import <AppKit/AppKit.h>

#import "ClipPasteboardWatcher.h"
#include "test_util.h"

#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>

/// fileCaptureFrom: is private; the test drives it on a named pasteboard.
@interface ClipPasteboardWatcher (Testing)
- (nullable ClipCapture *)fileCaptureFrom:(NSPasteboard *)pb;
@end

static NSBitmapImageRep *SolidRep(NSInteger width, NSInteger height)
{
    NSBitmapImageRep *rep = [[NSBitmapImageRep alloc] initWithBitmapDataPlanes:NULL
                                                                     pixelsWide:width
                                                                     pixelsHigh:height
                                                                  bitsPerSample:8
                                                                samplesPerPixel:4
                                                                       hasAlpha:YES
                                                                       isPlanar:NO
                                                                 colorSpaceName:NSDeviceRGBColorSpace
                                                                    bytesPerRow:0
                                                                   bitsPerPixel:0];
    memset(rep.bitmapData, 0xff, (size_t)(rep.bytesPerRow * rep.pixelsHigh));
    return rep;
}

static ClipCapture *Capture(ClipCaptureKind kind, BOOL fromOtherDevice, NSData *data, NSURL *_Nullable source)
{
    ClipCapture *c = [[ClipCapture alloc] init];
    c.kind = kind;
    c.data = data;
    c.fromOtherDevice = fromOtherDevice;
    c.sourceURL = source;
    return c;
}

/// The pasteboard as Universal Clipboard leaves it: one file URL, no image data.
static void WriteFileOnly(NSPasteboard *pb, NSURL *url)
{
    [pb clearContents];
    [pb writeObjects:@[ url ]];
}

static NSArray<NSURL *> *FileURLs(NSPasteboard *pb)
{
    return [pb readObjectsForClasses:@[ NSURL.class ]
                             options:@{ NSPasteboardURLReadingFileURLsOnlyKey: @YES }] ?: @[];
}

/// Pixel size of image data, decoded the way a reader would; zero when it does not decode.
static NSSize PixelSize(NSData *_Nullable data)
{
    NSBitmapImageRep *rep = data ? [NSBitmapImageRep imageRepWithData:data] : nil;
    return rep ? NSMakeSize(rep.pixelsWide, rep.pixelsHigh) : NSZeroSize;
}

static NSURL *WriteFile(NSString *dir, NSString *name, NSData *data)
{
    NSString *path = [dir stringByAppendingPathComponent:name];
    CHECK([data writeToFile:path atomically:NO]);
    return [NSURL fileURLWithPath:path];
}

int main(void)
{
    @autoreleasepool {
        char dirTemplate[] = "/tmp/tmt-clip-remote-XXXXXX";
        CHECK(mkdtemp(dirTemplate) != NULL);
        NSString *dir = @(dirTemplate);

        NSData *png = [SolidRep(4, 3) representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
        NSData *jpeg = [SolidRep(64, 48) representationUsingType:NSBitmapImageFileTypeJPEG properties:@{}];
        NSData *text = [@"hello" dataUsingEncoding:NSUTF8StringEncoding];
        CHECK(png.length > 0);
        CHECK(jpeg.length > 0);
        NSURL *pngURL = WriteFile(dir, @"IMG_0001.png", png);
        NSURL *jpegURL = WriteFile(dir, @"IMG_0002.jpeg", jpeg);
        NSURL *textURL = WriteFile(dir, @"notes.txt", text);
        NSData *jpegFileLine = [jpegURL.absoluteString dataUsingEncoding:NSUTF8StringEncoding];

        NSString *name = [NSString stringWithFormat:@"com.tmt.test.clip.%d", getpid()];
        NSPasteboard *pb = [NSPasteboard pasteboardWithName:name];
        NSPasteboardType marker = ClipPasteboardWatcher.ownMarkerType;

        // Image from another device, file URL only: the original PNG, a TIFF made
        // on demand and the marker are added; the URL is kept.
        WriteFileOnly(pb, pngURL);
        CHECK([ClipPasteboardWatcher addImageDataToPasteboard:pb
                                                      capture:Capture(ClipCaptureKindImage, YES, png, pngURL)]);
        CHECK([[pb dataForType:NSPasteboardTypePNG] isEqualToData:png]);
        CHECK(NSEqualSizes(PixelSize([pb dataForType:NSPasteboardTypeTIFF]), NSMakeSize(4, 3)));
        CHECK([pb.types containsObject:marker]);
        NSArray<NSURL *> *urls = FileURLs(pb);
        CHECK(urls.count == 1);
        CHECK([urls.firstObject.path isEqualToString:pngURL.path]);

        // A camera photo too large for history (recorded as a File): the original
        // JPEG goes back as is; PNG and TIFF are made when a reader asks.
        WriteFileOnly(pb, jpegURL);
        CHECK([ClipPasteboardWatcher addImageDataToPasteboard:pb
                                                      capture:Capture(ClipCaptureKindFile, YES, jpegFileLine, jpegURL)]);
        CHECK([[pb dataForType:@"public.jpeg"] isEqualToData:jpeg]);
        CHECK(NSEqualSizes(PixelSize([pb dataForType:NSPasteboardTypePNG]), NSMakeSize(64, 48)));
        CHECK(NSEqualSizes(PixelSize([pb dataForType:NSPasteboardTypeTIFF]), NSMakeSize(64, 48)));
        CHECK([pb.types containsObject:marker]);
        CHECK([FileURLs(pb).firstObject.path isEqualToString:jpegURL.path]);

        // Copied on this Mac: untouched.
        WriteFileOnly(pb, pngURL);
        NSInteger before = pb.changeCount;
        CHECK(![ClipPasteboardWatcher addImageDataToPasteboard:pb
                                                       capture:Capture(ClipCaptureKindImage, NO, png, pngURL)]);
        CHECK(pb.changeCount == before);
        CHECK(![pb.types containsObject:NSPasteboardTypePNG]);

        // Already carries image data of any image type: untouched.
        NSPasteboardItem *withImage = [[NSPasteboardItem alloc] init];
        [withImage setString:jpegURL.absoluteString forType:NSPasteboardTypeFileURL];
        [withImage setData:jpeg forType:@"public.jpeg"];
        [pb clearContents];
        [pb writeObjects:@[ withImage ]];
        before = pb.changeCount;
        CHECK(![ClipPasteboardWatcher addImageDataToPasteboard:pb
                                                       capture:Capture(ClipCaptureKindFile, YES, jpegFileLine, jpegURL)]);
        CHECK(pb.changeCount == before);

        // The user copied something else while Clip was capturing: untouched,
        // whether it is text or another photo from the device.
        [pb clearContents];
        [pb setString:@"text the user copied" forType:NSPasteboardTypeString];
        before = pb.changeCount;
        CHECK(![ClipPasteboardWatcher addImageDataToPasteboard:pb
                                                       capture:Capture(ClipCaptureKindImage, YES, png, pngURL)]);
        CHECK(pb.changeCount == before);
        CHECK([[pb stringForType:NSPasteboardTypeString] isEqualToString:@"text the user copied"]);
        WriteFileOnly(pb, jpegURL);
        before = pb.changeCount;
        CHECK(![ClipPasteboardWatcher addImageDataToPasteboard:pb
                                                       capture:Capture(ClipCaptureKindImage, YES, png, pngURL)]);
        CHECK(pb.changeCount == before);

        // Several photos copied together: untouched, so no photo is dropped.
        [pb clearContents];
        [pb writeObjects:@[ jpegURL, pngURL ]];
        before = pb.changeCount;
        CHECK(![ClipPasteboardWatcher addImageDataToPasteboard:pb
                                                       capture:Capture(ClipCaptureKindFile, YES, jpegFileLine, jpegURL)]);
        CHECK(pb.changeCount == before);
        CHECK(FileURLs(pb).count == 2);

        // No file extension: not an image, untouched.
        NSURL *bareURL = WriteFile(dir, @"IMG_0004", jpeg);
        WriteFileOnly(pb, bareURL);
        before = pb.changeCount;
        CHECK(![ClipPasteboardWatcher addImageDataToPasteboard:pb
                                                       capture:Capture(ClipCaptureKindFile, YES, jpegFileLine, bareURL)]);
        CHECK(pb.changeCount == before);

        // Text, or a non-image file from another device: untouched.
        WriteFileOnly(pb, textURL);
        before = pb.changeCount;
        CHECK(![ClipPasteboardWatcher addImageDataToPasteboard:pb
                                                       capture:Capture(ClipCaptureKindText, YES, text, nil)]);
        CHECK(![ClipPasteboardWatcher addImageDataToPasteboard:pb
                                                       capture:Capture(ClipCaptureKindFile, YES, text, textURL)]);
        CHECK(pb.changeCount == before);
        CHECK(![pb.types containsObject:NSPasteboardTypePNG]);

        // A Universal Clipboard image Clip cannot open (no Full Disk Access; a
        // mode 000 file stands in for the denial) is flagged, recorded as a File
        // and gets no image data. Root opens anything, so these need a normal user.
        NSString *items = [dir stringByAppendingPathComponent:
                                   @"group.com.apple.coreservices.useractivityd/shared-pasteboard/items"];
        CHECK([NSFileManager.defaultManager createDirectoryAtPath:items
                                      withIntermediateDirectories:YES
                                                       attributes:nil
                                                            error:nil]);
        NSURL *remoteURL = WriteFile(items, @"IMG_0003.png", png);
        NSURL *remoteText = WriteFile(items, @"notes.txt", text);
        CHECK(![ClipPasteboardWatcher isUnreadableRemoteImageURL:remoteURL]);
        if (geteuid() != 0) {
            CHECK(chmod(remoteURL.fileSystemRepresentation, 0) == 0);
            CHECK(chmod(remoteText.fileSystemRepresentation, 0) == 0);
            CHECK(chmod(pngURL.fileSystemRepresentation, 0) == 0);
            CHECK([ClipPasteboardWatcher isUnreadableRemoteImageURL:remoteURL]);
            CHECK(![ClipPasteboardWatcher isUnreadableRemoteImageURL:remoteText]);   // not an image
            CHECK(![ClipPasteboardWatcher isUnreadableRemoteImageURL:pngURL]);       // not Universal Clipboard

            ClipPasteboardWatcher *watcher = [[ClipPasteboardWatcher alloc] initWithHandler:^(ClipCapture *c) {
                (void)c;
            }];
            WriteFileOnly(pb, remoteURL);
            ClipCapture *capture = [watcher fileCaptureFrom:pb];
            CHECK(capture != nil);
            CHECK(capture.kind == ClipCaptureKindFile);
            CHECK(capture.fromOtherDevice);
            CHECK(capture.remoteFileUnreadable);
            CHECK([capture.sourceURL.path isEqualToString:remoteURL.path]);
            before = pb.changeCount;
            CHECK(![ClipPasteboardWatcher addImageDataToPasteboard:pb capture:capture]);
            CHECK(pb.changeCount == before);

            // Readable again (Full Disk Access granted): an Image capture whose
            // original goes back on the clipboard.
            CHECK(chmod(remoteURL.fileSystemRepresentation, 0644) == 0);
            WriteFileOnly(pb, remoteURL);
            capture = [watcher fileCaptureFrom:pb];
            CHECK(capture.kind == ClipCaptureKindImage);
            CHECK(!capture.remoteFileUnreadable);
            CHECK([ClipPasteboardWatcher addImageDataToPasteboard:pb capture:capture]);
            CHECK([[pb dataForType:NSPasteboardTypePNG] isEqualToData:png]);

            chmod(remoteText.fileSystemRepresentation, 0644);
            chmod(pngURL.fileSystemRepresentation, 0644);
        }

        [pb releaseGlobally];
        [NSFileManager.defaultManager removeItemAtPath:dir error:nil];
    }
    return TEST_RESULT();
}
