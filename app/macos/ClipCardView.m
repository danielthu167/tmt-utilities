// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import "ClipCardView.h"

#import <ImageIO/ImageIO.h>
#import <QuartzCore/QuartzCore.h>

#include "clip_text.h"

const CGFloat ClipCardWidth = 216.0;
const CGFloat ClipCardHeight = 236.0;

static const CGFloat kHeaderHeight = 52.0;
static const CGFloat kFooterHeight = 36.0;       // two lines: meta, then origin
static const CGFloat kFooterLineHeight = 18.0;
static const CGFloat kPadding = 12.0;
static const CGFloat kFileIconSize = 56.0;
static const CGFloat kCardCornerRadius = 14.0;
static const CGFloat kMaxThumbnailPixel = 600.0;
static const CGFloat kImageInset = 8.0;          // IMAGE: margin between the preview and the card edges
static const CGFloat kImageCornerRadius = 6.0;   // IMAGE: rounded corners of the preview
static const NSUInteger kPreviewBytes = 4096;
static const CGFloat kIconSize = 32.0;           // source app icon in the header
static const CGFloat kIconMargin = 8.0;          // gap from the icon to the card's right edge
static const CGFloat kIconPlateSize = 24.0;      // white contrast plate behind the icon
static const CGFloat kIconPlateCornerRadius = 6.0;
static const CGFloat kTitleAgeRightInset = 52.0; // width reserved on the right for the icon zone
static const CGFloat kBadgeFontSize = 10.0;      // kind badge before the age (header line 2)
static const CGFloat kBadgeCornerRadius = 4.0;
static const CGFloat kBadgePaddingX = 5.0;       // horizontal padding inside the badge
static const CGFloat kBadgeHeight = 16.0;
static const CGFloat kBadgeGap = 6.0;            // gap between the badge and the age
static const CGFloat kPinBadgeSize = 16.0;       // pin glyph left of the app icon (pinned cards)
static const CGFloat kPinBadgeGap = 2.0;
static const CGFloat kDragThreshold = 4.0;       // points a pinned card moves before it drags
static const CGFloat kRevealButtonSize = 22.0;   // PASSWORD eye toggle
static NSString *const kPasswordMask = @"••••••••";   // fixed: never the real length

NSColor *ClipKindColor(ClipKind kind)
{
    switch (kind) {
    case CLIP_KIND_LINK:  return NSColor.systemPurpleColor;
    case CLIP_KIND_IMAGE: return NSColor.systemGreenColor;
    case CLIP_KIND_FILE:  return NSColor.systemOrangeColor;
    case CLIP_KIND_PASSWORD: return NSColor.systemRedColor;
    case CLIP_KIND_TEXT:
    default:              return NSColor.systemBlueColor;
    }
}

/// Reads the start of a UTF-8 blob, backing off so a multi-byte character cut
/// at the boundary does not make decoding fail.
static NSString *preview_text(NSString *path)
{
    NSFileHandle *fh = [NSFileHandle fileHandleForReadingAtPath:path];
    NSData *data = [fh readDataOfLength:kPreviewBytes];
    [fh closeFile];
    for (NSUInteger cut = 0; cut < 4 && data.length > cut; cut++) {
        NSData *slice = [data subdataWithRange:NSMakeRange(0, data.length - cut)];
        NSString *text = [[NSString alloc] initWithData:slice encoding:NSUTF8StringEncoding];
        if (text)
            return text;
    }
    return @"";
}

/// Decodes a small thumbnail off-main via ImageIO instead of letting an
/// image view force a full decode of a potentially large PNG. Must be called
/// off the main thread.
static NSImage *thumbnail_image(NSString *path)
{
    NSURL *url = [NSURL fileURLWithPath:path];
    CGImageSourceRef source = CGImageSourceCreateWithURL((__bridge CFURLRef)url, NULL);
    if (!source)
        return nil;
    NSDictionary *options = @{
        (id)kCGImageSourceCreateThumbnailFromImageAlways: @YES,
        (id)kCGImageSourceThumbnailMaxPixelSize: @(kMaxThumbnailPixel),
        (id)kCGImageSourceCreateThumbnailWithTransform: @YES,
    };
    CGImageRef thumbnail = CGImageSourceCreateThumbnailAtIndex(source, 0, (__bridge CFDictionaryRef)options);
    CFRelease(source);
    if (!thumbnail)
        return nil;
    NSImage *image = [[NSImage alloc] initWithCGImage:thumbnail size:NSZeroSize];
    CGImageRelease(thumbnail);
    return image;
}

/// A decoded card thumbnail (CGImage) and its pixel size.
@interface ClipThumbnail : NSObject
@property (nonatomic, strong) id image;
@property (nonatomic) CGSize pixelSize;
@end

@implementation ClipThumbnail
@end

/// Decoded thumbnails keyed by blob path, shared by every card; NSCache is
/// thread-safe and evicts under memory pressure; purged when the picker closes
/// (+purgeThumbnailCache). Blob paths are unique per
/// item, so an entry never goes stale.
static NSCache<NSString *, ClipThumbnail *> *thumbnail_cache(void)
{
    static NSCache *cache;
    static dispatch_once_t onceToken;
    dispatch_once(&onceToken, ^{
        cache = [[NSCache alloc] init];
        cache.countLimit = 120;
    });
    return cache;
}

/// Shared formatter for the header's relative-age label ("12 minutes ago"),
/// used both at configure time and by the panel's live-age refresh timer.
static NSRelativeDateTimeFormatter *shared_age_formatter(void)
{
    static NSRelativeDateTimeFormatter *formatter;
    static dispatch_once_t onceToken;
    dispatch_once(&onceToken, ^{
        formatter = [[NSRelativeDateTimeFormatter alloc] init];
        formatter.unitsStyle = NSRelativeDateTimeFormatterUnitsStyleFull;
    });
    return formatter;
}

