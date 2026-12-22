// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import <AppKit/AppKit.h>

#include "clip_types.h"

NS_ASSUME_NONNULL_BEGIN

/// Card size, shared with ClipPickerPanel so the two never drift apart.
/// Defined in ClipCardView.m.
extern const CGFloat ClipCardWidth;
extern const CGFloat ClipCardHeight;

/// Common colour per kind (Text blue, Link purple, Image green, File orange, Password red),
/// used by the card badge and the picker's filter chips.
NSColor *ClipKindColor(ClipKind kind);

/// One history card, Paste-style: coloured header (type, relative age,
/// source app icon), a body suited to the kind (text/link/image/file), and a
/// two-line footer (meta info, then source origin). Built from subviews (no
/// custom drawing except the image checkerboard) so it follows light/dark
/// appearance automatically.
@interface ClipCardView : NSView
@property (nonatomic) BOOL selected;
@property (nonatomic, copy, nullable) void (^onClick)(void);
/// Shift+click; when set it replaces onClick for shift-clicks.
@property (nonatomic, copy, nullable) void (^onShiftClick)(void);
/// Pinned state of the configured item (shows the pin badge).
@property (nonatomic, readonly) BOOL pinned;
/// Pinned cards only: called with the mouse-down event once the mouse moved
/// far enough to drag; the click (onClick) then does not fire either way.
/// Returns NO when no drag is allowed right now (the gesture does nothing).
@property (nonatomic, copy, nullable) BOOL (^onDragStart)(NSEvent *mouseDown);
/// Context menu (right-click / Ctrl+click).
@property (nonatomic, copy, nullable) NSMenu * _Nullable (^onMenu)(void);
/// Menu shown when the kind badge in the header is clicked (Change Type).
@property (nonatomic, copy, nullable) NSMenu * _Nullable (^onKindMenu)(void);
/// PASSWORD only: the eye button asks to show (YES) or hide (NO) the plaintext;
/// the picker answers with -setPasswordText:unavailable:.
@property (nonatomic, copy, nullable) void (^onRevealToggle)(BOOL show);
/// PASSWORD only: whether the body shows the plaintext.
@property (nonatomic, readonly) BOOL passwordShown;
/// PASSWORD only: plaintext to show (nil = masked); `unavailable` when the
/// payload cannot be decrypted. The card never reads a Password blob itself.
- (void)setPasswordText:(nullable NSString *)text unavailable:(BOOL)unavailable;
/// `fileIconCache` is a path-keyed cache shared by every card in the panel
/// (review Important 2): file icon lookup and file-size reads both touch
/// disk, so they run off-main and are applied back on main only if the card
/// still shows the same item.
/// `appNameBlock`, when given, is invoked off-main (alongside the existing
/// thumbnail/icon work) to resolve the source app's display name from its
/// bundle id; nil or an empty result hides the origin line unless a path is
/// also known.
/// `appGradientBlock`, when given, is invoked off-main to resolve the source
/// app's header gradient ([start, end]); nil or a nil result keeps the kind
/// colour.
/// `originalPathBlock`, when given, is invoked off-main (alongside the image
/// thumbnail decode) to resolve a Finder-copied image's original file path;
/// nil or an empty result means no path in the origin line.
/// `note`, when set, takes footer line 2 (the origin path moves to its tooltip).
- (void)configureWithItem:(ClipItem)item
                 blobPath:(nullable NSString *)blobPath
                  appIcon:(nullable NSImage *)appIcon
             appNameBlock:(nullable NSString * _Nullable (^)(void))appNameBlock
         appGradientBlock:(nullable NSArray<NSColor *> * _Nullable (^)(void))appGradientBlock
            fileIconCache:(nullable NSCache<NSString *, NSImage *> *)fileIconCache
        originalPathBlock:(nullable NSString * _Nullable (^)(void))originalPathBlock
                     note:(nullable NSString *)note;
/// Recomputes the relative-age label from the timestamp captured at the last
/// -configureWithItem:...; called by the panel's 30 s live-age timer.
- (void)refreshAge;
/// Drops the decoded thumbnails shared by all cards (kept while the picker is
/// open so filtering re-shows cards without a re-decode); call on close.
+ (void)purgeThumbnailCache;
@end

/// Collection view item hosting a ClipCardView.
@interface ClipCardItem : NSCollectionViewItem
@property (nonatomic, readonly) ClipCardView *cardView;
@end

NS_ASSUME_NONNULL_END
