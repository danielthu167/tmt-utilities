// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import <Accelerate/Accelerate.h>
#import <AppKit/AppKit.h>
#import <ImageIO/ImageIO.h>
#import <ScreenCaptureKit/ScreenCaptureKit.h>

#include "snap_macos.h"

#include <stdlib.h>
#include <string.h>
#include <unistd.h>

struct SnapImage {
    CGImageRef image;
};

SnapImage *snap_image_create_with_cgimage(CGImageRef image)
{
    if (!image)
        return NULL;
    SnapImage *out = calloc(1, sizeof(*out));
    if (!out)
        return NULL;
    out->image = CGImageRetain(image);
    return out;
}

CGImageRef snap_image_cgimage(const SnapImage *image)
{
    return image ? image->image : NULL;
}

void snap_image_release(SnapImage *image)
{
    if (!image)
        return;
    CGImageRelease(image->image);
    free(image);
}

uint32_t snap_image_width(const SnapImage *image)
{
    return image ? (uint32_t)CGImageGetWidth(image->image) : 0;
}

uint32_t snap_image_height(const SnapImage *image)
{
    return image ? (uint32_t)CGImageGetHeight(image->image) : 0;
}

int snap_platform_supported(void)
{
    if (@available(macOS 14.0, *))
        return 1;
    return 0;
}

int snap_permission_granted(void)
{
    return CGPreflightScreenCaptureAccess() ? 1 : 0;
}

int snap_permission_request(void)
{
    return CGRequestScreenCaptureAccess() ? 1 : 0;
}

/* ScreenCaptureKit completes on its own queue; the contract is the UI thread. */
static void deliver(SnapCaptureCallback cb, void *ctx, CGImageRef image, int status, NSError *error)
{
    NSString *detail = error.localizedDescription;
    if (image)
        CGImageRetain(image);
    dispatch_async(dispatch_get_main_queue(), ^{
        SnapImage *snap = snap_image_create_with_cgimage(image);
        if (image)
            CGImageRelease(image);
        int result = status;
        if (result == SNAP_OK && !snap)
            result = SNAP_ERR_CAPTURE;
        cb(snap, result, detail.UTF8String, ctx);
    });
}

void snap_capture_display(uint32_t display_id, uint32_t width_px, uint32_t height_px,
                          SnapCaptureCallback cb, void *ctx)
{
    SnapRect whole = { 0, 0, 0, 0 };   // w == 0: the whole display
    snap_capture_display_rect(display_id, whole, width_px, height_px, NULL, 0, cb, ctx);
}

void snap_capture_display_rect(uint32_t display_id, SnapRect source, uint32_t width_px, uint32_t height_px,
                               const uint32_t *exclude_window_ids, size_t exclude_count,
                               SnapCaptureCallback cb, void *ctx)
{
    // Copied now: the caller's array need not outlive this call.
    NSMutableSet<NSNumber *> *excludeIDs = [NSMutableSet setWithCapacity:exclude_count];
    for (size_t i = 0; i < exclude_count; i++)
        [excludeIDs addObject:@(exclude_window_ids[i])];
    if (@available(macOS 14.0, *)) {
        [SCShareableContent getShareableContentExcludingDesktopWindows:NO
                                                   onScreenWindowsOnly:YES
                                                     completionHandler:^(SCShareableContent *content, NSError *error) {
            if (!content) {
                deliver(cb, ctx, NULL, SNAP_ERR_CAPTURE, error);
                return;
            }
            SCDisplay *display = nil;
            for (SCDisplay *candidate in content.displays) {
                if (candidate.displayID == display_id)
                    display = candidate;
            }
            if (!display) {
                deliver(cb, ctx, NULL, SNAP_ERR_NO_DISPLAY, nil);
                return;
            }
            // Keep everything on screen (our menu bar item and Clip picker too);
            // only the selection overlays are left out.
            NSMutableArray<SCWindow *> *excluded = [NSMutableArray array];
            for (SCWindow *window in content.windows) {
                if ([excludeIDs containsObject:@(window.windowID)])
                    [excluded addObject:window];
            }
            SCContentFilter *filter = [[SCContentFilter alloc] initWithDisplay:display excludingWindows:excluded];
            SCStreamConfiguration *config = [[SCStreamConfiguration alloc] init];
            if (source.w > 0 && source.h > 0)
                config.sourceRect = CGRectMake(source.x, source.y, source.w, source.h);
            config.width = width_px;
            config.height = height_px;
            config.showsCursor = NO;
            config.captureResolution = SCCaptureResolutionBest;
            [SCScreenshotManager captureImageWithFilter:filter
                                          configuration:config
                                      completionHandler:^(CGImageRef image, NSError *captureError) {
                deliver(cb, ctx, image, image ? SNAP_OK : SNAP_ERR_CAPTURE, captureError);
            }];
        }];
    } else {
        deliver(cb, ctx, NULL, SNAP_ERR_UNSUPPORTED, nil);
    }
}

