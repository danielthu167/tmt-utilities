// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "snap_macos.h"
#include "snap_platform.h"
#include "test_util.h"

#include <CoreGraphics/CoreGraphics.h>
#include <ImageIO/ImageIO.h>
#include <stdlib.h>
#include <unistd.h>

static CGImageRef make_image(size_t w, size_t h)
{
    CGColorSpaceRef space = CGColorSpaceCreateDeviceRGB();
    CGContextRef ctx = CGBitmapContextCreate(NULL, w, h, 8, 0, space, (CGBitmapInfo)kCGImageAlphaPremultipliedLast);
    CGContextSetRGBFillColor(ctx, 1, 0, 0, 1);
    CGContextFillRect(ctx, CGRectMake(0, 0, (CGFloat)w, (CGFloat)h));
    CGImageRef image = CGBitmapContextCreateImage(ctx);
    CGContextRelease(ctx);
    CGColorSpaceRelease(space);
    return image;
}

static void read_size(const char *path, size_t *w, size_t *h)
{
    *w = *h = 0;
    CFURLRef url = CFURLCreateFromFileSystemRepresentation(NULL, (const UInt8 *)path, (CFIndex)strlen(path), false);
    CGImageSourceRef src = CGImageSourceCreateWithURL(url, NULL);
    CFRelease(url);
    if (!src)
        return;
    CGImageRef img = CGImageSourceCreateImageAtIndex(src, 0, NULL);
    if (img) {
        *w = CGImageGetWidth(img);
        *h = CGImageGetHeight(img);
        CGImageRelease(img);
    }
    CFRelease(src);
}

static double dpi_of_source(CGImageSourceRef src)
{
    double dpi = 0;
    if (!src)
        return 0;
    CFDictionaryRef props = CGImageSourceCopyPropertiesAtIndex(src, 0, NULL);
    if (props) {
        CFNumberRef n = CFDictionaryGetValue(props, kCGImagePropertyDPIWidth);
        if (n)
            CFNumberGetValue(n, kCFNumberDoubleType, &dpi);
        CFRelease(props);
    }
    CFRelease(src);
    return dpi;
}

static double read_dpi(const char *path)
{
    CFURLRef url = CFURLCreateFromFileSystemRepresentation(NULL, (const UInt8 *)path, (CFIndex)strlen(path), false);
    CGImageSourceRef src = CGImageSourceCreateWithURL(url, NULL);
    CFRelease(url);
    return dpi_of_source(src);
}

static double png_data_dpi(const SnapImage *image, double scale)
{
    CFDataRef data = snap_image_png_data(image, scale);
    if (!data)
        return 0;
    double dpi = dpi_of_source(CGImageSourceCreateWithData(data, NULL));
    CFRelease(data);
    return dpi;
}

/* RGBA of the centre pixel, drawn into a known format. */
static void centre_pixel(const SnapImage *image, uint8_t rgba[4])
{
    CGColorSpaceRef space = CGColorSpaceCreateDeviceRGB();
    CGContextRef ctx = CGBitmapContextCreate(rgba, 1, 1, 8, 4, space, (CGBitmapInfo)kCGImageAlphaPremultipliedLast);
    CGImageRef cg = snap_image_cgimage(image);
    double w = (double)CGImageGetWidth(cg), h = (double)CGImageGetHeight(cg);
    CGContextDrawImage(ctx, CGRectMake(-w / 2, -h / 2, w, h), cg);
    CGContextRelease(ctx);
    CGColorSpaceRelease(space);
}

int main(void)
{
    CGImageRef source = make_image(40, 30);
    SnapImage *image = snap_image_create_with_cgimage(source);
    CGImageRelease(source);   /* SnapImage keeps its own reference. */
    CHECK(image != NULL);
    CHECK(snap_image_width(image) == 40);
    CHECK(snap_image_height(image) == 30);
    CHECK(snap_image_cgimage(image) != NULL);

    SnapPixelRect r = { 10, 5, 20, 10 };
    SnapImage *crop = snap_image_crop(image, r);
    CHECK(crop != NULL);
    CHECK(snap_image_width(crop) == 20);
    CHECK(snap_image_height(crop) == 10);

    SnapPixelRect outside = { 100, 100, 5, 5 };
    CHECK(snap_image_crop(image, outside) == NULL);
    SnapPixelRect empty = { 0, 0, 0, 5 };
    CHECK(snap_image_crop(image, empty) == NULL);
    CHECK(snap_image_crop(NULL, r) == NULL);

    const char *tmp = getenv("TMPDIR");
    char path[1024];
    snprintf(path, sizeof(path), "%s/tmt-snap-test-%d.png", tmp ? tmp : "/tmp", (int)getpid());
    CHECK(snap_image_write_png(crop, path, 2.0) == SNAP_OK);
    size_t w, h;
    read_size(path, &w, &h);
    CHECK(w == 20 && h == 10);
    unlink(path);

    CHECK(snap_image_write_png(crop, "/nonexistent-tmt-dir/x.png", 1.0) == SNAP_ERR_IO);
    CHECK(snap_image_write_png(NULL, path, 1.0) == SNAP_ERR_INVALID);

    SnapImage *down = snap_image_scale(crop, 10, 5);
    CHECK(down != NULL);
    CHECK(snap_image_width(down) == 10 && snap_image_height(down) == 5);
    SnapImage *up = snap_image_scale(crop, 40, 20);
    CHECK(up != NULL);
    CHECK(snap_image_width(up) == 40 && snap_image_height(up) == 20);
    uint8_t px[4] = { 0, 0, 0, 0 };
    centre_pixel(up, px);
    CHECK(px[0] >= 250 && px[1] <= 5 && px[2] <= 5);
    CHECK(snap_image_scale(NULL, 10, 5) == NULL);
    CHECK(snap_image_scale(crop, 0, 5) == NULL);
    CHECK(snap_image_scale(crop, 10, 0) == NULL);
    CHECK(snap_image_scale(crop, SNAP_OUTPUT_MAX_SIDE + 1, 5) == NULL);

    /* DPI in saved files (regression guard) and in clipboard PNG data. */
    CHECK(snap_image_write_png(down, path, 1.0) == SNAP_OK);
    CHECK_NEAR(read_dpi(path), 72.0, 0.01);
    CHECK(snap_image_write_png(down, path, 2.0) == SNAP_OK);
    CHECK_NEAR(read_dpi(path), 144.0, 0.01);
    unlink(path);
    /* AppKit leaves out the DPI chunk at 72 (readers assume 72). */
    double dpi1 = png_data_dpi(down, 1.0);
    CHECK(dpi1 == 0.0 || fabs(dpi1 - 72.0) < 0.01);
    CHECK_NEAR(png_data_dpi(down, 2.0), 144.0, 0.01);
    CHECK(snap_image_png_data(NULL, 1.0) == NULL);

    snap_image_release(up);
    snap_image_release(down);
    snap_image_release(crop);
    snap_image_release(image);
    snap_image_release(NULL);
    return TEST_RESULT();
}
