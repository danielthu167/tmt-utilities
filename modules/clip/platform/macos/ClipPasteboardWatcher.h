// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import <AppKit/AppKit.h>

NS_ASSUME_NONNULL_BEGIN

typedef NS_ENUM(NSInteger, ClipCaptureKind) {
    ClipCaptureKindText = 1,
    ClipCaptureKindImage = 2,
    ClipCaptureKindLink = 3,   /* single http(s) URL; data = UTF-8 URL */
    ClipCaptureKindFile = 4,   /* data = UTF-8 file URLs, one per line */
    ClipCaptureKindPassword = 5, /* concealed one-line text (clip_kind_password_ok); data = UTF-8 */
};

/// One new pasteboard item, already normalized (UTF-8 text or PNG).
@interface ClipCapture : NSObject
@property (nonatomic) ClipCaptureKind kind;
@property (nonatomic, copy) NSData *data;
/// Text/link: grapheme cluster count (not UTF-16 length). File: file count.
@property (nonatomic) NSUInteger charCount;
/// Text/link: number of lines in `data` (clip_text_line_count). Unused otherwise.
@property (nonatomic) NSUInteger lineCount;
@property (nonatomic) NSUInteger pixelWidth;
@property (nonatomic) NSUInteger pixelHeight;
@property (nonatomic, copy, nullable) NSString *sourceBundleID;
/// Set only when the item is an image decoded from a single Finder file
/// (imageCaptureFromFileURL:scaleToFit:); nil for everything else, including File
/// captures (their payload already has the URLs).
@property (nonatomic, copy, nullable) NSString *originalPath;
/// Came through Universal Clipboard (iPhone, iPad or another Mac).
@property (nonatomic) BOOL fromOtherDevice;
/// File and file-decoded Image captures: the first file URL the item carried.
/// Kept for Universal Clipboard items, whose originalPath is cleared.
@property (nonatomic, copy, nullable) NSURL *sourceURL;
/// A Universal Clipboard image file Clip could not open (isUnreadableRemoteImageURL:,
/// usually no Full Disk Access). The capture is still recorded, as a File.
@property (nonatomic) BOOL remoteFileUnreadable;
@end

/// Polls NSPasteboard.changeCount on the main run loop (0.5 s). Content is
/// read only when the count changes. Skips transient items, items Clip wrote
/// itself (ownMarkerType), and anything over 10 MB. Concealed items (password
/// managers) become a Password capture when capturePasswords is on and the
/// text passes clip_kind_password_ok; otherwise they are skipped.
///
/// Classification order on each change: (1) file URLs on the pasteboard
/// (Finder copy) — a single image file decodes to Image, anything else is
/// File; (2) text that is a single http(s) URL is Link; (3) other text is
/// Text; (4) image data without text is Image. After the handler, an image
/// from another device gets its image data put back on the pasteboard
/// (addImageDataToPasteboard:capture:).
@interface ClipPasteboardWatcher : NSObject

+ (NSPasteboardType)ownMarkerType;

/// Pseudo source id stored for Universal Clipboard items (no Mac app is the
/// source); the UI shows a device symbol for it.
+ (NSString *)otherDeviceSourceID;

/// Universal Clipboard hands a photo over as a file URL only, in a folder other
/// apps cannot read. When `capture` came from another device, `pb` still holds
/// exactly one file URL, its sourceURL (the user has not copied anything else
/// meanwhile, and a several-photo copy is left whole; the change
/// count cannot tell, reading that URL bumps it), the file is an image by
/// extension that Clip can read (clip_remote_source_fits) and `pb` has no image
/// data yet, rewrite `pb` for this Mac only (not sent back to the device): the
/// original image bytes, PNG and TIFF (clip_remote_tiff_fits) made when a
/// reader asks, the same file URL, and ownMarkerType. This does not depend on
/// the history capture: a photo too large for history still gets it. Returns
/// YES when it rewrote.
+ (BOOL)addImageDataToPasteboard:(NSPasteboard *)pb capture:(ClipCapture *)capture;

/// YES when `url` is a Universal Clipboard file named as an image (by extension)
/// that this process cannot open (EPERM / EACCES). macOS denies the read without
/// Full Disk Access while the POSIX mode still says readable, so this opens the
/// file instead of asking access().
+ (BOOL)isUnreadableRemoteImageURL:(NSURL *)url;

/// YES when this app has Full Disk Access (a read probe of a protected file).
+ (BOOL)hasFullDiskAccess;

/// Text or Link capture for `text`, normalized exactly like a copied string
/// (Link classification, size cap, grapheme and line counts); nil when empty
/// or over the cap. Source is left unset.
+ (nullable ClipCapture *)textCaptureFromString:(nullable NSString *)text;

- (instancetype)initWithHandler:(void (^)(ClipCapture *capture))handler NS_DESIGNATED_INITIALIZER;
- (instancetype)init NS_UNAVAILABLE;

- (void)start;
- (void)stop;

/// Checks the pasteboard now, with the same rules as the timer tick, so a copy
/// made just before the picker opens is already in the history. A no-op when
/// changeCount has not changed. Main thread only; does nothing before -start
/// or after -stop.
- (void)pollNow;

/// While paused, changes are observed (so resuming does not replay them) but not captured.
@property (nonatomic) BOOL paused;

/// Record concealed (password manager) copies as Password captures. Default NO.
@property (nonatomic) BOOL capturePasswords;

/// The pasteboard type password managers mark secrets with (nspasteboard.org).
+ (NSPasteboardType)concealedType;

/// When set, an image copied from another app with no file on the pasteboard
/// is also written here as a PNG file and the pasteboard is rewritten with
/// every original type plus that file URL, so apps that only take a pasted
/// file (Photos) accept a plain paste. The folder is emptied before each write.
@property (nonatomic, copy, nullable) NSString *copiedImageDirectory;

@end

NS_ASSUME_NONNULL_END