static int element_frame(AXUIElementRef element, SnapRect *out);

/// Short Accessibility timeout for every element, not just one app: set on the
/// system-wide element it becomes the process default, so a hung app cannot
/// stall a parent walk (or the Dock lookup on the main thread).
static void ax_short_timeout_once(void)
{
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        AXUIElementRef systemWide = AXUIElementCreateSystemWide();
        if (systemWide) {
            AXUIElementSetMessagingTimeout(systemWide, 0.05f);
            CFRelease(systemWide);
        }
    });
}

/// 1 when bounds covers (nearly) a whole display: an invisible system layer
/// such as the Dock's screen-sized window, never something to highlight.
static int covers_display(CGRect bounds)
{
    CGDirectDisplayID displays[16];
    uint32_t count = 0;
    if (CGGetActiveDisplayList(16, displays, &count) != kCGErrorSuccess)
        return 0;
    for (uint32_t i = 0; i < count; i++) {
        CGRect d = CGDisplayBounds(displays[i]);
        CGRect overlap = CGRectIntersection(d, bounds);
        if (!CGRectIsNull(overlap) &&
            overlap.size.width * overlap.size.height >= 0.9 * d.size.width * d.size.height)
            return 1;
    }
    return 0;
}

/// The visible Dock bar (its item list) inside the Dock's screen-sized window,
/// via Accessibility; 0 without permission or when hidden.
static int dock_bar_frame(pid_t dock, SnapRect *out)
{
    if (!AXIsProcessTrusted())
        return 0;
    ax_short_timeout_once();
    AXUIElementRef app = AXUIElementCreateApplication(dock);
    if (!app)
        return 0;
    int found = 0;
    CFTypeRef children = NULL;
    if (AXUIElementCopyAttributeValue(app, kAXChildrenAttribute, &children) == kAXErrorSuccess &&
        CFGetTypeID(children) == CFArrayGetTypeID()) {
        for (CFIndex i = 0; i < CFArrayGetCount(children) && !found; i++) {
            AXUIElementRef child = (AXUIElementRef)CFArrayGetValueAtIndex(children, i);
            CFTypeRef role = NULL;
            if (AXUIElementCopyAttributeValue(child, kAXRoleAttribute, &role) == kAXErrorSuccess && role &&
                CFGetTypeID(role) == CFStringGetTypeID() && CFEqual(role, kAXListRole))
                found = element_frame(child, out) && out->w > 0 && out->h > 0;
            if (role)
                CFRelease(role);
        }
    }
    if (children)
        CFRelease(children);
    CFRelease(app);
    return found;
}

