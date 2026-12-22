// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import "ClipAppColor.h"

#import "ClipPasteboardWatcher.h"

#include "clip_color.h"

static const NSInteger kSampleSize = 32;     // icon is analysed at 32x32 pixels
// Gradient ends, as contrast against white: the start (under the text) stays
// vivid, the text shadow covers the gap; the end is the deep WCAG AA shade.
static const double kStartContrast = 2.2;
static const double kEndContrast = 4.5;

@implementation ClipAppColor

+ (NSCache<NSString *, id> *)cache
{
    static NSCache<NSString *, id> *cache;
    static dispatch_once_t onceToken;
    dispatch_once(&onceToken, ^{
        cache = [[NSCache alloc] init];
    });
    return cache;
}

/// Draws the icon into a private non-premultiplied RGBA bitmap and runs the
/// core colour logic on it: [start, end] of the header gradient, or nil when
/// the icon has no usable colour.
+ (nullable NSArray<NSColor *> *)analyzeIcon:(NSImage *)icon
{
    NSBitmapImageRep *rep = [[NSBitmapImageRep alloc] initWithBitmapDataPlanes:NULL
                                                                    pixelsWide:kSampleSize
                                                                    pixelsHigh:kSampleSize
                                                                 bitsPerSample:8
                                                               samplesPerPixel:4
                                                                      hasAlpha:YES
                                                                      isPlanar:NO
                                                                colorSpaceName:NSDeviceRGBColorSpace
                                                                  bitmapFormat:0
                                                                   bytesPerRow:kSampleSize * 4
                                                                  bitsPerPixel:32];
    // Graphics contexts only draw into premultiplied bitmaps; un-premultiplied
    // below, since the core expects straight alpha.
    NSGraphicsContext *context = rep ? [NSGraphicsContext graphicsContextWithBitmapImageRep:rep] : nil;
    if (!context)
        return nil;
    [NSGraphicsContext saveGraphicsState];
    NSGraphicsContext.currentContext = context;
    [icon drawInRect:NSMakeRect(0, 0, kSampleSize, kSampleSize)
            fromRect:NSZeroRect
           operation:NSCompositingOperationCopy
            fraction:1.0];
    [context flushGraphics];
    [NSGraphicsContext restoreGraphicsState];

    uint8_t *pixels = rep.bitmapData;
    for (NSInteger i = 0; i < kSampleSize * kSampleSize; i++) {
        uint8_t *p = pixels + i * 4;
        if (p[3] == 0 || p[3] == 255)
            continue;
        for (int c = 0; c < 3; c++)
            p[c] = (uint8_t)MIN(255, (p[c] * 255 + p[3] / 2) / p[3]);
    }

    ClipRGB dominant;
    if (!clip_color_dominant(pixels, (size_t)(kSampleSize * kSampleSize), &dominant))
        return nil;
    ClipRGB start = clip_color_ensure_contrast_with_white(dominant, kStartContrast);
    ClipRGB end = clip_color_ensure_contrast_with_white(dominant, kEndContrast);
    return @[ [NSColor colorWithSRGBRed:start.r green:start.g blue:start.b alpha:1.0],
              [NSColor colorWithSRGBRed:end.r green:end.g blue:end.b alpha:1.0] ];
}

+ (nullable NSArray<NSColor *> *)headerGradientForBundleID:(NSString *)bundleID
{
    if (bundleID.length == 0 || [bundleID isEqualToString:ClipPasteboardWatcher.otherDeviceSourceID])
        return nil;
    id cached = [self.cache objectForKey:bundleID];
    if (cached)
        return cached == NSNull.null ? nil : cached;

    NSURL *url = [NSWorkspace.sharedWorkspace URLForApplicationWithBundleIdentifier:bundleID];
    NSImage *icon = url ? [NSWorkspace.sharedWorkspace iconForFile:url.path] : nil;
    NSArray<NSColor *> *gradient = icon ? [self analyzeIcon:icon] : nil;
    [self.cache setObject:gradient ?: NSNull.null forKey:bundleID];
    return gradient;
}

@end
