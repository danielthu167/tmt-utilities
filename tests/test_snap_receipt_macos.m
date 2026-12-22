// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
// Snap's receipt frame on real pixels, and reading images from a file and from a private named
// pasteboard (the user's clipboard is untouched).
#import <AppKit/AppKit.h>

#include "snap_macos.h"
#include "test_util.h"

#include <stdlib.h>
#include <unistd.h>

static SnapImage *SolidImage(size_t w, size_t h, CGFloat r, CGFloat g, CGFloat b)
{
    CGColorSpaceRef space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    CGContextRef ctx = CGBitmapContextCreate(NULL, w, h, 8, 0, space, (CGBitmapInfo)kCGImageAlphaPremultipliedLast);
    CGContextSetRGBFillColor(ctx, r, g, b, 1);
    CGContextFillRect(ctx, CGRectMake(0, 0, (CGFloat)w, (CGFloat)h));
    CGImageRef cg = CGBitmapContextCreateImage(ctx);
    SnapImage *image = snap_image_create_with_cgimage(cg);
    CGImageRelease(cg);
    CGContextRelease(ctx);
    CGColorSpaceRelease(space);
    return image;
}

/// RGBA of pixel (x, y), top-left origin.
static void Pixel(const SnapImage *image, size_t x, size_t y, uint8_t rgba[4])
{
    CGImageRef cg = snap_image_cgimage(image);
    double w = (double)CGImageGetWidth(cg), h = (double)CGImageGetHeight(cg);
    CGColorSpaceRef space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    CGContextRef ctx = CGBitmapContextCreate(rgba, 1, 1, 8, 4, space, (CGBitmapInfo)kCGImageAlphaPremultipliedLast);
    // Bitmap origin is bottom-left: pixel row y from the top is h - 1 - y from the bottom.
    CGContextDrawImage(ctx, CGRectMake(-(double)x, -(h - 1 - (double)y), w, h), cg);
    CGContextRelease(ctx);
    CGColorSpaceRelease(space);
}

static int Near(const uint8_t px[4], double r, double g, double b)
{
    return abs(px[0] - (int)lround(r * 255)) <= 3 && abs(px[1] - (int)lround(g * 255)) <= 3 &&
           abs(px[2] - (int)lround(b * 255)) <= 3 && px[3] == 255;
}