size_t snap_list_windows(SnapWindowInfo *out, size_t capacity,
                         const uint32_t *exclude_window_ids, size_t exclude_count,
                         const uint32_t *pinned_window_ids, size_t pinned_count)
{
    CFArrayRef list = CGWindowListCopyWindowInfo(kCGWindowListOptionOnScreenOnly | kCGWindowListExcludeDesktopElements,
                                                 kCGNullWindowID);
    if (!list)
        return 0;
    size_t n = 0;
    for (NSDictionary *info in (__bridge NSArray *)list) {
        if (n >= capacity)
            break;
        uint32_t wid = [info[(__bridge NSString *)kCGWindowNumber] unsignedIntValue];
        NSInteger layer = [info[(__bridge NSString *)kCGWindowLayer] integerValue];
        double alpha = [info[(__bridge NSString *)kCGWindowAlpha] doubleValue];
        if (snap_window_id_in(exclude_window_ids, exclude_count, wid))
            continue;
        int pinned = snap_window_id_in(pinned_window_ids, pinned_count, wid);
        // The menu bar and its status items: hovering them means the whole display.
        if (!pinned && (layer == kCGMainMenuWindowLevel || layer == kCGStatusWindowLevel))
            continue;
        if (snap_window_filter(layer, kCGNormalWindowLevel, kCGScreenSaverWindowLevel, alpha, 0, pinned) ==
            SNAP_FILTER_SKIP)
            continue;
        CGRect bounds;
        if (!CGRectMakeWithDictionaryRepresentation((__bridge CFDictionaryRef)info[(__bridge NSString *)kCGWindowBounds], &bounds) ||
            bounds.size.width <= 0 || bounds.size.height <= 0)
            continue;
        pid_t pid = [info[(__bridge NSString *)kCGWindowOwnerPID] intValue];
        int32_t flags = 0;
        // Above normal windows and screen-sized: an invisible system layer that
        // would swallow every hit. The Dock's one stands in for the Dock bar.
        // Pinned windows never get here.
        if (!pinned && layer > kCGNormalWindowLevel &&
            snap_window_filter(layer, kCGNormalWindowLevel, kCGScreenSaverWindowLevel, alpha,
                               covers_display(bounds), 0) == SNAP_FILTER_SYSTEM_LAYER) {
            NSString *owner = info[(__bridge NSString *)kCGWindowOwnerName];
            SnapRect bar;
            if (![owner isEqualToString:@"Dock"] || !dock_bar_frame(pid, &bar))
                continue;
            bounds = CGRectMake(bar.x, bar.y, bar.w, bar.h);
            flags = SNAP_WINDOW_AREA_ONLY;
        }
        out[n].id = wid;
        out[n].frame = (SnapRect){ bounds.origin.x, bounds.origin.y, bounds.size.width, bounds.size.height };
        out[n].pid = pid;
        if (layer > kCGNormalWindowLevel && !(flags & SNAP_WINDOW_AREA_ONLY))
            flags |= SNAP_WINDOW_FLOATING;
        out[n].flags = flags;
        out[n].body_y = 0;
        n++;
    }
    CFRelease(list);
    // One app drawing one window as several (Chrome's tabs and toolbar): one pick.
    return snap_window_merge_stacks(out, n);
}

/// BGRA premultiplied sRGB bitmap (alpha is byte 3 of each pixel); NULL on failure.
static CGContextRef bgra_bitmap(size_t w, size_t h)
{
    CGColorSpaceRef space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    if (!space)
        return NULL;
    CGContextRef bitmap = CGBitmapContextCreate(NULL, w, h, 8, w * 4, space,
                                                (CGBitmapInfo)kCGImageAlphaPremultipliedFirst |
                                                    kCGBitmapByteOrder32Little);
    CGColorSpaceRelease(space);
    return bitmap;
}

/// image with its corners cut to a radius-r rounded rect (transparent outside). +1 retained, NULL on failure.
static CGImageRef round_corners(CGImageRef image, CGFloat r)
{
    size_t w = CGImageGetWidth(image), h = CGImageGetHeight(image);
    CGContextRef bitmap = bgra_bitmap(w, h);
    if (!bitmap)
        return NULL;
    CGRect all = CGRectMake(0, 0, w, h);
    CGPathRef path = CGPathCreateWithRoundedRect(all, r, r, NULL);
    CGContextAddPath(bitmap, path);
    CGContextClip(bitmap);
    CGContextDrawImage(bitmap, all, image);
    CGPathRelease(path);
    CGImageRef out = CGBitmapContextCreateImage(bitmap);
    CGContextRelease(bitmap);
    return out;
}