/// An 8-pt checkerboard, drawn once and tiled via NSColor colorWithPatternImage:,
/// so transparent PNG thumbnails read clearly against either appearance.
static NSImage *checkerboard_pattern_image(void)
{
    return [NSImage imageWithSize:NSMakeSize(16, 16)
                           flipped:NO
                    drawingHandler:^BOOL(NSRect rect) {
        (void)rect;
        [NSColor.textBackgroundColor set];
        NSRectFill(NSMakeRect(0, 0, 16, 16));
        [NSColor.quaternaryLabelColor set];
        NSRectFill(NSMakeRect(0, 0, 8, 8));
        NSRectFill(NSMakeRect(8, 8, 8, 8));
        return YES;
    }];
}

/// The largest centred rect that preserves `pixelSize`'s aspect ratio while
/// fitting inside `container`, in coordinates local to `container` (origin
/// 0,0). Falls back to filling `container` when `pixelSize` is not known yet
/// (caller keeps the checkerboard hidden in that case, so the fallback rect
/// is never actually seen).
static NSRect aspect_fit_rect(NSSize pixelSize, NSSize container)
{
    if (pixelSize.width <= 0 || pixelSize.height <= 0 || container.width <= 0 || container.height <= 0)
        return NSMakeRect(0, 0, container.width, container.height);
    CGFloat scale = MIN(container.width / pixelSize.width, container.height / pixelSize.height);
    CGFloat w = pixelSize.width * scale;
    CGFloat h = pixelSize.height * scale;
    return NSMakeRect((container.width - w) / 2.0, (container.height - h) / 2.0, w, h);
}

/// Plain flipped container that holds the rounded, clipped card content
/// (masksToBounds must live here, not on the shadowed outer view, or the
/// shadow disappears). It must not itself swallow clicks in areas with no
/// more specific subview -- those still need to reach ClipCardView's own
/// -mouseDown: so a click anywhere on the card pastes it.
@interface ClipCardContentView : NSView
@end

@implementation ClipCardContentView

- (BOOL)isFlipped
{
    return YES;
}

- (nullable NSView *)hitTest:(NSPoint)point
{
    NSView *hit = [super hitTest:point];
    return hit == self ? nil : hit;
}

@end

/// Flipped like the rest of the card (see ClipCardContentView above) so the
/// header's own children (title/age/icon) use the same top-down coordinate
/// convention as everything else in -layout, instead of AppKit's default
/// bottom-up one.
@interface ClipCardHeaderView : NSView
@end

@implementation ClipCardHeaderView

- (BOOL)isFlipped
{
    return YES;
}

@end

/// Backing view for the image body's checkerboard; a plain colour cannot be
/// used as a CALayer background, so this draws the pattern color itself.
@interface ClipCheckerboardView : NSView
@end

@implementation ClipCheckerboardView

- (BOOL)isFlipped
{
    return YES;
}

- (void)drawRect:(NSRect)dirtyRect
{
    static NSColor *pattern;
    static dispatch_once_t onceToken;
    dispatch_once(&onceToken, ^{
        pattern = [NSColor colorWithPatternImage:checkerboard_pattern_image()];
    });
    [pattern set];
    NSRectFill(dirtyRect);
}

@end

@interface ClipCardView ()
- (void)updateBorder;
@end

@implementation ClipCardView {
    NSView *_content;                // masked, rounded container for everything below
    NSView *_header;
    NSTextField *_title;
    NSTextField *_age;
    NSView *_iconPlate;                // white contrast backdrop behind _icon
    NSImageView *_icon;               // source app icon
    NSTextField *_linkHost;            // LINK only: bold host line above the URL
    NSTextField *_text;                // TEXT/LINK body, or FILE's file name
    NSView *_imageBackground;         // IMAGE only: checkerboard behind the thumbnail
    NSView *_imageContent;            // IMAGE only: hosts _imageLayer
    CALayer *_imageLayer;             // our own sublayer (never touch AppKit's backing layer contents)
    CGSize _thumbnailPixelSize;       // IMAGE only: pixel size of the decoded thumbnail, for aspect-fit
    NSImageView *_fileIcon;            // FILE only: centred icon
    NSTextField *_footerMeta;          // line 1: size/count/host info (kind-specific)
    NSTextField *_footerOrigin;        // line 2: the note, else source path (IMAGE/FILE only)
    NSString *_note;                   // user's note on the item, nil when none
    NSString *_originText;             // source path for line 2 / its tooltip
    NSString *_originTooltip;
    NSTrackingArea *_trackingArea;
    BOOL _hovering;
    int64_t _createdUnix;             // kept for -refreshAge
    uint64_t _pendingAsyncItemID;     // guards async thumbnail/icon/name/path loads against reuse
    ClipKind _kind;                    // drives header colour and body/footer layout
    NSArray<NSColor *> *_appGradient;   // source app header gradient [start, end]; nil = kind colour
    CAGradientLayer *_headerGradient;  // draws _appGradient; hidden when nil
    NSView *_kindBadgePlate;          // rounded kind-colour plate behind _kindBadge
    NSTextField *_kindBadge;           // kind label, centred on _kindBadgePlate beside the title
    NSImageView *_pinBadge;            // pin glyph left of the app icon; pinned cards only
    NSButton *_revealButton;           // PASSWORD only: eye toggle, bottom-right of the body
    BOOL _passwordShown;               // PASSWORD only: body shows the plaintext
    NSString *_passwordText;           // PASSWORD only: plaintext while shown, else nil
    BOOL _passwordUnavailable;         // PASSWORD only: the blob cannot be decrypted
}

