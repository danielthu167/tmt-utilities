// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import "ClipPasteboardWatcher.h"
#import "ClipTerminalPaste.h"

#import <ImageIO/ImageIO.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>

#include "clip_kind.h"
#include "clip_paste.h"
#include "clip_remote.h"
#include "clip_text.h"
#include "clip_types.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>

static NSPasteboardType const kConcealedType = @"org.nspasteboard.ConcealedType";
static NSPasteboardType const kTransientType = @"org.nspasteboard.TransientType";
/// Present on items that arrived through Universal Clipboard.
static NSPasteboardType const kRemoteClipboardType = @"com.apple.is-remote-clipboard";
/// nspasteboard.org convention: the writer's bundle id, set by apps that copy
/// without activating (menu bar tools, including our own Snap).
static NSPasteboardType const kSourceType = @"org.nspasteboard.source";

/// Grapheme cluster count (composed character sequences), not UTF-16 length:
/// an emoji or accented character composed of several UTF-16 units must
/// still count as one character in the footer.
static NSUInteger grapheme_cluster_count(NSString *text)
{
    __block NSUInteger count = 0;
    [text enumerateSubstringsInRange:NSMakeRange(0, text.length)
                              options:NSStringEnumerationByComposedCharacterSequences
                           usingBlock:^(NSString *substring, NSRange substringRange, NSRange enclosingRange, BOOL *stop) {
        (void)substring;
        (void)substringRange;
        (void)enclosingRange;
        (void)stop;
        count++;
    }];
    return count;
}

@implementation ClipCapture
@end

/// Makes PNG / TIFF from the original image bytes only when a reader asks:
/// re-encoding a phone photo takes seconds and its TIFF is tens of MB, too much
/// for every copy. The pasteboard does not document keeping its provider alive,
/// so the one live provider is held here until the pasteboard is done with it.
@interface ClipImageDataProvider : NSObject <NSPasteboardItemDataProvider>
- (instancetype)initWithImageData:(NSData *)data;
@end

static ClipImageDataProvider *s_liveImageProvider;

@implementation ClipImageDataProvider {
    NSData *_data;
    NSBitmapImageRep *_rep;   // decoded on the first request
}

- (instancetype)initWithImageData:(NSData *)data
{
    if ((self = [super init]))
        _data = [data copy];
    return self;
}