/// The capture cropped to the window's visible shape: transparent margin and
/// a popover's arrow dropped, rounded corners transparent (cut here when the
/// window paints a square backdrop behind them). +1 retained; the original,
/// retained, when the pixels cannot be read.
static CGImageRef trim_to_window_shape(CGImageRef image, double scale)
{
    // Window and popover corners are far smaller than this.
    const double maxRadius = 40.0 * (scale > 0 ? scale : 1.0);
    size_t w = CGImageGetWidth(image), h = CGImageGetHeight(image);
    CGContextRef bitmap = bgra_bitmap(w, h);
    SnapPixelRect r;
    int32_t radius = 0;
    int keyed = 0, found = 0;
    if (bitmap) {
        CGContextDrawImage(bitmap, CGRectMake(0, 0, w, h), image);
        const uint8_t *data = CGBitmapContextGetData(bitmap);
        found = data && snap_shape_trim(data, CGBitmapContextGetBytesPerRow(bitmap), (int32_t)w, (int32_t)h,
                                        SNAP_TRIM_ALPHA_MIN, &r, &radius, &keyed);
        CGContextRelease(bitmap);
    }
    if (!found)
        return CGImageRetain(image);
    CGImageRef cropped = ((size_t)r.w == w && (size_t)r.h == h)
        ? CGImageRetain(image)
        : CGImageCreateWithImageInRect(image, CGRectMake(r.x, r.y, r.w, r.h));
    if (!cropped)
        return CGImageRetain(image);
    if (!keyed || radius <= 0)
        return cropped;
    CGImageRef rounded = round_corners(cropped, radius < maxRadius ? radius : maxRadius);
    if (!rounded)
        return cropped;
    CGImageRelease(cropped);
    return rounded;
}

void snap_capture_window(uint32_t window_id, double scale, SnapCaptureCallback cb, void *ctx)
{
    if (@available(macOS 14.0, *)) {
        // Off-screen-only false: a window covered by others is still found.
        [SCShareableContent getShareableContentExcludingDesktopWindows:NO
                                                   onScreenWindowsOnly:NO
                                                     completionHandler:^(SCShareableContent *content, NSError *error) {
            if (!content) {
                deliver(cb, ctx, NULL, SNAP_ERR_CAPTURE, error);
                return;
            }
            SCWindow *window = nil;
            for (SCWindow *candidate in content.windows) {
                if (candidate.windowID == window_id)
                    window = candidate;
            }
            if (!window) {
                deliver(cb, ctx, NULL, SNAP_ERR_CAPTURE, nil);   // closed since the click
                return;
            }
            SCContentFilter *filter = [[SCContentFilter alloc] initWithDesktopIndependentWindow:window];
            SCStreamConfiguration *config = [[SCStreamConfiguration alloc] init];
            config.width = (size_t)lround(window.frame.size.width * scale);
            config.height = (size_t)lround(window.frame.size.height * scale);
            config.showsCursor = NO;
            config.ignoreShadowsSingleWindow = YES;
            config.shouldBeOpaque = NO;
            config.captureResolution = SCCaptureResolutionBest;
            [SCScreenshotManager captureImageWithFilter:filter
                                          configuration:config
                                      completionHandler:^(CGImageRef image, NSError *captureError) {
                CGImageRef tight = image ? trim_to_window_shape(image, scale) : NULL;
                deliver(cb, ctx, tight, tight ? SNAP_OK : SNAP_ERR_CAPTURE, captureError);
                if (tight)
                    CGImageRelease(tight);
            }];
        }];
    } else {
        deliver(cb, ctx, NULL, SNAP_ERR_UNSUPPORTED, nil);
    }
}