- (instancetype)initWithFrame:(NSRect)frame
{
    if ((self = [super initWithFrame:frame])) {
        self.wantsLayer = YES;
        // Subtle shadow on the unclipped outer view; the rounded-corner clip
        // lives on _content, since a layer cannot both cast a shadow and
        // mask its own bounds.
        self.layer.shadowOpacity = 0.15;
        self.layer.shadowRadius = 6.0;
        self.layer.shadowOffset = CGSizeMake(0, -2);
        self.layer.shadowColor = NSColor.blackColor.CGColor;

        _content = [[ClipCardContentView alloc] init];
        _content.wantsLayer = YES;
        _content.layer.cornerRadius = kCardCornerRadius;
        _content.layer.masksToBounds = YES;
        [self addSubview:_content];

        _header = [[ClipCardHeaderView alloc] init];
        _header.wantsLayer = YES;
        _title = [NSTextField labelWithString:@""];
        _title.font = [NSFont boldSystemFontOfSize:14.0];
        _title.textColor = NSColor.whiteColor;
        _age = [NSTextField labelWithString:@""];
        _age.font = [NSFont systemFontOfSize:11.0];
        _age.textColor = [NSColor colorWithWhite:1.0 alpha:0.85];

        // Contrast backdrop for the app icon: a full-colour icon (e.g.
        // Finder's largely blue-and-white face) can otherwise blend into a
        // same-hued coloured header, reading as "missing" at a glance.
        _iconPlate = [[NSView alloc] init];
        _iconPlate.wantsLayer = YES;
        _iconPlate.layer.backgroundColor = [NSColor.whiteColor colorWithAlphaComponent:0.9].CGColor;
        _iconPlate.layer.cornerRadius = kIconPlateCornerRadius;
        _iconPlate.layer.masksToBounds = YES;

        _icon = [NSImageView imageViewWithImage:[[NSImage alloc] init]];
        _icon.imageScaling = NSImageScaleProportionallyUpOrDown;

        _linkHost = [NSTextField labelWithString:@""];
        _linkHost.font = [NSFont boldSystemFontOfSize:14.0];
        _linkHost.lineBreakMode = NSLineBreakByTruncatingTail;

        _text = [NSTextField wrappingLabelWithString:@""];
        _text.font = [NSFont systemFontOfSize:13.0];
        _text.maximumNumberOfLines = 8;
        // Wrap long lines at word boundaries (a truncating mode would keep
        // each paragraph on one row); "…" only ends the last visible line.
        _text.lineBreakMode = NSLineBreakByWordWrapping;
        _text.cell.truncatesLastVisibleLine = YES;
        // wrappingLabel defaults to selectable; a card is one clip, pasted
        // whole on click, so the preview must not start a text selection.
        _text.selectable = NO;

        _imageBackground = [[ClipCheckerboardView alloc] init];
        _imageBackground.wantsLayer = YES;
        _imageBackground.layer.cornerRadius = kImageCornerRadius;
        _imageBackground.layer.masksToBounds = YES;
        _imageContent = [[NSView alloc] init];
        _imageContent.wantsLayer = YES;
        _imageContent.layer.masksToBounds = YES;
        _imageLayer = [CALayer layer];
        // Fit, not fill: the image keeps its own aspect ratio (brief item 2).
        // -layout also sizes _imageLayer to the exact aspect-fit rect, so
        // this is a defensive no-op once the layer's own bounds match it.
        _imageLayer.contentsGravity = kCAGravityResizeAspect;
        _imageLayer.masksToBounds = YES;
        _imageLayer.cornerRadius = kImageCornerRadius;
        [_imageContent.layer addSublayer:_imageLayer];

        _fileIcon = [NSImageView imageViewWithImage:[[NSImage alloc] init]];
        _fileIcon.imageScaling = NSImageScaleProportionallyUpOrDown;

        _footerMeta = [NSTextField labelWithString:@""];
        _footerMeta.font = [NSFont systemFontOfSize:11.0];
        _footerMeta.textColor = NSColor.secondaryLabelColor;
        _footerMeta.alignment = NSTextAlignmentCenter;
        _footerMeta.lineBreakMode = NSLineBreakByTruncatingMiddle;

        _footerOrigin = [NSTextField labelWithString:@""];
        _footerOrigin.font = [NSFont systemFontOfSize:11.0];
        _footerOrigin.textColor = NSColor.secondaryLabelColor;
        _footerOrigin.alignment = NSTextAlignmentCenter;
        _footerOrigin.lineBreakMode = NSLineBreakByTruncatingMiddle;

        // The header takes the source app's colour, so the kind keeps its
        // colour code here instead.
        _kindBadgePlate = [[NSView alloc] init];
        _kindBadgePlate.wantsLayer = YES;
        _kindBadgePlate.layer.cornerRadius = kBadgeCornerRadius;
        _kindBadgePlate.layer.masksToBounds = YES;
        _kindBadge = [NSTextField labelWithString:@""];
        _kindBadge.font = [NSFont systemFontOfSize:kBadgeFontSize weight:NSFontWeightSemibold];
        _kindBadge.textColor = NSColor.whiteColor;
        _kindBadge.alignment = NSTextAlignmentCenter;

        // Diagonal app-colour gradient: vivid top-left (under the text), deep
        // bottom-right. Sits under the header's subviews; hidden until resolved.
        _headerGradient = [CAGradientLayer layer];
        _headerGradient.startPoint = CGPointMake(0.0, 0.0);
        _headerGradient.endPoint = CGPointMake(1.0, 1.0);
        _headerGradient.hidden = YES;
        [_header.layer addSublayer:_headerGradient];

        // Soft shadow keeps white text readable on the vivid end of the gradient.
        NSShadow *textShadow = [[NSShadow alloc] init];
        textShadow.shadowColor = [NSColor colorWithWhite:0.0 alpha:0.35];
        textShadow.shadowOffset = NSMakeSize(0, -1);
        textShadow.shadowBlurRadius = 2.0;
        _title.shadow = textShadow;
        _age.shadow = textShadow;

        NSImage *pin = [NSImage imageWithSystemSymbolName:@"pin.fill"
                                 accessibilityDescription:NSLocalizedString(@"clip.card.pinned", nil)];
        _pinBadge = [NSImageView imageViewWithImage:pin ?: [[NSImage alloc] init]];
        _pinBadge.symbolConfiguration = [NSImageSymbolConfiguration configurationWithPointSize:12.0
                                                                                        weight:NSFontWeightSemibold];
        _pinBadge.contentTintColor = NSColor.whiteColor;
        _pinBadge.shadow = textShadow;
        _pinBadge.hidden = YES;

        for (NSView *v in @[ _kindBadgePlate, _kindBadge, _title, _age, _iconPlate, _icon, _pinBadge ])
            [_header addSubview:v];
        _revealButton = [NSButton buttonWithImage:[[NSImage alloc] init] target:self action:@selector(toggleReveal:)];
        _revealButton.bordered = NO;
        _revealButton.contentTintColor = NSColor.secondaryLabelColor;
        _revealButton.hidden = YES;

        for (NSView *v in @[ _header, _linkHost, _text, _imageBackground, _imageContent, _fileIcon, _footerMeta, _footerOrigin,
                             _revealButton ])
            [_content addSubview:v];
    }
    return self;
}