int main(void)
{
    @autoreleasepool {
        // A red "bill" 200 x 300: framed as the layout says.
        SnapImage *bill = SolidImage(200, 300, 1, 0, 0);
        SnapReceiptLayout l;
        CHECK(snap_receipt_layout(200, 300, &l) == 1);
        SnapImage *framed = snap_image_receipt(bill);
        CHECK(framed != NULL);
        CHECK(snap_image_width(framed) == l.canvas_w);
        CHECK(snap_image_height(framed) == l.canvas_h);

        SnapReceiptColor bg = snap_receipt_background();
        uint8_t px[4];
        // Margin corner: the neutral background, opaque.
        Pixel(framed, 1, 1, px);
        CHECK(Near(px, bg.r, bg.g, bg.b));
        // Middle: the bill itself, upright and unscaled.
        Pixel(framed, (size_t)(l.content_x + 100), (size_t)(l.content_y + 150), px);
        CHECK(Near(px, 1, 0, 0));
        Pixel(framed, (size_t)(l.content_x + 2), (size_t)(l.content_y + 2), px);
        CHECK(Near(px, 1, 0, 0));
        Pixel(framed, (size_t)(l.content_x + 197), (size_t)(l.content_y + 297), px);
        CHECK(Near(px, 1, 0, 0));
        // Plain white paper between the top teeth and the bill.
        Pixel(framed, (size_t)(l.content_x + 100), (size_t)(l.content_y - 2), px);
        CHECK(Near(px, 1, 1, 1));
        // Torn top edge: paper at a tooth tip, background beside it at the same height.
        size_t tipY = (size_t)(l.paper_y + 1);
        Pixel(framed, (size_t)(l.paper_x + l.tooth_w * 0.5), tipY + 1, px);
        CHECK(Near(px, 1, 1, 1));
        Pixel(framed, (size_t)(l.paper_x + l.tooth_w), tipY, px);
        CHECK(!Near(px, 1, 1, 1));
        // Torn bottom edge, the same.
        size_t bottomY = (size_t)(l.paper_y + l.paper_h - 2);
        Pixel(framed, (size_t)(l.paper_x + l.tooth_w * 1.5), bottomY - 1, px);
        CHECK(Near(px, 1, 1, 1));
        Pixel(framed, (size_t)(l.paper_x + l.tooth_w), bottomY, px);
        CHECK(!Near(px, 1, 1, 1));
        // Soft shadow beside the straight side: darker than the background, far from black.
        Pixel(framed, (size_t)(l.paper_x - 1), (size_t)(l.paper_y + l.paper_h / 2), px);
        CHECK(px[0] < (int)lround(bg.r * 255) - 2 && px[0] > 120);

        // Sharp: a 1000 px wide white image with a 1 px black row keeps that row black and its
        // neighbours white (drawn on whole pixels, never resampled).
        {
            CGColorSpaceRef space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
            CGContextRef c = CGBitmapContextCreate(NULL, 1000, 40, 8, 0, space, (CGBitmapInfo)kCGImageAlphaPremultipliedLast);
            CGContextSetRGBFillColor(c, 1, 1, 1, 1);
            CGContextFillRect(c, CGRectMake(0, 0, 1000, 40));
            CGContextSetRGBFillColor(c, 0, 0, 0, 1);
            CGContextFillRect(c, CGRectMake(0, 20, 1000, 1));   // row 19 from the top
            CGImageRef cg = CGBitmapContextCreateImage(c);
            SnapImage *line = snap_image_create_with_cgimage(cg);
            CGImageRelease(cg);
            CGContextRelease(c);
            CGColorSpaceRelease(space);
            SnapReceiptLayout sl;
            CHECK(snap_receipt_layout(1000, 40, &sl) == 1);
            SnapImage *sharp = snap_image_receipt(line);
            CHECK(sharp != NULL);
            size_t x = (size_t)sl.content_x + 500, y = (size_t)sl.content_y + 19;
            Pixel(sharp, x, y, px);
            CHECK(Near(px, 0, 0, 0));
            Pixel(sharp, x, y - 1, px);
            CHECK(Near(px, 1, 1, 1));
            Pixel(sharp, x, y + 1, px);
            CHECK(Near(px, 1, 1, 1));
            snap_image_release(sharp);
            snap_image_release(line);
        }

        CHECK(snap_image_receipt(NULL) == NULL);
        SnapImage *tiny = SolidImage(8, 8, 0, 0, 1);
        CHECK(snap_image_receipt(tiny) == NULL);
        snap_image_release(tiny);

        // File round trip: size and DPI (2x) come back.
        char path[] = "/tmp/tmt-snap-receipt-XXXXXX.png";
        int fd = mkstemps(path, 4);
        CHECK(fd >= 0);
        close(fd);
        CHECK(snap_image_write_png(framed, path, 2.0) == SNAP_OK);
        double scale = 0;
        SnapImage *read = snap_image_read(path, &scale);
        CHECK(read != NULL);
        CHECK(snap_image_width(read) == l.canvas_w && snap_image_height(read) == l.canvas_h);
        CHECK_NEAR(scale, 2.0, 0.01);
        snap_image_release(read);
        CHECK(snap_image_write_png(bill, path, 1.0) == SNAP_OK);
        read = snap_image_read(path, &scale);
        CHECK(read != NULL);
        CHECK_NEAR(scale, 1.0, 0.01);
        snap_image_release(read);
        unlink(path);
        CHECK(snap_image_read("/nonexistent-tmt-dir/x.png", &scale) == NULL);
        CHECK_NEAR(scale, 1.0, 0.01);
        CHECK(snap_image_read(NULL, NULL) == NULL);

        // Pasteboard: what Snap copies, Snap reads back; an empty one has no image.
        NSString *name = [NSString stringWithFormat:@"com.tmt.test.snap.receipt.%d", getpid()];
        NSPasteboard *pb = [NSPasteboard pasteboardWithName:name];
        [pb clearContents];
        CHECK(snap_image_from_pasteboard(name.UTF8String, &scale) == NULL);
        [pb setString:@"not an image" forType:NSPasteboardTypeString];
        CHECK(snap_image_from_pasteboard(name.UTF8String, &scale) == NULL);
        CHECK(snap_image_copy_to_pasteboard(bill, 2.0, NULL, name.UTF8String) == SNAP_OK);
        SnapImage *pasted = snap_image_from_pasteboard(name.UTF8String, &scale);
        CHECK(pasted != NULL);
        CHECK(snap_image_width(pasted) == 200 && snap_image_height(pasted) == 300);
        CHECK_NEAR(scale, 2.0, 0.01);
        snap_image_release(pasted);
        [pb releaseGlobally];

        snap_image_release(framed);
        snap_image_release(bill);
    }
    return TEST_RESULT();
}