static SnapElementKind element_kind(CFStringRef role)
{
    if (!role)
        return SNAP_ELEMENT_CONTAINER;
    if (CFEqual(role, kAXWindowRole) || CFEqual(role, CFSTR("AXPopover")))
        return SNAP_ELEMENT_WINDOW;
    // The window's top toolbar means the window; a panel's action bar does not
    // (decided in snap_element_pick by where it sits).
    if (CFEqual(role, kAXToolbarRole))
        return SNAP_ELEMENT_TOOLBAR;
    static const CFStringRef kLeaves[] = {
        kAXButtonRole, kAXStaticTextRole, kAXImageRole, kAXCheckBoxRole, kAXRadioButtonRole,
        kAXMenuButtonRole, kAXPopUpButtonRole, CFSTR("AXLink"), kAXMenuItemRole,
        kAXDisclosureTriangleRole, kAXIncrementorRole, kAXSliderRole,
    };
    for (size_t i = 0; i < sizeof(kLeaves) / sizeof(kLeaves[0]); i++) {
        if (CFEqual(role, kLeaves[i]))
            return SNAP_ELEMENT_LEAF;
    }
    return SNAP_ELEMENT_CONTAINER;
}

static int element_frame(AXUIElementRef element, SnapRect *out)
{
    CFTypeRef pos = NULL, size = NULL;
    CGPoint p;
    CGSize s;
    int ok = AXUIElementCopyAttributeValue(element, kAXPositionAttribute, &pos) == kAXErrorSuccess &&
             AXUIElementCopyAttributeValue(element, kAXSizeAttribute, &size) == kAXErrorSuccess &&
             CFGetTypeID(pos) == AXValueGetTypeID() && CFGetTypeID(size) == AXValueGetTypeID() &&
             AXValueGetValue(pos, kAXValueTypeCGPoint, &p) && AXValueGetValue(size, kAXValueTypeCGSize, &s);
    if (pos)
        CFRelease(pos);
    if (size)
        CFRelease(size);
    if (ok)
        *out = (SnapRect){ p.x, p.y, s.width, s.height };
    return ok;
}

/// Electron apps (VS Code, Slack…) expose their tree only when asked; once per
/// process. Called on the element queue only.
static void expose_tree_once(AXUIElementRef app, int32_t pid)
{
    static int32_t seen[64];
    static size_t seenCount;
    for (size_t i = 0; i < seenCount; i++) {
        if (seen[i] == pid)
            return;
    }
    if (seenCount < sizeof(seen) / sizeof(seen[0]))
        seen[seenCount++] = pid;
    AXUIElementSetAttributeValue(app, CFSTR("AXManualAccessibility"), kCFBooleanTrue);
}

int snap_element_at(int32_t pid, SnapPoint global, SnapRect window, int floating, SnapRect *out)
{
    double bodyMargin = floating ? SNAP_WINDOW_BODY_MARGIN : 0;
    // Our own windows: a hit-test in this process would land on the selection
    // overlay on top of everything, so they stay window-level.
    if (pid <= 0 || pid == getpid() || !AXIsProcessTrusted())
        return 0;
    ax_short_timeout_once();
    // Hit-test inside that app only: our own overlays can never answer.
    AXUIElementRef app = AXUIElementCreateApplication(pid);
    if (!app)
        return 0;
    expose_tree_once(app, pid);
    AXUIElementRef element = NULL;
    SnapElementNode chain[16];
    size_t count = 0;
    if (AXUIElementCopyElementAtPosition(app, (float)global.x, (float)global.y, &element) == kAXErrorSuccess) {
        while (element && count < sizeof(chain) / sizeof(chain[0])) {
            CFTypeRef role = NULL;
            AXUIElementCopyAttributeValue(element, kAXRoleAttribute, &role);
            SnapElementKind kind = element_kind(role && CFGetTypeID(role) == CFStringGetTypeID() ? role : NULL);
            if (role)
                CFRelease(role);
            SnapRect frame;
            if (element_frame(element, &frame))
                chain[count++] = (SnapElementNode){ kind, frame };
            if (kind == SNAP_ELEMENT_WINDOW)
                break;
            // Each level costs three round trips to the app: stop once a region
            // is picked and its parent is known (the header rule looks one up).
            int picked = snap_element_pick(chain, count, window, SNAP_ELEMENT_MIN_SIDE, bodyMargin);
            if (picked >= 0 && (size_t)picked + 1 < count)
                break;
            CFTypeRef parent = NULL;
            AXUIElementCopyAttributeValue(element, kAXParentAttribute, &parent);
            CFRelease(element);
            element = (AXUIElementRef)parent;
        }
    }
    if (element)
        CFRelease(element);
    CFRelease(app);
    int picked = snap_element_pick(chain, count, window, SNAP_ELEMENT_MIN_SIDE, bodyMargin);
    if (picked < 0)
        return 0;
    *out = chain[picked].frame;
    return 1;
}