- (BOOL)isFlipped
{
    return YES;
}

- (void)layout
{
    [super layout];
    NSRect b = self.bounds;
    _content.frame = b;

    _header.frame = NSMakeRect(0, 0, b.size.width, kHeaderHeight);
    [CATransaction begin];
    [CATransaction setDisableActions:YES];
    _headerGradient.frame = _header.bounds;
    [CATransaction commit];
    CGFloat iconX = b.size.width - kIconSize - kIconMargin;
    CGFloat iconY = (kHeaderHeight - kIconSize) / 2.0;
    _icon.frame = NSMakeRect(iconX, iconY, kIconSize, kIconSize);
    _iconPlate.frame = NSMakeRect(iconX + (kIconSize - kIconPlateSize) / 2.0,
                                  iconY + (kIconSize - kIconPlateSize) / 2.0,
                                  kIconPlateSize, kIconPlateSize);
    _pinBadge.frame = NSMakeRect(iconX - kPinBadgeSize - kPinBadgeGap, (kHeaderHeight - kPinBadgeSize) / 2.0,
                                 kPinBadgeSize, kPinBadgeSize);
    CGFloat titleAgeWidth = b.size.width - kPadding - kTitleAgeRightInset -
                            (_pinned ? kPinBadgeSize + kPinBadgeGap : 0.0);
    // The badge text is all caps, so centre the capitals (not the line box,
    // whose ascender/descender space makes caps look off-centre): the cap
    // middle sits `ascender - capHeight / 2` below the label's top.
    NSSize labelSize = _kindBadge.intrinsicContentSize;
    NSFont *badgeFont = _kindBadge.font;
    CGFloat badgeWidth = ceil(labelSize.width) + 2 * kBadgePaddingX;
    // Line 1: source app name; line 2: kind badge, then the age.
    _title.frame = NSMakeRect(kPadding, 8.0, titleAgeWidth, 18.0);
    CGFloat badgeY = 28.0;
    _kindBadgePlate.frame = NSMakeRect(kPadding, badgeY, badgeWidth, kBadgeHeight);
    CGFloat capMiddle = badgeFont.ascender - badgeFont.capHeight / 2.0;
    CGFloat labelY = badgeY + kBadgeHeight / 2.0 - capMiddle;
    _kindBadge.frame = NSMakeRect(kPadding, round(labelY * 2.0) / 2.0, badgeWidth, ceil(labelSize.height));
    CGFloat ageX = kPadding + badgeWidth + kBadgeGap;
    // Same cap-middle centring as the badge label, so the age lines up with it.
    NSFont *ageFont = _age.font;
    CGFloat ageY = badgeY + kBadgeHeight / 2.0 - (ageFont.ascender - ageFont.capHeight / 2.0);
    _age.frame = NSMakeRect(ageX, round(ageY * 2.0) / 2.0, MAX(0.0, titleAgeWidth - badgeWidth - kBadgeGap),
                            ceil(_age.intrinsicContentSize.height));

    CGFloat bodyTop = kHeaderHeight;
    CGFloat bodyBottom = b.size.height - kFooterHeight;

    if (_kind == CLIP_KIND_IMAGE) {
        // Inset on every side so the image never touches the card edges.
        NSRect imageFrame = NSMakeRect(kImageInset, bodyTop + kImageInset, b.size.width - 2 * kImageInset,
                                       bodyBottom - bodyTop - 2 * kImageInset);
        _imageContent.frame = imageFrame;
        NSRect fitRect = aspect_fit_rect(_thumbnailPixelSize, imageFrame.size);
        [CATransaction begin];
        [CATransaction setDisableActions:YES];
        _imageLayer.frame = fitRect;
        _imageLayer.contentsScale = self.window.backingScaleFactor ?: 2.0;
        [CATransaction commit];
        // Checkerboard sits behind only the image itself, not the letterbox
        // (the card's own background shows there instead); it stays hidden
        // until a thumbnail has actually arrived (brief item 2).
        _imageBackground.hidden = _thumbnailPixelSize.width <= 0 || _thumbnailPixelSize.height <= 0;
        _imageBackground.frame = NSMakeRect(imageFrame.origin.x + fitRect.origin.x,
                                            imageFrame.origin.y + fitRect.origin.y,
                                            fitRect.size.width, fitRect.size.height);
    } else if (_kind == CLIP_KIND_FILE) {
        NSRect body = NSMakeRect(kPadding, bodyTop + 8.0, b.size.width - 2 * kPadding, bodyBottom - bodyTop - 16.0);
        _fileIcon.frame = NSMakeRect(body.origin.x + (body.size.width - kFileIconSize) / 2.0, body.origin.y,
                                     kFileIconSize, kFileIconSize);
        CGFloat textTop = body.origin.y + kFileIconSize + 8.0;
        _text.frame = NSMakeRect(body.origin.x, textTop, body.size.width, body.size.height - kFileIconSize - 8.0);
    } else if (_kind == CLIP_KIND_LINK) {
        NSRect body = NSMakeRect(kPadding, bodyTop + 8.0, b.size.width - 2 * kPadding, bodyBottom - bodyTop - 16.0);
        _linkHost.frame = NSMakeRect(body.origin.x, body.origin.y, body.size.width, 18.0);
        _text.frame = NSMakeRect(body.origin.x, body.origin.y + 22.0, body.size.width, body.size.height - 22.0);
    } else {
        // TEXT/PASSWORD: top-left aligned body filling the padded box.
        _text.frame = NSMakeRect(kPadding, bodyTop + 8.0, b.size.width - 2 * kPadding, bodyBottom - bodyTop - 16.0);
    }
    _revealButton.frame = NSMakeRect(b.size.width - kPadding - kRevealButtonSize, bodyBottom - kRevealButtonSize - 4.0,
                                     kRevealButtonSize, kRevealButtonSize);
    // With no origin line (TEXT/LINK, or an unknown path) the meta line
    // centres in the footer instead of leaving an empty second line.
    CGFloat metaY = b.size.height - kFooterHeight + (_footerOrigin.hidden ? kFooterLineHeight / 2.0 : 0.0);
    _footerMeta.frame = NSMakeRect(kPadding, metaY, b.size.width - 2 * kPadding, kFooterLineHeight);
    _footerOrigin.frame = NSMakeRect(kPadding, b.size.height - kFooterHeight + kFooterLineHeight,
                                     b.size.width - 2 * kPadding, kFooterLineHeight);
}