- (void)pasteboard:(nullable NSPasteboard *)pasteboard
                  item:(NSPasteboardItem *)item
    provideDataForType:(NSPasteboardType)type
{
    (void)pasteboard;
    if (!_rep)
        _rep = [NSBitmapImageRep imageRepWithData:_data];
    NSData *out = nil;
    if ([type isEqualToString:NSPasteboardTypePNG])
        out = [_rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
    else if ([type isEqualToString:NSPasteboardTypeTIFF])
        out = _rep.TIFFRepresentation;
    if (out)
        [item setData:out forType:type];
}

- (void)pasteboardFinishedWithDataProvider:(NSPasteboard *)pasteboard
{
    (void)pasteboard;
    // This may arrive off the main thread; the reference is only touched on main.
    dispatch_async(dispatch_get_main_queue(), ^{
        if (s_liveImageProvider == self)
            s_liveImageProvider = nil;
    });
}

@end

/// Pixel size read from the image header, without decoding it. Zero when `data`
/// is not an image ImageIO knows.
static void image_pixel_size(NSData *data, uint32_t *width, uint32_t *height)
{
    *width = 0;
    *height = 0;
    CGImageSourceRef source = CGImageSourceCreateWithData((__bridge CFDataRef)data, NULL);
    if (!source)
        return;
    NSDictionary *props = CFBridgingRelease(CGImageSourceCopyPropertiesAtIndex(source, 0, NULL));
    CFRelease(source);
    *width = [props[(__bridge NSString *)kCGImagePropertyPixelWidth] unsignedIntValue];
    *height = [props[(__bridge NSString *)kCGImagePropertyPixelHeight] unsignedIntValue];
}

/// An app qualifies as a capture source when it is a regular (Dock-visible)
/// app, has a bundle id, and is not this process itself -- so a momentarily
/// frontmost helper (a notification banner, an input method, our own panel)
/// never becomes the recorded source.
static BOOL app_qualifies_as_source(NSRunningApplication *app)
{
    return app != nil && app.activationPolicy == NSApplicationActivationPolicyRegular &&
        app.bundleIdentifier.length > 0 &&
        app.processIdentifier != NSProcessInfo.processInfo.processIdentifier;
}

@implementation ClipPasteboardWatcher {
    void (^_handler)(ClipCapture *);
    NSTimer *_timer;
    NSInteger _lastChangeCount;
    NSString *_lastSourceBundleID;   // last-activated qualifying regular app
    // A copied image with no file: Photos and Finder only paste a file, while Chrome pastes a
    // file URL as a file upload and web pages reject it. The file is added only while one of
    // those apps is frontmost and removed again when another app is.
    ClipCapture *_fileImageCapture;
    NSInteger _fileImageCount;       // pasteboard changeCount holding that image
    BOOL _fileImageHasFile;
}

/// Apps that paste a copied image only as a file (clip_paste_target_wants_file).
static BOOL app_wants_image_file(NSString *bundleID)
{
    return clip_paste_target_wants_file(bundleID.UTF8String) != 0;
}

+ (NSPasteboardType)ownMarkerType
{
    return @"com.tmt.utilities.clip";
}

- (instancetype)initWithHandler:(void (^)(ClipCapture *))handler
{
    if ((self = [super init]))
        _handler = [handler copy];
    return self;
}

- (void)dealloc
{
    [_timer invalidate];
    [NSWorkspace.sharedWorkspace.notificationCenter removeObserver:self
                                                               name:NSWorkspaceDidActivateApplicationNotification
                                                             object:nil];
}

- (void)start
{
    if (_timer)
        return;
    // Existing content is not history: start from the current count.
    _lastChangeCount = NSPasteboard.generalPasteboard.changeCount;
    if (app_qualifies_as_source(NSWorkspace.sharedWorkspace.frontmostApplication))
        _lastSourceBundleID = NSWorkspace.sharedWorkspace.frontmostApplication.bundleIdentifier;
    [NSWorkspace.sharedWorkspace.notificationCenter addObserver:self
                                                        selector:@selector(applicationActivated:)
                                                            name:NSWorkspaceDidActivateApplicationNotification
                                                          object:nil];
    _timer = [NSTimer timerWithTimeInterval:0.5 target:self selector:@selector(tick:) userInfo:nil repeats:YES];
    _timer.tolerance = 0.05;
    [NSRunLoop.mainRunLoop addTimer:_timer forMode:NSRunLoopCommonModes];
}

- (void)stop
{
    [_timer invalidate];
    _timer = nil;
    [NSWorkspace.sharedWorkspace.notificationCenter removeObserver:self
                                                               name:NSWorkspaceDidActivateApplicationNotification
                                                             object:nil];
}

/// Tracks the last-activated *regular* app so a transient frontmost process at
/// the moment of the actual copy (a notification banner, Spotlight, etc.)
/// never gets recorded as the source (review: wrong source app on capture).
- (void)applicationActivated:(NSNotification *)notification
{
    NSRunningApplication *app = notification.userInfo[NSWorkspaceApplicationKey];
    if (app_qualifies_as_source(app))
        _lastSourceBundleID = app.bundleIdentifier;
    [self matchImageFileToApp:app.bundleIdentifier];
}

/// Adds or removes the copied image's file to suit `bundleID`; a no-op once anything else was
/// copied (changeCount moved on) or when the pasteboard already matches.
- (void)matchImageFileToApp:(NSString *)bundleID
{
    NSPasteboard *pb = NSPasteboard.generalPasteboard;
    if (!_fileImageCapture || pb.changeCount != _fileImageCount) {
        _fileImageCapture = nil;
        return;
    }
    BOOL want = app_wants_image_file(bundleID);
    if (want == _fileImageHasFile)
        return;
    if ([self addImageFileToPasteboard:pb capture:_fileImageCapture changeCount:_fileImageCount withFile:want]) {
        _fileImageHasFile = want;
        _fileImageCount = pb.changeCount;
        _lastChangeCount = pb.changeCount;   // our own write, not a new copy
    }
}

- (void)tick:(NSTimer *)timer
{
    (void)timer;
    [self pollNow];
}

- (void)pollNow
{
    if (!_timer)
        return;   // not started, or stopped
    NSPasteboard *pb = NSPasteboard.generalPasteboard;
    NSInteger count = pb.changeCount;
    if (count == _lastChangeCount)
        return;
    _lastChangeCount = count;
    if (_paused)
        return;

    NSArray<NSPasteboardType> *types = pb.types;
    if ([types containsObject:kTransientType] || [types containsObject:ClipPasteboardWatcher.ownMarkerType])
        return;

    // Several photos copied on an iPhone/iPad: one Image card each, and readable copies on the
    // pasteboard so terminals and editors can paste every one.
    NSArray<ClipCapture *> *photos = [self remotePhotoCapturesFrom:pb];
    if (photos) {
        for (ClipCapture *photo in photos) {
            photo.sourceBundleID = ClipPasteboardWatcher.otherDeviceSourceID;
            _handler(photo);
        }
        [self putRemotePhotos:photos onPasteboard:pb changeCount:count];
        return;
    }

    ClipCapture *capture;
    if ([types containsObject:kConcealedType]) {
        // A password manager's secret: only one-line text that can be a Password.
        if (!_capturePasswords)
            return;
        capture = [ClipPasteboardWatcher passwordCaptureFromString:[pb stringForType:NSPasteboardTypeString]];
    } else {
        // File URLs first (Finder copy) so a copied image file classifies as
        // Image/File rather than falling through to text/image heuristics; then
        // text (Excel/Pages/Keynote put text plus a rendered image on the
        // pasteboard, and the text is what the user copied); then image data.
        capture = [self fileCaptureFrom:pb] ?: [self textCaptureFrom:pb]
                  ?: [self imageCaptureFrom:pb types:types];
    }
    if (!capture)
        return;
    // The last-activated regular app, not frontmostApplication at tick time:
    // a notification banner or other transient process can be frontmost for
    // the 0-0.5 s between the copy and this tick.
    capture.sourceBundleID = _lastSourceBundleID;
    // An explicit source marker beats the activation guess: the writer may
    // never have activated (e.g. a Snap copy from our own menu bar process).
    NSString *declaredSource = [types containsObject:kSourceType] ? [pb stringForType:kSourceType] : nil;
    if (declaredSource.length > 0)
        capture.sourceBundleID = declaredSource;
    // Universal Clipboard (copied on an iPhone/iPad/other Mac): the frontmost
    // Mac app is not the source, and file URLs point at a temporary
    // useractivityd folder macOS deletes later, so no "original path" either.
    if ([types containsObject:kRemoteClipboardType] || capture.fromOtherDevice) {
        capture.sourceBundleID = ClipPasteboardWatcher.otherDeviceSourceID;
        capture.originalPath = nil;
    }
    _handler(capture);
    // A photo from a phone arrives as a file URL in a folder other apps cannot
    // read; put the image data next to it so terminals and editors can paste it.
    if (capture.fromOtherDevice)
        [ClipPasteboardWatcher addImageDataToPasteboard:pb capture:capture];
    else if (capture.kind == ClipCaptureKindImage && !capture.originalPath &&
             ![types containsObject:NSPasteboardTypeFileURL] &&
             ![types containsObject:kRemoteClipboardType] &&   // keep another device's item as it came
             _copiedImageDirectory.length > 0) {
        _fileImageCapture = capture;
        _fileImageCount = count;
        _fileImageHasFile = NO;
        [self matchImageFileToApp:NSWorkspace.sharedWorkspace.frontmostApplication.bundleIdentifier];
    }
}

/// Image data with no file (e.g. "Copy image" in a browser or Teams): Photos
/// only imports a pasted file, so keep every type the source wrote and, with
/// `withFile`, add the image as a file. Skipped when anything else was copied meanwhile.
- (BOOL)addImageFileToPasteboard:(NSPasteboard *)pb capture:(ClipCapture *)capture changeCount:(NSInteger)count
                        withFile:(BOOL)withFile
{
    NSArray<NSPasteboardItem *> *items = pb.pasteboardItems;
    if (items.count != 1 || pb.changeCount != count || capture.data.length == 0)
        return NO;
    NSPasteboardItem *source = items.firstObject;
    NSPasteboardItem *item = [[NSPasteboardItem alloc] init];
    // Only the readers' common types: asking for every type makes the source
    // render each one (multi-MB TIFF/BMP/PSD), and promise types copied as
    // bytes would become dead promises.
    NSArray<NSPasteboardType> *kept = @[ NSPasteboardTypePNG, NSPasteboardTypeTIFF, NSPasteboardTypeHTML,
                                        NSPasteboardTypeURL, NSPasteboardTypeString, kSourceType ];
    BOOL hasPNG = [source.types containsObject:NSPasteboardTypePNG];
    for (NSPasteboardType type in kept) {
        if (![source.types containsObject:type])
            continue;
        if (hasPNG && [type isEqualToString:NSPasteboardTypeTIFF])
            continue;   // PNG already carries the pixels; TIFF can be tens of MB

        NSData *data = [source dataForType:type];
        if (data)
            [item setData:data forType:type];
    }

    if (withFile) {
        NSFileManager *fm = NSFileManager.defaultManager;
        NSString *dir = _copiedImageDirectory;
        [fm removeItemAtPath:dir error:NULL];
        if (![fm createDirectoryAtPath:dir withIntermediateDirectories:YES attributes:nil error:NULL])
            return NO;
        NSDateFormatter *format = [[NSDateFormatter alloc] init];
        format.locale = [NSLocale localeWithLocaleIdentifier:@"en_US_POSIX"];
        format.dateFormat = @"yyyy-MM-dd HH.mm.ss";
        NSString *name = [NSString stringWithFormat:@"Image %@.png", [format stringFromDate:[NSDate date]]];
        NSURL *url = [NSURL fileURLWithPath:[dir stringByAppendingPathComponent:name]];
        if (![capture.data writeToURL:url atomically:YES])   // capture.data is the PNG kept for history
            return NO;
        [item setString:url.absoluteString forType:NSPasteboardTypeFileURL];
    }
    [item setData:[NSData data] forType:ClipPasteboardWatcher.ownMarkerType];

    if (pb.changeCount != count)
        return NO;
    [pb clearContents];
    return [pb writeObjects:@[ item ]];
}

+ (BOOL)addImageDataToPasteboard:(NSPasteboard *)pb capture:(ClipCapture *)capture
{
    NSURL *source = capture.sourceURL;
    if (!source.isFileURL)
        return NO;
    // Still the captured item? Anything the user copied meanwhile replaced this URL.
    // One file only: rewriting a several-photo copy would drop all but one.
    NSArray<NSURL *> *urls = [pb readObjectsForClasses:@[ NSURL.class ]
                                                options:@{ NSPasteboardURLReadingFileURLsOnlyKey: @YES }];
    if (urls.count != 1 || !urls.firstObject.path || ![urls.firstObject.path isEqualToString:source.path])
        return NO;
    // Reading the file below takes time; a copy made meanwhile bumps this.
    NSInteger checkedCount = pb.changeCount;
    BOOL hasImageData = NO;
    for (NSPasteboardType type in pb.types) {
        if ([[UTType typeWithIdentifier:type] conformsToType:UTTypeImage]) {
            hasImageData = YES;
            break;
        }
    }
    UTType *fileType = [UTType typeWithFilenameExtension:source.pathExtension];
    if (!clip_remote_should_add_image_data(capture.fromOtherDevice, [fileType conformsToType:UTTypeImage],
                                           hasImageData))
        return NO;

    NSNumber *fileSize = nil;
    [source getResourceValue:&fileSize forKey:NSURLFileSizeKey error:nil];
    if (!clip_remote_source_fits(fileSize.unsignedLongLongValue))
        return NO;
    // Fails without Full Disk Access (the capture then carries remoteFileUnreadable).
    NSData *original = [NSData dataWithContentsOfURL:source options:0 error:nil];
    uint32_t width = 0;
    uint32_t height = 0;
    if (original)
        image_pixel_size(original, &width, &height);
    if (!clip_remote_source_fits(original.length) || width == 0 || height == 0)
        return NO;

    // Original bytes first (smaller, keeps EXIF) for readers that take them.
    NSPasteboardItem *item = [[NSPasteboardItem alloc] init];
    [item setData:original forType:fileType.identifier];
    [item setString:source.absoluteString forType:NSPasteboardTypeFileURL];
    [item setData:[NSData data] forType:ClipPasteboardWatcher.ownMarkerType];
    NSMutableArray<NSPasteboardType> *promised = [NSMutableArray array];
    if (![fileType.identifier isEqualToString:NSPasteboardTypePNG]) {
        if (capture.kind == ClipCaptureKindImage && capture.data.length > 0)
            [item setData:capture.data forType:NSPasteboardTypePNG];   // already encoded for history
        else
            [promised addObject:NSPasteboardTypePNG];
    }
    if (![fileType.identifier isEqualToString:NSPasteboardTypeTIFF] && clip_remote_tiff_fits(width, height))
        [promised addObject:NSPasteboardTypeTIFF];
    ClipImageDataProvider *provider = nil;
    if (promised.count > 0) {
        provider = [[ClipImageDataProvider alloc] initWithImageData:original];
        [item setDataProvider:provider forTypes:promised];
    }

    if (pb.changeCount != checkedCount)
        return NO;
    // This Mac only: sending it back through Universal Clipboard would replace
    // the other device's clipboard with our copy of its own item.
    [pb prepareForNewContentsWithOptions:NSPasteboardContentsCurrentHostOnly];
    if (![pb writeObjects:@[ item ]])
        return NO;
    if (provider)
        s_liveImageProvider = provider;
    return YES;
}

+ (NSString *)otherDeviceSourceID
{
    return @"com.tmt.utilities.clip.other-device";
}

/// Files handed over by Universal Clipboard live in useractivityd's
/// shared-pasteboard container.
static BOOL is_universal_clipboard_url(NSURL *url)
{
    return [url.path containsString:@"/group.com.apple.coreservices.useractivityd/"];
}

/// YES when opening path for reading is refused by privacy (EPERM/EACCES); NO when it opens
/// or fails for another reason.
static BOOL open_is_denied(const char *path)
{
    if (!path)
        return NO;
    int fd = open(path, O_RDONLY);
    if (fd >= 0) {
        close(fd);
        return NO;
    }
    return errno == EPERM || errno == EACCES;
}

+ (BOOL)isUnreadableRemoteImageURL:(NSURL *)url
{
    if (!url.isFileURL || !is_universal_clipboard_url(url))
        return NO;
    // By extension: reading the file's metadata may be denied too.
    UTType *type = [UTType typeWithFilenameExtension:url.pathExtension];
    if (![type conformsToType:UTTypeImage])
        return NO;
    return open_is_denied(url.fileSystemRepresentation);
}

/// YES when listing `path` is not denied (EPERM/EACCES); NO for a missing folder too, so the
/// caller can try the next one. *exists tells which.
static BOOL list_is_allowed(NSString *path, BOOL *exists)
{
    DIR *dir = opendir(path.fileSystemRepresentation);
    int err = dir ? 0 : errno;
    if (dir)
        closedir(dir);
    *exists = dir != NULL || (err != ENOENT && err != ENOTDIR);
    return dir != NULL;
}

+ (BOOL)hasFullDiskAccess
{
    // Listing a folder only Full Disk Access opens goes through TCC (opening TCC.db does not,
    // so it reported access while photo reads were denied). The Universal Clipboard folder is
    // the one Clip reads; Safari's folder exists on every Mac and is protected the same way.
    NSString *home = NSHomeDirectory();
    for (NSString *rel in @[ @"Library/Group Containers/group.com.apple.coreservices.useractivityd",
                             @"Library/Safari" ]) {
        BOOL exists = NO;
        BOOL allowed = list_is_allowed([home stringByAppendingPathComponent:rel], &exists);
        if (exists)
            return allowed;
    }
    return YES;   // neither folder exists: nothing to read, do not block Clip
}

+ (NSPasteboardType)concealedType
{
    return kConcealedType;
}

/// Password capture for concealed text, or nil when it cannot be a Password
/// (clip_kind_password_ok: one line, no edge whitespace, length cap).
+ (nullable ClipCapture *)passwordCaptureFromString:(nullable NSString *)text
{
    NSData *data = [text dataUsingEncoding:NSUTF8StringEncoding];
    NSUInteger chars = text ? grapheme_cluster_count(text) : 0;
    if (!data || !clip_kind_password_ok(data.bytes, data.length, (uint32_t)MIN(chars, (NSUInteger)UINT32_MAX)))
        return nil;
    ClipCapture *capture = [[ClipCapture alloc] init];
    capture.kind = ClipCaptureKindPassword;
    capture.data = data;
    capture.charCount = chars;
    capture.lineCount = 1;
    return capture;
}

- (nullable ClipCapture *)textCaptureFrom:(NSPasteboard *)pb
{
    return [ClipPasteboardWatcher textCaptureFromString:[pb stringForType:NSPasteboardTypeString]];
}

+ (nullable ClipCapture *)textCaptureFromString:(nullable NSString *)text
{
    if (text.length == 0)
        return nil;

    // A single http(s) URL with no whitespace classifies as Link.
    NSString *trimmed = [text stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
    BOOL isLink = NO;
    if (trimmed.length > 0 &&
        [trimmed rangeOfCharacterFromSet:NSCharacterSet.whitespaceAndNewlineCharacterSet].location == NSNotFound) {
        NSURL *url = [NSURL URLWithString:trimmed];
        NSString *scheme = url.scheme.lowercaseString;
        if (url.host.length > 0 && ([scheme isEqualToString:@"http"] || [scheme isEqualToString:@"https"]))
            isLink = YES;
    }

    // Link payload is the trimmed URL (review minor 1); Text keeps the text verbatim.
    NSString *payload = isLink ? trimmed : text;
    NSData *data = [payload dataUsingEncoding:NSUTF8StringEncoding];
    if (!data || data.length > CLIP_MAX_ITEM_BYTES)
        return nil;

    ClipCapture *capture = [[ClipCapture alloc] init];
    capture.kind = isLink ? ClipCaptureKindLink : ClipCaptureKindText;
    capture.data = data;
    capture.charCount = grapheme_cluster_count(payload);
    capture.lineCount = clip_text_line_count((const char *)data.bytes, data.length);
    return capture;
}

/// Finder copy: one or more file URLs. A single image file that decodes and
/// fits the size cap becomes Image; otherwise the URLs become a File capture.
/// Two or more readable Universal Clipboard photos, each as an Image capture in copy order;
/// nil otherwise (one photo, another kind of file, an unreadable or undecodable one).
- (nullable NSArray<ClipCapture *> *)remotePhotoCapturesFrom:(NSPasteboard *)pb
{
    NSArray<NSURL *> *urls = [pb readObjectsForClasses:@[ NSURL.class ]
                                                options:@{ NSPasteboardURLReadingFileURLsOnlyKey: @YES }];
    if (urls.count < 2)
        return nil;
    NSMutableArray<ClipCapture *> *captures = [NSMutableArray arrayWithCapacity:urls.count];
    for (NSURL *url in urls) {
        if (!url.isFileURL || !is_universal_clipboard_url(url) ||
            ![[UTType typeWithFilenameExtension:url.pathExtension] conformsToType:UTTypeImage] ||
            [ClipPasteboardWatcher isUnreadableRemoteImageURL:url])
            return nil;
        ClipCapture *capture = [self scaledImageCaptureFromFileURL:url];
        if (!capture)
            return nil;
        capture.fromOtherDevice = YES;
        capture.sourceURL = url;
        capture.originalPath = nil;   // macOS deletes the useractivityd folder later
        [captures addObject:capture];
    }
    return captures;
}

/// Replaces the photos' unreadable Universal Clipboard URLs with readable PNG copies, one item
/// per photo plus the paths line terminals paste (ClipTerminalPaste). Skipped when anything
/// else was copied meanwhile.
- (void)putRemotePhotos:(NSArray<ClipCapture *> *)photos onPasteboard:(NSPasteboard *)pb
            changeCount:(NSInteger)count
{
    if (_copiedImageDirectory.length == 0)
        return;
    NSString *dir = [_copiedImageDirectory stringByAppendingPathComponent:@"photos"];
    NSFileManager *fm = NSFileManager.defaultManager;
    [fm removeItemAtPath:dir error:NULL];
    if (![fm createDirectoryAtPath:dir withIntermediateDirectories:YES attributes:nil error:NULL])
        return;
    NSMutableArray<NSData *> *pngs = [NSMutableArray arrayWithCapacity:photos.count];
    for (ClipCapture *photo in photos)
        [pngs addObject:photo.data];
    NSArray<NSPasteboardItem *> *items = [ClipTerminalPaste itemsForImagePNGs:pngs directory:dir];
    if (items.count == 0 || pb.changeCount != count)
        return;
    [items.firstObject setData:[NSData data] forType:ClipPasteboardWatcher.ownMarkerType];
    [pb clearContents];
    [pb writeObjects:items];
    _lastChangeCount = pb.changeCount;   // our own write
}

- (nullable ClipCapture *)fileCaptureFrom:(NSPasteboard *)pb
{
    NSArray<NSURL *> *urls = [pb readObjectsForClasses:@[ NSURL.class ]
                                                options:@{ NSPasteboardURLReadingFileURLsOnlyKey: @YES }];
    if (urls.count == 0)
        return nil;
    BOOL fromOtherDevice = is_universal_clipboard_url(urls.firstObject);
    // Before the count/size checks: a large photo or several photos hit the same wall.
    BOOL unreadable = fromOtherDevice && [ClipPasteboardWatcher isUnreadableRemoteImageURL:urls.firstObject];

    if (urls.count == 1) {
        NSURL *url = urls.firstObject;
        NSNumber *fileSize = nil;
        UTType *type = nil;
        [url getResourceValue:&fileSize forKey:NSURLFileSizeKey error:nil];
        [url getResourceValue:&type forKey:NSURLContentTypeKey error:nil];
        // A readable Universal Clipboard photo is an Image even without a content type or
        // when over the history cap (scaled to fit).
        BOOL remoteImage = fromOtherDevice && !unreadable &&
                           [[UTType typeWithFilenameExtension:url.pathExtension] conformsToType:UTTypeImage];
        if (remoteImage && !type)
            type = [UTType typeWithFilenameExtension:url.pathExtension];
        BOOL sizeFits = remoteImage ? (fileSize == nil || clip_remote_source_fits(fileSize.unsignedLongLongValue))
                                    : fileSize.unsignedLongLongValue <= CLIP_MAX_ITEM_BYTES;
        if ([type conformsToType:UTTypeImage] && sizeFits) {
            ClipCapture *imageCapture = [self imageCaptureFromFileURL:url scaleToFit:remoteImage];
            if (imageCapture) {
                imageCapture.fromOtherDevice = fromOtherDevice;
                imageCapture.remoteFileUnreadable = unreadable;
                imageCapture.sourceURL = url;
                return imageCapture;
            }
            // Decoding failed: fall through to a File capture below.
        }
    }

    NSMutableArray<NSString *> *lines = [NSMutableArray arrayWithCapacity:urls.count];
    for (NSURL *url in urls)
        [lines addObject:url.absoluteString];
    NSData *data = [[lines componentsJoinedByString:@"\n"] dataUsingEncoding:NSUTF8StringEncoding];
    if (!data || data.length > CLIP_MAX_ITEM_BYTES)
        return nil;
    ClipCapture *capture = [[ClipCapture alloc] init];
    capture.kind = ClipCaptureKindFile;
    capture.data = data;
    capture.charCount = urls.count;
    capture.fromOtherDevice = fromOtherDevice;
    capture.remoteFileUnreadable = unreadable;
    capture.sourceURL = urls.firstObject;
    return capture;
}

/// Decodes a single image file (e.g. a Finder-copied PNG/JPEG) and re-encodes
/// it as PNG, the same on-disk format used for pasteboard image data. Returns
/// nil when the file cannot be decoded as an image.
/// scaleToFit: a photo from another device, see scaledImageCaptureFromFileURL:.
- (nullable ClipCapture *)imageCaptureFromFileURL:(NSURL *)url scaleToFit:(BOOL)scaleToFit
{
    if (scaleToFit)
        return [self scaledImageCaptureFromFileURL:url];
    NSImageRep *decoded = [NSBitmapImageRep imageRepWithContentsOfURL:url];
    NSBitmapImageRep *rep = [decoded isKindOfClass:NSBitmapImageRep.class] ? (NSBitmapImageRep *)decoded : nil;
    if (!rep) {
        NSImage *image = [[NSImage alloc] initWithContentsOfURL:url];
        NSData *tiff = image.TIFFRepresentation;
        rep = tiff ? [NSBitmapImageRep imageRepWithData:tiff] : nil;
    }
    NSData *png = rep ? [rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}] : nil;
    NSInteger width = rep.pixelsWide, height = rep.pixelsHigh;
    if (!rep || !png || png.length > CLIP_MAX_ITEM_BYTES)
        return nil;
    ClipCapture *capture = [[ClipCapture alloc] init];
    capture.kind = ClipCaptureKindImage;
    capture.data = png;
    capture.pixelWidth = (NSUInteger)width;
    capture.pixelHeight = (NSUInteger)height;
    capture.originalPath = url.path;
    return capture;
}

/// A photo from another device (often 12-48 MP HEIC): the pixel size comes from the file's
/// metadata and a single thumbnail is sized to fit the history cap, so the full image is never
/// decoded and PNG-encoded on the main thread. Halved again (up to 3 times) if still too big.
- (nullable ClipCapture *)scaledImageCaptureFromFileURL:(NSURL *)url
{
    CGImageSourceRef source = CGImageSourceCreateWithURL((__bridge CFURLRef)url, NULL);
    if (!source)
        return nil;
    NSDictionary *props = CFBridgingRelease(CGImageSourceCopyPropertiesAtIndex(source, 0, NULL));
    NSInteger width = [props[(id)kCGImagePropertyPixelWidth] integerValue];
    NSInteger height = [props[(id)kCGImagePropertyPixelHeight] integerValue];
    NSInteger orientation = [props[(id)kCGImagePropertyOrientation] integerValue];
    if (orientation >= 5 && orientation <= 8) { // rotated 90°: the thumbnail is upright
        NSInteger swap = width;
        width = height;
        height = swap;
    }
    NSData *png = nil;
    if (width > 0 && height > 0) {
        // A PNG photo runs about 3 bytes per pixel: aim for half the cap in pixels.
        double fit = sqrt((double)CLIP_MAX_ITEM_BYTES / 6.0 / ((double)width * (double)height));
        NSInteger maxSide = (NSInteger)(MAX(width, height) * MIN(fit, 1.0));
        for (int step = 0; step <= 3 && (!png || png.length > CLIP_MAX_ITEM_BYTES); step++) {
            NSDictionary *options = @{
                (id)kCGImageSourceCreateThumbnailFromImageAlways: @YES,
                (id)kCGImageSourceCreateThumbnailWithTransform: @YES,
                (id)kCGImageSourceThumbnailMaxPixelSize: @(MAX(maxSide >> step, 1)),
            };
            CGImageRef small = CGImageSourceCreateThumbnailAtIndex(source, 0, (__bridge CFDictionaryRef)options);
            if (!small)
                break;
            png = [[[NSBitmapImageRep alloc] initWithCGImage:small] representationUsingType:NSBitmapImageFileTypePNG
                                                                                 properties:@{}];
            CGImageRelease(small);
        }
    }
    CFRelease(source);
    if (!png || png.length > CLIP_MAX_ITEM_BYTES)
        return nil;
    ClipCapture *capture = [[ClipCapture alloc] init];
    capture.kind = ClipCaptureKindImage;
    capture.data = png;
    capture.pixelWidth = (NSUInteger)width;
    capture.pixelHeight = (NSUInteger)height;
    capture.originalPath = url.path;
    return capture;
}

/// Used only when there are no file URLs and no text (fileCaptureFrom: and
/// textCaptureFrom: both run first). The file-URL guard below is defensive:
/// Finder puts the file icon as TIFF next to the file URL, which must not be
/// captured as if it were the copied image.
- (nullable ClipCapture *)imageCaptureFrom:(NSPasteboard *)pb types:(NSArray<NSPasteboardType> *)types
{
    if ([types containsObject:NSPasteboardTypeFileURL])
        return nil;
    NSData *png = [pb dataForType:NSPasteboardTypePNG];
    NSBitmapImageRep *rep = nil;
    if (png) {
        rep = [NSBitmapImageRep imageRepWithData:png];
    } else {
        NSData *tiff = [pb dataForType:NSPasteboardTypeTIFF];
        if (!tiff)
            return nil;
        rep = [NSBitmapImageRep imageRepWithData:tiff];
        png = [rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
    }
    if (!rep || !png || png.length > CLIP_MAX_ITEM_BYTES)
        return nil;
    ClipCapture *capture = [[ClipCapture alloc] init];
    capture.kind = ClipCaptureKindImage;
    capture.data = png;
    capture.pixelWidth = (NSUInteger)rep.pixelsWide;
    capture.pixelHeight = (NSUInteger)rep.pixelsHigh;
    return capture;
}

@end