SnapImage *snap_image_crop(const SnapImage *image, SnapPixelRect rect)
{
    if (!image || !snap_pixel_rect_is_valid(rect))
        return NULL;
    CGRect bounds = CGRectMake(0, 0, CGImageGetWidth(image->image), CGImageGetHeight(image->image));
    CGRect wanted = CGRectIntersection(bounds, CGRectMake(rect.x, rect.y, rect.w, rect.h));
    if (CGRectIsEmpty(wanted))
        return NULL;
    CGImageRef cropped = CGImageCreateWithImageInRect(image->image, wanted);
    SnapImage *out = snap_image_create_with_cgimage(cropped);
    CGImageRelease(cropped);
    return out;
}

SnapImage *snap_image_scale(const SnapImage *image, uint32_t width, uint32_t height)
{
    if (!image || width == 0 || height == 0 || width > SNAP_OUTPUT_MAX_SIDE || height > SNAP_OUTPUT_MAX_SIDE)
        return NULL;
    // 32bpp ARGB needs an RGB space; anything else (grey, none) goes through sRGB.
    CGColorSpaceRef space = CGImageGetColorSpace(image->image);
    if (space && CGColorSpaceGetModel(space) == kCGColorSpaceModelRGB)
        CGColorSpaceRetain(space);
    else
        space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    if (!space)
        return NULL;
    vImage_CGImageFormat format = {
        .bitsPerComponent = 8,
        .bitsPerPixel = 32,
        .colorSpace = space,
        .bitmapInfo = (CGBitmapInfo)kCGImageAlphaPremultipliedFirst | kCGBitmapByteOrder32Little,
        .version = 0,
        .decode = NULL,
        .renderingIntent = kCGRenderingIntentDefault,
    };
    vImage_Buffer in = { 0 }, out = { 0 };
    CGImageRef scaled = NULL;
    if (vImageBuffer_InitWithCGImage(&in, &format, NULL, image->image, kvImageNoFlags) == kvImageNoError &&
        vImageBuffer_Init(&out, height, width, 32, kvImageNoFlags) == kvImageNoError &&
        vImageScale_ARGB8888(&in, &out, NULL, kvImageHighQualityResampling) == kvImageNoError) {
        vImage_Error err = kvImageNoError;
        scaled = vImageCreateCGImageFromBuffer(&out, &format, NULL, NULL, kvImageNoFlags, &err);
    }
    free(in.data);
    free(out.data);
    CGColorSpaceRelease(space);
    SnapImage *result = snap_image_create_with_cgimage(scaled);
    if (scaled)
        CGImageRelease(scaled);
    return result;
}

int snap_image_write_png(const SnapImage *image, const char *path, double scale)
{
    if (!image || !path)
        return SNAP_ERR_INVALID;
    CFURLRef url = CFURLCreateFromFileSystemRepresentation(NULL, (const UInt8 *)path, (CFIndex)strlen(path), false);
    CGImageDestinationRef dest = url ? CGImageDestinationCreateWithURL(url, CFSTR("public.png"), 1, NULL) : NULL;
    if (url)
        CFRelease(url);
    if (!dest)
        return SNAP_ERR_IO;
    double dpi = 72.0 * (scale > 0 ? scale : 1.0);
    NSDictionary *props = @{
        (__bridge NSString *)kCGImagePropertyDPIWidth: @(dpi),
        (__bridge NSString *)kCGImagePropertyDPIHeight: @(dpi),
    };
    CGImageDestinationAddImage(dest, image->image, (__bridge CFDictionaryRef)props);
    bool ok = CGImageDestinationFinalize(dest);
    CFRelease(dest);
    return ok ? SNAP_OK : SNAP_ERR_IO;
}