- (void)updateLayer
{
    _content.layer.backgroundColor = NSColor.textBackgroundColor.CGColor;
    [CATransaction begin];
    [CATransaction setDisableActions:YES];   // the app gradient replaces the kind colour without a fade
    _header.layer.backgroundColor = ClipKindColor(_kind).CGColor;
    _headerGradient.hidden = _appGradient == nil;
    if (_appGradient)
        _headerGradient.colors = @[ (id)_appGradient[0].CGColor, (id)_appGradient[1].CGColor ];
    _kindBadgePlate.layer.backgroundColor = ClipKindColor(_kind).CGColor;
    [CATransaction commit];
}

/// Resolves the source app's header gradient off-main; the header shows the
/// kind colour until (and unless) it arrives.
- (void)resolveAppGradient:(NSArray<NSColor *> * (^)(void))appGradientBlock forItemID:(uint64_t)itemID
{
    if (!appGradientBlock)
        return;
    __weak ClipCardView *weakSelf = self;
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        NSArray<NSColor *> *gradient = appGradientBlock();
        if (gradient.count != 2)
            return;
        dispatch_async(dispatch_get_main_queue(), ^{
            ClipCardView *strongSelf = weakSelf;
            if (strongSelf && strongSelf->_pendingAsyncItemID == itemID) {
                strongSelf->_appGradient = gradient;
                strongSelf.needsDisplay = YES;
            }
        });
    });
}

- (BOOL)wantsUpdateLayer
{
    return YES;
}

- (void)updateBorder
{
    if (_selected) {
        _content.layer.borderWidth = 3.0;
        _content.layer.borderColor = NSColor.controlAccentColor.CGColor;
    } else if (_hovering) {
        _content.layer.borderWidth = 1.5;
        _content.layer.borderColor = [NSColor.controlAccentColor colorWithAlphaComponent:0.5].CGColor;
    } else {
        _content.layer.borderWidth = 0.0;
    }
}

- (void)setSelected:(BOOL)selected
{
    _selected = selected;
    [self updateBorder];
}

- (void)updateTrackingAreas
{
    [super updateTrackingAreas];
    if (_trackingArea)
        [self removeTrackingArea:_trackingArea];
    NSTrackingAreaOptions options = NSTrackingMouseEnteredAndExited | NSTrackingActiveAlways | NSTrackingInVisibleRect;
    _trackingArea = [[NSTrackingArea alloc] initWithRect:self.bounds options:options owner:self userInfo:nil];
    [self addTrackingArea:_trackingArea];
}

- (void)mouseEntered:(NSEvent *)event
{
    (void)event;
    _hovering = YES;
    [self updateBorder];
}

- (void)mouseExited:(NSEvent *)event
{
    (void)event;
    _hovering = NO;
    [self updateBorder];
}

+ (void)purgeThumbnailCache
{
    [thumbnail_cache() removeAllObjects];
}

- (void)refreshAge
{
    NSDate *created = [NSDate dateWithTimeIntervalSince1970:(NSTimeInterval)_createdUnix];
    _age.stringValue = [shared_age_formatter() localizedStringForDate:created relativeToDate:[NSDate date]];
}

/// Sets the origin line (the source path) and its tooltip; shown on line 2
/// of the footer unless the item has a note.
- (void)setOriginLine:(NSString *)text tooltip:(NSString *)tooltip
{
    _originText = text.length > 0 ? [text copy] : nil;
    _originTooltip = _originText ? [tooltip copy] : nil;
    [self applyFooterLine2];
}