/// Rep whose point size (pixels / scale) gives its PNG/TIFF data the DPI.
static NSBitmapImageRep *rep_with_scale(const SnapImage *image, double scale)
{
    NSBitmapImageRep *rep = [[NSBitmapImageRep alloc] initWithCGImage:image->image];
    if (rep && scale > 0)
        rep.size = NSMakeSize(rep.pixelsWide / scale, rep.pixelsHigh / scale);
    return rep;
}

CFDataRef snap_image_png_data(const SnapImage *image, double scale)
{
    if (!image)
        return NULL;
    NSData *png = [rep_with_scale(image, scale) representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
    return png ? (CFDataRef)CFBridgingRetain(png) : NULL;
}

int snap_image_copy_to_pasteboard(const SnapImage *image, double scale, const char *file_path,
                                  const char *pasteboard_name)
{
    if (!image)
        return SNAP_ERR_INVALID;
    NSBitmapImageRep *rep = rep_with_scale(image, scale);
    NSData *png = [rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
    NSData *tiff = rep.TIFFRepresentation;
    if (!png)
        return SNAP_ERR_IO;
    // PNG and TIFF only. The nspasteboard.org source marker names this app as the writer: it
    // copies from a menu bar process that never activates, so clipboard managers cannot infer
    // the source.
    NSPasteboardItem *item = [[NSPasteboardItem alloc] init];
    if (![item setData:png forType:NSPasteboardTypePNG])
        return SNAP_ERR_IO;
    if (tiff)
        [item setData:tiff forType:NSPasteboardTypeTIFF];
    NSString *bundleID = NSBundle.mainBundle.bundleIdentifier;
    if (bundleID.length > 0)
        [item setString:bundleID forType:@"org.nspasteboard.source"];
    // No file URL: Chrome pastes one (in any item) as a file upload that web pages such as
    // Google Translate reject. Clip adds the file while Photos or Finder is frontmost.
    (void)file_path;
    NSMutableArray<NSPasteboardItem *> *items = [NSMutableArray arrayWithObject:item];
    NSPasteboard *pb = pasteboard_name ? [NSPasteboard pasteboardWithName:@(pasteboard_name)]
                                       : NSPasteboard.generalPasteboard;
    [pb clearContents];
    return [pb writeObjects:items] ? SNAP_OK : SNAP_ERR_IO;
}

int snap_image_copy_to_clipboard(const SnapImage *image, double scale, const char *file_path)
{
    return snap_image_copy_to_pasteboard(image, scale, file_path, NULL);
}

#pragma mark - Reading images, receipt frame

/// First image of src and its pixels per point (DPI / 72, 1 without DPI). Consumes src.
static SnapImage *image_from_source(CGImageSourceRef src, double *scale)
{
    if (scale)
        *scale = 1.0;
    if (!src)
        return NULL;
    CGImageRef cg = CGImageSourceGetCount(src) > 0 ? CGImageSourceCreateImageAtIndex(src, 0, NULL) : NULL;
    CFDictionaryRef props = cg ? CGImageSourceCopyPropertiesAtIndex(src, 0, NULL) : NULL;
    if (props && scale) {
        CFNumberRef n = CFDictionaryGetValue(props, kCGImagePropertyDPIWidth);
        double dpi = 0;
        if (n && CFNumberGetValue(n, kCFNumberDoubleType, &dpi) && dpi >= 72.0 && dpi <= 72.0 * 8)
            *scale = dpi / 72.0;
    }
    if (props)
        CFRelease(props);
    CFRelease(src);
    SnapImage *out = snap_image_create_with_cgimage(cg);
    if (cg)
        CGImageRelease(cg);
    return out;
}

SnapImage *snap_image_read(const char *path, double *scale)
{
    if (scale)
        *scale = 1.0;
    if (!path)
        return NULL;
    CFURLRef url = CFURLCreateFromFileSystemRepresentation(NULL, (const UInt8 *)path, (CFIndex)strlen(path), false);
    CGImageSourceRef src = url ? CGImageSourceCreateWithURL(url, NULL) : NULL;
    if (url)
        CFRelease(url);
    return image_from_source(src, scale);
}

SnapImage *snap_image_from_pasteboard(const char *pasteboard_name, double *scale)
{
    if (scale)
        *scale = 1.0;
    NSPasteboard *pb = pasteboard_name ? [NSPasteboard pasteboardWithName:@(pasteboard_name)]
                                       : NSPasteboard.generalPasteboard;
    NSData *data = [pb dataForType:NSPasteboardTypePNG] ?: [pb dataForType:NSPasteboardTypeTIFF];
    if (!data)
        return NULL;
    return image_from_source(CGImageSourceCreateWithData((__bridge CFDataRef)data, NULL), scale);
}

SnapImage *snap_image_from_clipboard(double *scale)
{
    return snap_image_from_pasteboard(NULL, scale);
}

static CGColorRef receipt_color(SnapReceiptColor c)
{
    return CGColorCreateSRGB(c.r, c.g, c.b, c.a);
}

SnapImage *snap_image_receipt(const SnapImage *image)
{
    if (!image)
        return NULL;
    size_t w = CGImageGetWidth(image->image), h = CGImageGetHeight(image->image);
    SnapReceiptLayout layout;
    if (w > SNAP_OUTPUT_MAX_SIDE || h > SNAP_OUTPUT_MAX_SIDE ||
        !snap_receipt_layout((uint32_t)w, (uint32_t)h, &layout))
        return NULL;
    size_t count = snap_receipt_outline_count(&layout);
    SnapPoint *pts = malloc(count * sizeof(*pts));
    CGContextRef ctx = pts ? bgra_bitmap(layout.canvas_w, layout.canvas_h) : NULL;
    if (!ctx || snap_receipt_outline(&layout, pts, count) != count) {
        free(pts);
        if (ctx)
            CGContextRelease(ctx);
        return NULL;
    }
    // Layout coordinates are top-left: flip once. Shadow offsets ignore the CTM (y up).
    CGContextTranslateCTM(ctx, 0, layout.canvas_h);
    CGContextScaleCTM(ctx, 1, -1);
    CGContextSetInterpolationQuality(ctx, kCGInterpolationHigh);

    CGColorRef background = receipt_color(snap_receipt_background());
    CGColorRef paper = receipt_color(snap_receipt_paper());
    CGColorRef shadow = receipt_color(snap_receipt_shadow());
    CGContextSetFillColorWithColor(ctx, background);
    CGContextFillRect(ctx, CGRectMake(0, 0, layout.canvas_w, layout.canvas_h));

    CGMutablePathRef outline = CGPathCreateMutable();
    CGPathMoveToPoint(outline, NULL, pts[0].x, pts[0].y);
    for (size_t i = 1; i < count; i++)
        CGPathAddLineToPoint(outline, NULL, pts[i].x, pts[i].y);
    CGPathCloseSubpath(outline);
    free(pts);

    CGContextSaveGState(ctx);
    CGContextSetShadowWithColor(ctx, CGSizeMake(0, -layout.shadow_dy), layout.shadow_blur, shadow);
    CGContextSetFillColorWithColor(ctx, paper);
    CGContextAddPath(ctx, outline);
    CGContextFillPath(ctx);
    CGContextRestoreGState(ctx);

    // The image on the paper, never over a torn edge; drawn upright in the flipped space.
    CGContextSaveGState(ctx);
    CGContextAddPath(ctx, outline);
    CGContextClip(ctx);
    CGContextTranslateCTM(ctx, layout.content_x, layout.content_y + (CGFloat)h);
    CGContextScaleCTM(ctx, 1, -1);
    CGContextDrawImage(ctx, CGRectMake(0, 0, w, h), image->image);
    CGContextRestoreGState(ctx);

    CGPathRelease(outline);
    CGColorRelease(background);
    CGColorRelease(paper);
    CGColorRelease(shadow);
    CGImageRef framed = CGBitmapContextCreateImage(ctx);
    CGContextRelease(ctx);
    SnapImage *out = snap_image_create_with_cgimage(framed);
    if (framed)
        CGImageRelease(framed);
    return out;
}