/// Line 2 of the footer: the user's note when set, else the source path,
/// hidden when there is neither. Under a note the path stays in the tooltip.
- (void)applyFooterLine2
{
    BOOL hasNote = _note.length > 0;
    NSString *text = hasNote ? _note : _originText;
    _footerOrigin.stringValue = text ?: @"";
    _footerOrigin.hidden = text.length == 0;
    _footerOrigin.textColor = hasNote ? NSColor.labelColor : NSColor.secondaryLabelColor;
    _footerOrigin.lineBreakMode = hasNote ? NSLineBreakByTruncatingTail : NSLineBreakByTruncatingMiddle;
    if (hasNote)
        _footerOrigin.toolTip = _originTooltip ? [NSString stringWithFormat:@"%@\n%@", _note, _originTooltip] : _note;
    else
        _footerOrigin.toolTip = _originTooltip;
    self.needsLayout = YES;   // the meta line re-centres when this hides
}

/// Shows the source app name as the header title; keeps the kind title
/// (set in -configureWithItem:) when the name is unknown.
- (void)setTitleAppName:(NSString *)appName
{
    if (appName.length > 0)
        _title.stringValue = appName;
}

/// Resolves just the app name off-main and applies it as the header title;
/// used by TEXT/LINK cards, which have no path of their own.
- (void)resolveTitleAppName:(NSString * (^)(void))appNameBlock forItemID:(uint64_t)itemID
{
    if (!appNameBlock)
        return;
    __weak ClipCardView *weakSelf = self;
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        NSString *appName = appNameBlock();
        dispatch_async(dispatch_get_main_queue(), ^{
            ClipCardView *strongSelf = weakSelf;
            if (strongSelf && strongSelf->_pendingAsyncItemID == itemID)
                [strongSelf setTitleAppName:appName];
        });
    });
}

- (void)configureWithItem:(ClipItem)item
                 blobPath:(NSString *)blobPath
                  appIcon:(NSImage *)appIcon
             appNameBlock:(NSString * (^)(void))appNameBlock
         appGradientBlock:(NSArray<NSColor *> * (^)(void))appGradientBlock
            fileIconCache:(NSCache<NSString *, NSImage *> *)fileIconCache
        originalPathBlock:(NSString * (^)(void))originalPathBlock
                     note:(NSString *)note
{
    _createdUnix = item.created_unix;
    [self refreshAge];
    _pinned = (item.flags & CLIP_ITEM_PINNED) != 0;
    _pinBadge.hidden = !_pinned;
    _icon.image = appIcon;
    _icon.hidden = appIcon == nil;
    _iconPlate.hidden = _icon.hidden;
    // Symbol images (e.g. the iPhone glyph for Universal Clipboard) are
    // templates: draw them white on the coloured header.
    _icon.contentTintColor = appIcon.isTemplate ? NSColor.whiteColor : nil;

    _kind = item.kind;
    _appGradient = nil;        // kind colour until the app gradient resolves
    _hovering = NO;
    self.needsDisplay = YES;   // repaint the header with this kind's colour

    NSString *titleKey;
    switch (item.kind) {
    case CLIP_KIND_LINK:  titleKey = @"clip.card.link";  break;
    case CLIP_KIND_IMAGE: titleKey = @"clip.card.image"; break;
    case CLIP_KIND_FILE:  titleKey = @"clip.card.file";  break;
    case CLIP_KIND_PASSWORD: titleKey = @"clip.card.password"; break;
    case CLIP_KIND_TEXT:
    default:              titleKey = @"clip.card.text";  break;
    }
    _revealButton.hidden = item.kind != CLIP_KIND_PASSWORD;
    _passwordShown = NO;
    _passwordText = nil;
    _passwordUnavailable = NO;
    _title.stringValue = NSLocalizedString(titleKey, nil);
    _kindBadge.stringValue = [NSLocalizedString(titleKey, nil) uppercaseStringWithLocale:NSLocale.currentLocale];

    BOOL isImage = item.kind == CLIP_KIND_IMAGE;
    BOOL isFile = item.kind == CLIP_KIND_FILE;
    BOOL isLink = item.kind == CLIP_KIND_LINK;
    _text.hidden = isImage;
    _linkHost.hidden = !isLink;
    _imageBackground.hidden = YES;   // shown again once the thumbnail arrives
    _imageContent.hidden = !isImage;
    _fileIcon.hidden = !isFile;
    _imageLayer.contents = nil;
    _thumbnailPixelSize = CGSizeZero;
    _fileIcon.image = nil;
    _note = note.length > 0 ? [note copy] : nil;
    [self setOriginLine:nil tooltip:nil];
    uint64_t itemID = item.id;
    // Every kind now resolves at least the app name off-main (see below), so
    // every kind needs this reuse guard, not just image/file.
    _pendingAsyncItemID = itemID;
    [self resolveAppGradient:appGradientBlock forItemID:itemID];

    // Reset text presentation to the TEXT default; LINK/FILE override it below.
    _text.maximumNumberOfLines = 8;
    _text.alignment = NSTextAlignmentNatural;
    _text.font = [NSFont systemFontOfSize:13.0];
    _text.textColor = NSColor.labelColor;

    NSString * (^appNameBlockCopy)(void) = [appNameBlock copy];

    if (isImage) {
        NSString *sizeString = [NSByteCountFormatter stringFromByteCount:(long long)item.byte_size
                                                                countStyle:NSByteCountFormatterCountStyleFile];
        _footerMeta.stringValue = [NSString localizedStringWithFormat:NSLocalizedString(@"clip.card.imageSizeBytes", nil),
                                                                  (long)item.width, (long)item.height, sizeString];
        if (blobPath) {
            NSString *path = [blobPath copy];
            NSString * (^pathBlock)(void) = [originalPathBlock copy];
            // A card re-shown by the picker filter gets its thumbnail at once
            // from the cache instead of popping in after a fresh decode.
            ClipThumbnail *cached = [thumbnail_cache() objectForKey:path];
            if (cached) {
                _imageLayer.contents = cached.image;
                _thumbnailPixelSize = cached.pixelSize;
                self.needsLayout = YES;
            }
            __weak ClipCardView *weakSelf = self;
            dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
                id image = cached.image;
                CGSize pixelSize = cached.pixelSize;
                if (!cached) {
                    NSImage *thumb = thumbnail_image(path);
                    CGImageRef cg = thumb ? [thumb CGImageForProposedRect:NULL context:nil hints:nil] : NULL;
                    pixelSize = cg ? CGSizeMake(CGImageGetWidth(cg), CGImageGetHeight(cg)) : CGSizeZero;
                    // The CGImage is owned by `thumb`, which dies with this block:
                    // hand the main queue its own strong reference.
                    image = cg ? (__bridge_transfer id)CGImageRetain(cg) : nil;
                    if (image) {
                        ClipThumbnail *entry = [[ClipThumbnail alloc] init];
                        entry.image = image;
                        entry.pixelSize = pixelSize;
                        [thumbnail_cache() setObject:entry forKey:path];
                    }
                }
                // Original-path and app-name lookups run here too, off-main,
                // alongside the thumbnail decode (no new main-thread disk reads).
                NSString *originalPath = pathBlock ? pathBlock() : nil;
                NSString *displayPath = originalPath.length > 0 ? originalPath.stringByAbbreviatingWithTildeInPath : nil;
                NSString *appName = appNameBlockCopy ? appNameBlockCopy() : nil;
                dispatch_async(dispatch_get_main_queue(), ^{
                    ClipCardView *strongSelf = weakSelf;
                    // The card may have been reused for a different item (or
                    // no item, on scroll) by the time the thumbnail is ready.
                    if (strongSelf && strongSelf->_pendingAsyncItemID == itemID) {
                        strongSelf->_imageLayer.contents = image;
                        strongSelf->_thumbnailPixelSize = pixelSize;
                        [strongSelf setTitleAppName:appName];
                        [strongSelf setOriginLine:displayPath tooltip:originalPath];
                        strongSelf.needsLayout = YES;   // now that the aspect ratio is known
                    }
                });
            });
        }
    } else if (isFile) {
        // First file's name shown right away; icon + (single-file) size are
        // read off-main below (review Important 2 / brief section C).
        NSString *first = blobPath ? [preview_text(blobPath) componentsSeparatedByString:@"\n"].firstObject : nil;
        NSURL *fileURL = first.length > 0 ? [NSURL URLWithString:first] : nil;
        _text.stringValue = fileURL.lastPathComponent ?: @"";
        _text.maximumNumberOfLines = 2;
        _text.alignment = NSTextAlignmentCenter;
        // Parent folder of the first file: plain string work on the payload
        // already in hand, not a new disk read.
        NSString *folderFull = fileURL.path.stringByDeletingLastPathComponent;
        NSString *folderDisplay = folderFull.stringByAbbreviatingWithTildeInPath;
        BOOL singleFile = item.char_count == 1;
        _footerMeta.stringValue = singleFile
            ? NSLocalizedString(@"clip.card.fileOne", nil)
            : [NSString localizedStringWithFormat:NSLocalizedString(@"clip.card.files", nil), (long)item.char_count];
        if (fileURL || appNameBlockCopy) {
            NSString *path = fileURL.path;
            __weak ClipCardView *weakSelf = self;
            dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
                NSImage *icon = nil;
                NSString *sizeString = nil;
                if (path) {
                    icon = [fileIconCache objectForKey:path];
                    if (!icon) {
                        icon = [NSWorkspace.sharedWorkspace iconForFile:path];
                        if (icon)
                            [fileIconCache setObject:icon forKey:path];
                    }
                    NSNumber *fileSize = nil;
                    BOOL sizeOK = singleFile && [fileURL getResourceValue:&fileSize forKey:NSURLFileSizeKey error:NULL];
                    sizeString = sizeOK
                        ? [NSByteCountFormatter stringFromByteCount:fileSize.longLongValue
                                                           countStyle:NSByteCountFormatterCountStyleFile]
                        : nil;
                }
                NSString *appName = appNameBlockCopy ? appNameBlockCopy() : nil;
                dispatch_async(dispatch_get_main_queue(), ^{
                    ClipCardView *strongSelf = weakSelf;
                    if (!strongSelf || strongSelf->_pendingAsyncItemID != itemID)
                        return;
                    if (path) {
                        strongSelf->_fileIcon.image = icon;
                        if (singleFile)
                            strongSelf->_footerMeta.stringValue = sizeString ?: NSLocalizedString(@"clip.card.fileOne", nil);
                    }
                    [strongSelf setTitleAppName:appName];
                    [strongSelf setOriginLine:folderDisplay tooltip:folderFull];
                });
            });
        }
    } else if (isLink) {
        NSString *urlText = blobPath ? preview_text(blobPath) : @"";
        _linkHost.stringValue = [NSURL URLWithString:urlText].host ?: @"";
        _text.stringValue = urlText;
        _text.maximumNumberOfLines = 5;
        _text.font = [NSFont systemFontOfSize:12.0];
        _text.textColor = NSColor.secondaryLabelColor;
        _footerMeta.stringValue = _linkHost.stringValue;
        [self resolveTitleAppName:appNameBlockCopy forItemID:itemID];
    } else if (item.kind == CLIP_KIND_PASSWORD) {
        // Never reads the blob (ciphertext): the picker hands the plaintext
        // in through -setPasswordText:unavailable: only while revealed.
        _footerMeta.stringValue = NSLocalizedString(@"clip.card.passwordHidden", nil);
        [self applyPasswordBody];
        [self resolveTitleAppName:appNameBlockCopy forItemID:itemID];
    } else {
        NSString *body = blobPath ? preview_text(blobPath) : @"";
        _text.stringValue = body;
        NSData *previewData = [body dataUsingEncoding:NSUTF8StringEncoding];
        BOOL looksLikeCode = previewData != nil &&
            clip_text_looks_like_code((const char *)previewData.bytes, previewData.length);
        _text.font = looksLikeCode ? [NSFont monospacedSystemFontOfSize:12.0 weight:NSFontWeightRegular]
                                    : [NSFont systemFontOfSize:13.0];
        uint32_t lines = item.height;
        _footerMeta.stringValue = lines > 1
            ? [NSString localizedStringWithFormat:NSLocalizedString(@"clip.card.charsLines", nil),
                                                  (long)item.char_count, (long)lines]
            : [NSString localizedStringWithFormat:NSLocalizedString(@"clip.card.characters", nil),
                                                  (long)item.char_count];
        [self resolveTitleAppName:appNameBlockCopy forItemID:itemID];
    }
    [self updateBorder];
    self.needsLayout = YES;
}

/// Handled here instead of passing to NSCollectionView: its own mouse
/// tracking swallows the mouseUp, and a click must paste immediately.
/// Shift+click extends the picker's selection instead of pasting.
/// A pinned card can also be dragged (reorder): it pastes on mouse-up
/// unless the mouse moved far enough to start a drag.
- (void)mouseDown:(NSEvent *)event
{
    if ((event.modifierFlags & NSEventModifierFlagShift) && self.onShiftClick) {
        self.onShiftClick();
        return;
    }
    if (event.modifierFlags & NSEventModifierFlagControl) {
        NSMenu *menu = [self menuForEvent:event];   // Ctrl+click = right-click
        if (menu)
            [NSMenu popUpContextMenu:menu withEvent:event forView:self];
        return;
    }
    // A click on the kind badge opens the Change Type menu.
    NSPoint inHeader = [_header convertPoint:event.locationInWindow fromView:nil];
    if (self.onKindMenu && NSPointInRect(inHeader, NSInsetRect(_kindBadgePlate.frame, -4.0, -4.0))) {
        NSMenu *menu = self.onKindMenu();
        if (menu)
            [menu popUpMenuPositioningItem:nil
                                atLocation:NSMakePoint(NSMinX(_kindBadgePlate.frame), NSMaxY(_kindBadgePlate.frame) + 2.0)
                                    inView:_header];
        return;
    }
    if (_pinned && self.onDragStart) {
        NSPoint start = event.locationInWindow;
        for (;;) {
            NSEvent *next = [self.window nextEventMatchingMask:NSEventMaskLeftMouseDragged | NSEventMaskLeftMouseUp];
            if (!next || next.type == NSEventTypeLeftMouseUp)
                break;
            NSPoint p = next.locationInWindow;
            if (hypot(p.x - start.x, p.y - start.y) >= kDragThreshold) {
                if (self.onDragStart(event))
                    return;
                // No drag here (e.g. while searching): a drag is not a click,
                // so swallow the mouse-up without pasting.
                [self.window nextEventMatchingMask:NSEventMaskLeftMouseUp];
                return;
            }
        }
    }
    if (self.onClick)
        self.onClick();
}

- (nullable NSMenu *)menuForEvent:(NSEvent *)event
{
    (void)event;
    return self.onMenu ? self.onMenu() : nil;
}

#pragma mark - Password

- (BOOL)passwordShown
{
    return _passwordShown;
}

- (void)setPasswordText:(nullable NSString *)text unavailable:(BOOL)unavailable
{
    if (_kind != CLIP_KIND_PASSWORD)
        return;
    _passwordText = [text copy];
    _passwordUnavailable = unavailable;
    _passwordShown = text != nil;
    [self applyPasswordBody];
}

/// Mask, plaintext (while shown) or "unavailable" (key missing), plus the eye glyph.
- (void)applyPasswordBody
{
    _text.maximumNumberOfLines = 3;
    _text.font = _passwordShown ? [NSFont monospacedSystemFontOfSize:13.0 weight:NSFontWeightRegular]
                                : [NSFont systemFontOfSize:18.0 weight:NSFontWeightSemibold];
    if (_passwordUnavailable) {
        _text.stringValue = NSLocalizedString(@"clip.card.unavailable", nil);
        _text.font = [NSFont systemFontOfSize:13.0];
        _text.textColor = NSColor.secondaryLabelColor;
    } else {
        _text.stringValue = _passwordShown ? (_passwordText ?: @"") : kPasswordMask;
        _text.textColor = NSColor.labelColor;
    }
    _revealButton.enabled = !_passwordUnavailable;
    NSString *symbol = _passwordShown ? @"eye.slash" : @"eye";
    NSString *label = NSLocalizedString(_passwordShown ? @"clip.card.hide" : @"clip.card.reveal", nil);
    _revealButton.image = [NSImage imageWithSystemSymbolName:symbol accessibilityDescription:label];
    _revealButton.toolTip = label;
}

- (void)toggleReveal:(id)sender
{
    (void)sender;
    if (self.onRevealToggle)
        self.onRevealToggle(!_passwordShown);
}

@end

@implementation ClipCardItem

- (void)loadView
{
    self.view = [[ClipCardView alloc] initWithFrame:NSMakeRect(0, 0, ClipCardWidth, ClipCardHeight)];
}

- (ClipCardView *)cardView
{
    return (ClipCardView *)self.view;
}

- (void)setSelected:(BOOL)selected
{
    [super setSelected:selected];
    self.cardView.selected = selected;
}

@end
