// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import "ClipPickerPanel.h"

#import "ClipAppColor.h"
#import "ClipCardView.h"
#import "ClipPasteboardWatcher.h"
#import "ClipSearchGlowView.h"

#import <QuartzCore/QuartzCore.h>

#include "clip_search.h"
#include "clip_selection.h"

static NSUserInterfaceItemIdentifier const kCardID = @"ClipCard";
/// Private pasteboard type of a pinned card being dragged to a new place.
static NSPasteboardType const kPinDragType = @"com.tmt.clip.pin-order";
static const NSTimeInterval kHintDuration = 1.5;
static const CGFloat kMargin = 16.0;       // gap between cards
static const CGFloat kStripInset = 26.0;   // gap between the cards and the panel edges
static const CGFloat kPanelCornerRadius = 16.0;
static const CGFloat kScreenGap = 10.0;   // panel distance from the screen's left/right/bottom edges
static const CGFloat kSearchRowHeight = 34.0;
static const CGFloat kSearchFieldWidth = 360.0;
static const CGFloat kSearchChipsGap = 14.0;  // search pill -> first chip
static const CGFloat kChipGap = 4.0;          // between chips
static const CGFloat kChipHeight = 26.0;
static const CGFloat kChipPadding = 12.0;     // horizontal, each side
static const NSTimeInterval kAgeRefreshInterval = 30.0;
static const NSUInteger kSearchContentBytes = 4096;   // text/link payload prefix that is searchable;
                                                       // must hold a whole Password blob (128 chars <= 512 bytes
                                                       // + ~81 bytes ECIES), or its decrypt fails
static const NSUInteger kSearchFileListBytes = 16384; // file URL list read for file names

/// Filter segments, in order; segment 0 is "All".
static const ClipKind kFilterKinds[] = { CLIP_KIND_TEXT, CLIP_KIND_LINK, CLIP_KIND_IMAGE, CLIP_KIND_FILE,
                                        CLIP_KIND_PASSWORD };

/// Height of the card strip: ClipCardHeight + top/bottom kStripInset.
static inline CGFloat strip_height(void)
{
    return ClipCardHeight + 2 * kStripInset;
}

/// Card strip + search row + the margin above it, computed rather than a
/// literal so the panel can never drift out of sync with the card size. A
/// plain C function (not a method) so it can be used from -init, before
/// `self` exists.
static inline CGFloat panel_height(void)
{
    return strip_height() + kSearchRowHeight + kMargin;
}

/// One row's folded search text inside the haystack arena.
typedef struct {
    uint32_t offset;
    uint32_t length;
} HaystackSpan;

/// Layer-backed view filled with `fillColor` (labelColor by default) at
/// `fillAlpha`, re-resolved on every appearance change so it stays right in
/// light and dark mode.
@interface ClipPillView : NSView
@property (nonatomic) CGFloat fillAlpha;
@property (nonatomic, strong, nullable) NSColor *fillColor;
@end

@implementation ClipPillView

- (instancetype)initWithFrame:(NSRect)frame
{
    self = [super initWithFrame:frame];
    if (self) {
        self.wantsLayer = YES;
        self.layerContentsRedrawPolicy = NSViewLayerContentsRedrawOnSetNeedsDisplay;
    }
    return self;
}

- (BOOL)wantsUpdateLayer
{
    return YES;
}

- (void)updateLayer
{
    self.layer.backgroundColor = [self.fillColor ?: NSColor.labelColor colorWithAlphaComponent:self.fillAlpha].CGColor;
}

@end

/// Filter chip tinted with the kind's common colour (ClipKindColor): a small
/// coloured dot + secondary text when idle; a tinted pill with tinted text
/// when selected.
@interface ClipFilterChip : NSButton
@property (nonatomic) BOOL chipSelected;
@property (nonatomic, strong) NSColor *tint;
@property (nonatomic, copy) NSString *label;
+ (instancetype)chipWithTitle:(NSString *)title tint:(NSColor *)tint target:(id)target action:(SEL)action;
@end

@implementation ClipFilterChip

+ (instancetype)chipWithTitle:(NSString *)title tint:(NSColor *)tint target:(id)target action:(SEL)action
{
    ClipFilterChip *chip = [ClipFilterChip buttonWithTitle:title target:target action:action];
    chip.label = title;
    chip.tint = tint;
    chip.bordered = NO;
    chip.wantsLayer = YES;
    chip.layer.cornerRadius = kChipHeight / 2;
    chip.focusRingType = NSFocusRingTypeNone;
    chip.refusesFirstResponder = YES;
    [chip updateStyle];
    return chip;
}

- (NSSize)intrinsicContentSize
{
    NSSize text = [self.attributedTitle size];
    return NSMakeSize(ceil(text.width) + 2 * kChipPadding, kChipHeight);
}

- (void)setChipSelected:(BOOL)chipSelected
{
    _chipSelected = chipSelected;
    [self updateStyle];
}

- (void)viewDidChangeEffectiveAppearance
{
    [super viewDidChangeEffectiveAppearance];
    [self updateStyle];
}

- (void)updateStyle
{
    NSColor *tint = self.tint ?: NSColor.labelColor;
    // Same weight in both states so the chip width never jumps on selection.
    NSFont *font = [NSFont systemFontOfSize:13 weight:NSFontWeightSemibold];
    NSMutableParagraphStyle *style = [[NSMutableParagraphStyle alloc] init];
    style.alignment = NSTextAlignmentCenter;
    NSMutableAttributedString *title = [[NSMutableAttributedString alloc] init];
    [title appendAttributedString:[[NSAttributedString alloc] initWithString:@"●  " attributes:@{
        NSForegroundColorAttributeName : tint,
        NSFontAttributeName : [NSFont systemFontOfSize:7],
        NSBaselineOffsetAttributeName : @1.5,
        NSParagraphStyleAttributeName : style,
    }]];
    [title appendAttributedString:[[NSAttributedString alloc] initWithString:self.label ?: @"" attributes:@{
        NSForegroundColorAttributeName : self.chipSelected ? tint : [NSColor.labelColor colorWithAlphaComponent:0.82],
        NSFontAttributeName : font,
        NSParagraphStyleAttributeName : style,
    }]];
    self.attributedTitle = title;
    [self.effectiveAppearance performAsCurrentDrawingAppearance:^{
        self.layer.backgroundColor = self.chipSelected
            ? [tint colorWithAlphaComponent:0.16].CGColor
            : NSColor.clearColor.CGColor;
        self.layer.borderWidth = self.chipSelected ? 1.0 : 0.0;
        self.layer.borderColor = [tint colorWithAlphaComponent:0.35].CGColor;
    }];
}

@end

@implementation ClipPickerPanel {
    __weak id<ClipPickerDataSource> _dataSource;
    void (^_onPick)(NSArray<NSNumber *> *itemIDs, BOOL paste);
    void (^_onDelete)(NSArray<NSNumber *> *itemIDs);
    ClipSelection _sel;                    // anchor/cursor over the shown cards (visible indexes)
    NSMutableIndexSet *_deletedRows;       // snapshot rows deleted while open; filtered out
    BOOL _keepScrollOnFilter;              // set by -deleteSelected around its -applyFilter
    NSCollectionView *_collection;
    NSScrollView *_scroll;
    ClipPillView *_searchPill;
    NSImageView *_glass;
    NSTextField *_search;
    NSArray<ClipFilterChip *> *_chips;
    NSVisualEffectView *_background;       // grows upward to reveal the search row; the window stays full height
    NSView *_searchRow;                    // pill + glow + chips; hidden until the user types
    ClipSearchGlowView *_glow;
    ClipSearchGlowView *_edgeGlow;         // faint gradient along the panel edge while open
    BOOL _searchShown;
    NSInteger _filterIndex;                // 0 = All, else kFilterKinds[_filterIndex - 1]
    NSTextField *_empty;
    NSTextField *_hint;                    // short inline notice ("Unpin to delete"), fades out
    uint64_t _draggingItemID;              // pinned card being dragged to reorder; 0 when none
    NSMutableData *_kinds;                // ClipKind per snapshot row
    NSMutableData *_visible;               // uint32_t snapshot row per shown card; reused across keystrokes
    NSMutableData *_nextVisible;           // scratch for the next filter result, swapped with _visible
    NSUInteger _visibleCount;
    BOOL _needsFullReload;                 // next applyFilter reloads instead of diffing (new snapshot)
    BOOL _haystackKeepsPosition;           // the haystack being built re-filters without moving the strip
    NSArray<NSNumber *> *_keepPositionOldIDs; // shown item ids before a keep-position refilter, by position
    NSData *_keepPositionOldRows;          // their snapshot rows (uint32_t), same order
    NSSet<NSNumber *> *_keepPositionRefreshIDs; // cards refreshed even when they keep their slot
    NSData *_haystack;                     // folded search text of every row, nil until built
    NSData *_haystackSpans;                // HaystackSpan per row
    uint64_t _generation;                  // drops a haystack built for an earlier open
    NSCache<NSString *, NSImage *> *_icons;       // app icons, keyed by bundle id
    NSCache<NSString *, NSImage *> *_fileIcons;    // FILE card icons, keyed by path; shared across cards (review Important 2)
    NSCache<NSString *, NSString *> *_appNames;    // app display names, keyed by bundle id
    NSMutableArray<NSNumber *> *_rowIDs;   // snapshot of row ids, taken in -presentOnScreen:
    NSTimer *_ageTimer;                    // live "12 minutes ago" refresh while visible
    NSTextField *_noteField;               // note editor over a card's footer; nil when closed
    uint64_t _noteItemID;                  // item whose note is being edited
    BOOL _hidden;
    NSMutableSet<NSNumber *> *_revealedIDs; // Password cards whose eye toggle is on (this open only)
    BOOL _optionHeld;                      // ⌥ down: every shown Password card is revealed
    id _flagsMonitor;                      // local flagsChanged monitor while open
    NSMutableDictionary<NSNumber *, NSNumber *> *_passwordReadable; // item id -> decrypts (this open only)
}

- (instancetype)initWithDataSource:(id<ClipPickerDataSource>)dataSource onPick:(void (^)(NSArray<NSNumber *> *, BOOL))onPick
                                  onDelete:(void (^)(NSArray<NSNumber *> *))onDelete
{
    self = [super initWithContentRect:NSMakeRect(0, 0, 800, panel_height())
                            styleMask:NSWindowStyleMaskBorderless | NSWindowStyleMaskNonactivatingPanel
                              backing:NSBackingStoreBuffered
                                defer:YES];
    if (!self)
        return nil;
    _dataSource = dataSource;
    _onPick = [onPick copy];
    _onDelete = [onDelete copy];
    _deletedRows = [NSMutableIndexSet indexSet];
    _icons = [[NSCache alloc] init];
    _fileIcons = [[NSCache alloc] init];
    _appNames = [[NSCache alloc] init];

    self.level = NSPopUpMenuWindowLevel;
    self.collectionBehavior = NSWindowCollectionBehaviorCanJoinAllSpaces | NSWindowCollectionBehaviorFullScreenAuxiliary;
    self.opaque = NO;
    self.backgroundColor = NSColor.clearColor;
    self.hasShadow = YES;
    self.hidesOnDeactivate = NO;
    self.releasedWhenClosed = NO;
    self.delegate = self;

    NSVisualEffectView *background = [[NSVisualEffectView alloc] init];
    // Popover (not HUD): follows the system light/dark appearance instead of
    // a fixed grey.
    background.material = NSVisualEffectMaterialPopover;
    background.blendingMode = NSVisualEffectBlendingModeBehindWindow;
    background.state = NSVisualEffectStateActive;
    background.wantsLayer = YES;
    background.layer.cornerRadius = kPanelCornerRadius;
    background.layer.masksToBounds = YES;
    // Soft white wash over the blur (dark in dark mode) so the panel reads
    // lighter and cleaner than the bare popover material.
    ClipPillView *wash = [[ClipPillView alloc] init];
    wash.fillColor = NSColor.textBackgroundColor;
    wash.fillAlpha = 0.45;
    wash.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
    [background addSubview:wash];
    NSView *container = [[NSView alloc] init];
    self.contentView = container;
    [container addSubview:background];
    _background = background;

    NSCollectionViewFlowLayout *layout = [[NSCollectionViewFlowLayout alloc] init];
    layout.scrollDirection = NSCollectionViewScrollDirectionHorizontal;
    layout.itemSize = NSMakeSize(ClipCardWidth, ClipCardHeight);
    layout.minimumLineSpacing = kMargin;
    layout.sectionInset = NSEdgeInsetsMake(kStripInset, kStripInset, kStripInset, kStripInset);

    _collection = [[NSCollectionView alloc] init];
    _collection.collectionViewLayout = layout;
    _collection.dataSource = self;
    _collection.selectable = YES;
    _collection.allowsMultipleSelection = YES;
    // Selection is owned by _sel (clip_selection): the delegate rejects every
    // selection change the collection view would make on its own (arrows,
    // rubber band), so what is shown always matches what Return/Cmd+C act on.
    _collection.delegate = self;
    _collection.backgroundColors = @[ NSColor.clearColor ];
    [_collection registerClass:ClipCardItem.class forItemWithIdentifier:kCardID];

    NSScrollView *scroll = [[NSScrollView alloc] init];
    scroll.documentView = _collection;
    scroll.drawsBackground = NO;
    scroll.hasHorizontalScroller = YES;
    // Overlay scroller: a legacy (mouse) scroller would take ~15 pt from the
    // bottom and break the equal margins around the cards.
    scroll.scrollerStyle = NSScrollerStyleOverlay;
    scroll.autohidesScrollers = YES;
    scroll.wantsLayer = YES;   // hosts the filter cross-fade
    [background addSubview:scroll];
    _scroll = scroll;
    // Scrolling the strip recycles card views: cancel a note edit then.
    scroll.contentView.postsBoundsChangedNotifications = YES;
    [NSNotificationCenter.defaultCenter addObserver:self
                                           selector:@selector(stripDidScroll:)
                                               name:NSViewBoundsDidChangeNotification
                                             object:scroll.contentView];

    // Search row: hidden until the first keystroke, then revealed above the
    // strip with an animated gradient glow around the pill.
    _searchRow = [[NSView alloc] init];
    _searchRow.hidden = YES;
    [background addSubview:_searchRow];

    _glow = [[ClipSearchGlowView alloc] init];
    [_searchRow addSubview:_glow];

    // Search pill: a soft rounded fill with a magnifier and a borderless field.
    _searchPill = [[ClipPillView alloc] init];
    _searchPill.fillAlpha = 0.07;
    _searchPill.layer.cornerRadius = kSearchRowHeight / 2;
    [_searchRow addSubview:_searchPill];

    NSImageSymbolConfiguration *glassConfig =
        [NSImageSymbolConfiguration configurationWithPointSize:13 weight:NSFontWeightMedium];
    _glass = [NSImageView imageViewWithImage:
        [[NSImage imageWithSystemSymbolName:@"magnifyingglass" accessibilityDescription:nil]
            imageWithSymbolConfiguration:glassConfig]];
    _glass.contentTintColor = NSColor.secondaryLabelColor;
    [_searchPill addSubview:_glass];

    _search = [[NSTextField alloc] init];
    _search.bezeled = NO;
    _search.bordered = NO;
    _search.drawsBackground = NO;
    _search.focusRingType = NSFocusRingTypeNone;
    _search.font = [NSFont systemFontOfSize:14];
    _search.placeholderString = NSLocalizedString(@"clip.search.placeholder", nil);
    _search.usesSingleLineMode = YES;
    _search.cell.scrollable = YES;
    _search.delegate = self;
    [_searchPill addSubview:_search];

    // Kind filter chips: text-only, the selected one gets an accent pill.
    NSArray<NSString *> *labels = @[
        NSLocalizedString(@"clip.filter.all", nil), NSLocalizedString(@"clip.card.text", nil),
        NSLocalizedString(@"clip.card.link", nil), NSLocalizedString(@"clip.card.image", nil),
        NSLocalizedString(@"clip.card.file", nil), NSLocalizedString(@"clip.card.password", nil)
    ];
    NSMutableArray<ClipFilterChip *> *chips = [NSMutableArray arrayWithCapacity:labels.count];
    for (NSUInteger i = 0; i < labels.count; i++) {
        NSColor *tint = i == 0 ? NSColor.labelColor : ClipKindColor(kFilterKinds[i - 1]);
        ClipFilterChip *chip = [ClipFilterChip chipWithTitle:labels[i] tint:tint target:self
                                                      action:@selector(filterChanged:)];
        chip.tag = (NSInteger)i;
        [_searchRow addSubview:chip];
        [chips addObject:chip];
    }
    _chips = chips;
    [self selectFilter:0];

    _empty = [NSTextField labelWithString:NSLocalizedString(@"clip.empty", nil)];
    _empty.textColor = NSColor.secondaryLabelColor;
    _empty.alignment = NSTextAlignmentCenter;
    [background addSubview:_empty];

    _hint = [NSTextField labelWithString:@""];
    _hint.font = [NSFont systemFontOfSize:11.0 weight:NSFontWeightMedium];
    _hint.textColor = NSColor.secondaryLabelColor;
    _hint.alignment = NSTextAlignmentCenter;
    _hint.hidden = YES;
    [background addSubview:_hint];

    [_collection registerForDraggedTypes:@[ kPinDragType ]];

    // Panel edge: the same gradient as the search pill glows faintly along
    // the inside of the edge whenever the picker is open (the outer half of
    // the stroke is clipped by the rounded background), over a hairline.
    background.layer.borderWidth = 1.0;
    _edgeGlow = [[ClipSearchGlowView alloc] init];
    _edgeGlow.cornerRadius = kPanelCornerRadius;
    _edgeGlow.ringWidth = 1.5;
    _edgeGlow.haloWidth = 6.0;
    _edgeGlow.haloOpacity = 0.14f;
    _edgeGlow.alphaValue = 0;
    _edgeGlow.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
    [background addSubview:_edgeGlow];

    _visible = [NSMutableData data];
    _nextVisible = [NSMutableData data];
    _kinds = [NSMutableData data];
    [self layoutForWidth:800];
    return self;
}

/// Frames for a panel of the given width: search row on top (field + filter
/// centered as one group), card strip below, empty label centered on the strip.
- (void)layoutForWidth:(CGFloat)width
{
    _scroll.frame = NSMakeRect(0, 0, width, strip_height());
    CGFloat chipsWidth = 0;
    for (ClipFilterChip *chip in _chips)
        chipsWidth += chip.intrinsicContentSize.width + kChipGap;
    CGFloat rowWidth = kSearchFieldWidth + kSearchChipsGap + chipsWidth - kChipGap;
    CGFloat x = floor((width - rowWidth) / 2);
    // The row view extends ClipSearchGlowOutset past the pill on every side so
    // the glow is not clipped; the pill itself sits kMargin below the expanded
    // panel's top edge, and the strip's own top inset gives the gap below it.
    CGFloat o = ClipSearchGlowOutset;
    _searchRow.frame = NSMakeRect(0, strip_height() - o, width, kSearchRowHeight + 2 * o);
    CGFloat y = o;

    _searchPill.frame = NSMakeRect(x, y, kSearchFieldWidth, kSearchRowHeight);
    _glow.frame = NSInsetRect(_searchPill.frame, -o, -o);
    _glass.frame = NSMakeRect(12, floor((kSearchRowHeight - 16) / 2), 16, 16);
    CGFloat textHeight = ceil(_search.intrinsicContentSize.height);
    _search.frame = NSMakeRect(34, floor((kSearchRowHeight - textHeight) / 2),
                               kSearchFieldWidth - 34 - 12, textHeight);

    CGFloat cx = x + kSearchFieldWidth + kSearchChipsGap;
    for (ClipFilterChip *chip in _chips) {
        NSSize size = chip.intrinsicContentSize;
        chip.frame = NSMakeRect(cx, y + floor((kSearchRowHeight - size.height) / 2), size.width, size.height);
        cx += size.width + kChipGap;
    }
    _empty.frame = NSMakeRect(0, strip_height() / 2 - 10, width, 20);
    // In the strip's bottom inset, under the cards.
    _hint.frame = NSMakeRect(0, floor((kStripInset - 16) / 2), width, 16);
}

- (BOOL)canBecomeKeyWindow
{
    return YES;
}

- (void)presentOnScreen:(NSScreen *)screen
{
    // Nearly full width with a small gap to the left, right and bottom screen
    // edges (screen.frame, not visibleFrame: the panel floats above the Dock,
    // at NSPopUpMenuWindowLevel). All four corners are rounded.
    NSRect frame = NSMakeRect(screen.frame.origin.x + kScreenGap, screen.frame.origin.y + kScreenGap,
                              screen.frame.size.width - 2 * kScreenGap, panel_height());
    // The window is always tall enough for the search row; only the visible
    // background grows into it (see -showSearchRow), which animates on the
    // GPU instead of resizing the window every frame. The empty area above
    // is fully transparent, so clicks pass through it.
    [self setFrame:frame display:NO];
    _background.frame = [self backgroundFrameExpanded:NO];
    _edgeGlow.frame = NSInsetRect(_background.bounds, -ClipSearchGlowOutset, -ClipSearchGlowOutset);
    // The edge glow is always on while the picker is open.
    _edgeGlow.alphaValue = 1;
    [_edgeGlow startAnimating];
    [_background.effectiveAppearance performAsCurrentDrawingAppearance:^{
        self->_background.layer.borderColor = [NSColor.labelColor colorWithAlphaComponent:0.08].CGColor;
    }];
    [self layoutForWidth:frame.size.width];
    _hidden = NO;
    _search.stringValue = @"";
    [self selectFilter:0];
    _searchShown = NO;
    _searchRow.hidden = YES;
    _searchRow.alphaValue = 0;
    _hint.hidden = YES;
    _haystackKeepsPosition = NO;
    [self takeSnapshot];
    [self applyFilter];
    // Open on the newest unpinned card (the pinned group stays in view before it).
    NSUInteger pinned = [self visiblePinnedCount];
    if (pinned > 0 && pinned < _visibleCount) {
        clip_selection_set(&_sel, pinned);
        [_collection layoutSubtreeIfNeeded];
        [self applySelectionScrolling:YES];
    }
    [self makeKeyAndOrderFront:nil];
    [self makeFirstResponder:_collection];
    [self startAgeTimer];
    [self startOptionReveal];
}

/// Snapshots the row ids and kinds shown (history order: pinned first), starts
/// the haystack build and asks the next -applyFilter for a full reload. Taken
/// on open and again after pinning or reordering changes the order.
- (void)takeSnapshot
{
    NSUInteger count = [_dataSource clipItemCount];
    _rowIDs = [NSMutableArray arrayWithCapacity:count];
    _kinds.length = count * sizeof(ClipKind);
    _visible.length = count * sizeof(uint32_t);
    _nextVisible.length = count * sizeof(uint32_t);
    ClipKind *kinds = _kinds.mutableBytes;
    NSMutableArray<NSString *> *contentPaths = [NSMutableArray arrayWithCapacity:count];
    NSMutableArray<NSString *> *bundleIDs = [NSMutableArray arrayWithCapacity:count];
    NSMutableArray<NSString *> *notes = [NSMutableArray arrayWithCapacity:count];
    for (NSUInteger i = 0; i < count; i++) {
        ClipItem item = [_dataSource clipItemAtIndex:i];
        [_rowIDs addObject:@(item.id)];
        kinds[i] = item.kind;
        NSString *path = item.kind == CLIP_KIND_IMAGE ? nil : [_dataSource clipBlobPathForItem:&item];
        [contentPaths addObject:path ?: @""];
        [bundleIDs addObject:@(item.source_app)];
        [notes addObject:[_dataSource clipNoteForItemID:item.id] ?: @""];
    }
    _haystack = nil;   // the rows changed: the old spans no longer line up
    _haystackSpans = nil;
    [self buildHaystackWithPaths:contentPaths bundleIDs:bundleIDs notes:notes];
    _needsFullReload = YES;
    [_deletedRows removeAllIndexes];
}

/// Rebuilds the search haystack for the current rows (e.g. after a note
/// changed) and keeps filtering with the current one until it arrives.
- (void)rebuildHaystackKeepingPosition
{
    NSUInteger count = _rowIDs.count;
    const ClipKind *kinds = _kinds.bytes;
    NSMutableArray<NSString *> *contentPaths = [NSMutableArray arrayWithCapacity:count];
    NSMutableArray<NSString *> *bundleIDs = [NSMutableArray arrayWithCapacity:count];
    NSMutableArray<NSString *> *notes = [NSMutableArray arrayWithCapacity:count];
    for (NSUInteger i = 0; i < count; i++) {
        ClipItem item = { 0 };
        uint64_t itemID = _rowIDs[i].unsignedLongLongValue;
        BOOL found = [_dataSource clipItemWithID:itemID item:&item];
        NSString *path = found && kinds[i] != CLIP_KIND_IMAGE ? [_dataSource clipBlobPathForItem:&item] : nil;
        [contentPaths addObject:path ?: @""];
        [bundleIDs addObject:found ? @(item.source_app) : @""];
        [notes addObject:[_dataSource clipNoteForItemID:itemID] ?: @""];
    }
    _haystackKeepsPosition = YES;
    [self buildHaystackWithPaths:contentPaths bundleIDs:bundleIDs notes:notes];
}

/// `spans` (HaystackSpan per row of `ids`) reordered to the current rows;
/// nil when the current rows are not the same items.
- (nullable NSData *)spans:(NSData *)spans builtForIDs:(NSArray<NSNumber *> *)ids
{
    if ([ids isEqualToArray:_rowIDs])
        return spans;
    NSUInteger count = _rowIDs.count;
    if (ids.count != count)
        return nil;
    NSMutableDictionary<NSNumber *, NSNumber *> *builtRow = [NSMutableDictionary dictionaryWithCapacity:count];
    for (NSUInteger i = 0; i < count; i++)
        builtRow[ids[i]] = @(i);
    NSMutableData *out = [NSMutableData dataWithLength:count * sizeof(HaystackSpan)];
    const HaystackSpan *in = spans.bytes;
    for (NSUInteger i = 0; i < count; i++) {
        NSNumber *from = builtRow[_rowIDs[i]];
        if (!from)
            return nil;
        ((HaystackSpan *)out.mutableBytes)[i] = in[from.unsignedIntegerValue];
    }
    return out;
}

/// Re-reads the history order after pin/unpin, which moves items but changes
/// no content: the built haystack is kept and its spans are permuted by item
/// id, so a search stays applied without a rebuild. NO (nothing changed) when
/// the item set differs or the haystack is not built yet; take a snapshot then.
- (BOOL)reorderSnapshot
{
    NSUInteger count = [_dataSource clipItemCount];
    if (count != _rowIDs.count || !_haystackSpans || _deletedRows.count > 0)
        return NO;
    NSMutableDictionary<NSNumber *, NSNumber *> *oldRow = [NSMutableDictionary dictionaryWithCapacity:count];
    for (NSUInteger i = 0; i < count; i++)
        oldRow[_rowIDs[i]] = @(i);
    NSMutableArray<NSNumber *> *rowIDs = [NSMutableArray arrayWithCapacity:count];
    NSMutableData *kinds = [NSMutableData dataWithLength:count * sizeof(ClipKind)];
    NSMutableData *spans = [NSMutableData dataWithLength:count * sizeof(HaystackSpan)];
    const HaystackSpan *oldSpans = _haystackSpans.bytes;
    for (NSUInteger i = 0; i < count; i++) {
        ClipItem item = [_dataSource clipItemAtIndex:i];
        NSNumber *from = oldRow[@(item.id)];
        if (!from)
            return NO;
        [rowIDs addObject:@(item.id)];
        ((ClipKind *)kinds.mutableBytes)[i] = item.kind;
        ((HaystackSpan *)spans.mutableBytes)[i] = oldSpans[from.unsignedIntegerValue];
    }
    _rowIDs = rowIDs;
    _kinds = kinds;
    _haystackSpans = spans;
    _needsFullReload = YES;
    return YES;
}

- (void)dismiss
{
    [self finishNoteEditingSaving:NO];
    [self stopOptionReveal];
    [self orderOut:nil];
    [self stopAgeTimer];
    [NSObject cancelPreviousPerformRequestsWithTarget:self selector:@selector(applyFilter) object:nil];
    [_glow stopAnimating];
    [_edgeGlow stopAnimating];
    _edgeGlow.alphaValue = 0;
    _searchShown = NO;
    _searchRow.hidden = YES;
    [_icons removeAllObjects];
    [_fileIcons removeAllObjects];
    [_appNames removeAllObjects];
    [ClipCardView purgeThumbnailCache];
    // Drop card views (and their images) while hidden; spec: release on close.
    _hidden = YES;
    _rowIDs = nil;
    _generation++;
    _haystack = nil;
    _haystackSpans = nil;
    _visibleCount = 0;
    [_collection reloadData];
}

#pragma mark - Search

/// An app's display name from its bundle id ("Finder", "Visual Studio
/// Code"), or the localized "other device" label for Universal Clipboard.
/// Stateless (LaunchServices + a filesystem stat), so it is safe on any
/// queue and touches no panel state.
static NSString *resolve_app_name(NSString *bundleID)
{
    if (bundleID.length == 0)
        return nil;
    if ([bundleID isEqualToString:ClipPasteboardWatcher.otherDeviceSourceID])
        return NSLocalizedString(@"clip.card.otherDevice", nil);
    NSURL *url = [NSWorkspace.sharedWorkspace URLForApplicationWithBundleIdentifier:bundleID];
    if (!url)
        return nil;
    NSString *display = [NSFileManager.defaultManager displayNameAtPath:url.path];
    if ([display.pathExtension isEqualToString:@"app"])
        display = display.stringByDeletingPathExtension;
    return display;
}

/// Reads a blob's first `limit` bytes; nil when it cannot be read.
static NSData *read_prefix(NSString *path, NSUInteger limit)
{
    if (path.length == 0)
        return nil;
    NSFileHandle *handle = [NSFileHandle fileHandleForReadingAtPath:path];
    if (!handle)
        return nil;
    NSData *data = [handle readDataUpToLength:limit error:nil];
    [handle closeFile];
    return data;
}

/// Appends `text` folded (clip_search_fold) to `arena`, followed by '\n'.
static void append_folded(NSMutableData *arena, const char *utf8, size_t len)
{
    if (len == 0)
        return;
    NSUInteger start = arena.length;
    // Folding never grows the text, so len + NUL is always enough room.
    arena.length = start + len + 1;
    size_t written = clip_search_fold(utf8, len, (char *)arena.mutableBytes + start, len + 1);
    ((char *)arena.mutableBytes)[start + written] = '\n';
    arena.length = start + written + 1;
}

/// Builds every row's folded search text off-main: the payload prefix of
/// text/link items, the decoded file paths of file items, and the source app
/// name + bundle id and the note of every item. Filtering on the kind keyword
/// works until it arrives; the filter is then re-applied.
- (void)buildHaystackWithPaths:(NSArray<NSString *> *)paths
                     bundleIDs:(NSArray<NSString *> *)bundleIDs
                         notes:(NSArray<NSString *> *)notes
{
    uint64_t generation = ++_generation;
    NSData *kindsCopy = [_kinds copy];
    NSArray<NSNumber *> *builtIDs = [_rowIDs copy];   // row order the spans are built in
    id<ClipPickerDataSource> dataSource = _dataSource;   // decrypts Password rows off-main
    __weak ClipPickerPanel *weakSelf = self;
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        const ClipKind *kinds = kindsCopy.bytes;
        NSUInteger count = paths.count;
        NSMutableData *arena = [NSMutableData dataWithCapacity:count * 256];
        NSMutableData *spans = [NSMutableData dataWithLength:count * sizeof(HaystackSpan)];
        NSMutableDictionary<NSString *, NSString *> *names = [NSMutableDictionary dictionary];
        for (NSUInteger i = 0; i < count; i++) {
            @autoreleasepool {
                NSUInteger start = arena.length;
                if (kinds[i] == CLIP_KIND_TEXT || kinds[i] == CLIP_KIND_LINK) {
                    NSData *data = read_prefix(paths[i], kSearchContentBytes);
                    append_folded(arena, data.bytes, data.length);
                } else if (kinds[i] == CLIP_KIND_PASSWORD) {
                    // Searchable by content: the plaintext only ever lives in this
                    // in-memory arena, never on disk.
                    NSData *cipher = read_prefix(paths[i], kSearchContentBytes);
                    NSData *plain = cipher ? [dataSource clipDecryptPassword:cipher] : nil;
                    append_folded(arena, plain.bytes, plain.length);
                } else if (kinds[i] == CLIP_KIND_FILE) {
                    NSData *data = read_prefix(paths[i], kSearchFileListBytes);
                    NSString *list = data ? [[NSString alloc] initWithData:data encoding:NSUTF8StringEncoding] : nil;
                    for (NSString *line in [list componentsSeparatedByString:@"\n"]) {
                        // Payload lines are file URLs; search the decoded path
                        // so names with spaces/diacritics match as typed.
                        NSString *path = [NSURL URLWithString:line].path;
                        const char *utf8 = path.UTF8String;
                        if (utf8)
                            append_folded(arena, utf8, strlen(utf8));
                    }
                }
                NSString *bundleID = bundleIDs[i];
                if (bundleID.length > 0) {
                    NSString *name = names[bundleID];
                    if (!name) {
                        name = resolve_app_name(bundleID) ?: @"";
                        names[bundleID] = name;
                    }
                    const char *nameUTF8 = name.UTF8String;
                    append_folded(arena, nameUTF8, strlen(nameUTF8));
                    const char *idUTF8 = bundleID.UTF8String;
                    append_folded(arena, idUTF8, strlen(idUTF8));
                }
                const char *noteUTF8 = notes[i].UTF8String;
                if (noteUTF8 && noteUTF8[0])
                    append_folded(arena, noteUTF8, strlen(noteUTF8));
                HaystackSpan *span = (HaystackSpan *)spans.mutableBytes + i;
                span->offset = (uint32_t)start;
                span->length = (uint32_t)(arena.length - start);
            }
        }
        dispatch_async(dispatch_get_main_queue(), ^{
            ClipPickerPanel *strongSelf = weakSelf;
            if (!strongSelf || strongSelf->_generation != generation)
                return;
            // A pin/unpin may have reordered the rows (-reorderSnapshot)
            // while this was building: line the spans up by item id.
            NSData *aligned = [strongSelf spans:spans builtForIDs:builtIDs];
            if (!aligned)
                return;   // the item set changed too; a newer snapshot rebuilds
            strongSelf->_haystack = arena;
            strongSelf->_haystackSpans = aligned;
            BOOL keep = strongSelf->_haystackKeepsPosition;
            strongSelf->_haystackKeepsPosition = NO;
            if (strongSelf->_search.stringValue.length == 0)
                return;
            if (keep)
                [strongSelf refilterKeepingPosition];
            else
                [strongSelf applyFilter];
        });
    });
}

/// Recomputes the shown rows from the query and the kind filter. On open the
/// strip is reloaded; afterwards only the cards that leave or join are
/// deleted/inserted (animated), so cards that stay keep their view and
/// thumbnail instead of flashing through a full reload.
- (void)applyFilter
{
    NSUInteger count = _rowIDs.count;
    const char *query = _search.stringValue.UTF8String ?: "";
    ClipSearchQuery q;
    clip_search_parse(&q, query, strlen(query));
    NSInteger segment = _filterIndex;
    const ClipKind *kinds = _kinds.bytes;
    uint32_t *next = _nextVisible.mutableBytes;
    const char *haystack = _haystack.bytes;
    const HaystackSpan *spans = _haystackSpans.bytes;
    NSUInteger nextCount = 0;
    for (NSUInteger i = 0; i < count; i++) {
        if (segment > 0 && kinds[i] != kFilterKinds[segment - 1])
            continue;
        if ([_deletedRows containsIndex:i])
            continue;
        const char *text = spans ? haystack + spans[i].offset : "";
        size_t length = spans ? spans[i].length : 0;
        if (clip_search_match(&q, kinds[i], text, length))
            next[nextCount++] = (uint32_t)i;
    }

    const uint32_t *old = _visible.bytes;
    NSUInteger oldCount = _visibleCount;
    BOOL fullReload = _needsFullReload;
    _needsFullReload = NO;
    if (!fullReload && oldCount == nextCount && (nextCount == 0 || memcmp(old, next, nextCount * sizeof(uint32_t)) == 0))
        return;   // same cards: nothing to redraw
    // Cards move or reload below: the note field sits on one card's view and
    // must not stay on a recycled one.
    [self finishNoteEditingSaving:NO];

    // Both lists are ascending snapshot rows, so one merge pass finds the
    // cards that leave (old index) and join (new index).
    NSMutableSet<NSIndexPath *> *deleted = [NSMutableSet set];
    NSMutableSet<NSIndexPath *> *inserted = [NSMutableSet set];
    if (!fullReload) {
        NSUInteger a = 0, b = 0;
        while (a < oldCount || b < nextCount) {
            if (b >= nextCount || (a < oldCount && old[a] < next[b])) {
                [deleted addObject:[NSIndexPath indexPathForItem:(NSInteger)a++ inSection:0]];
            } else if (a >= oldCount || next[b] < old[a]) {
                [inserted addObject:[NSIndexPath indexPathForItem:(NSInteger)b++ inSection:0]];
            } else {
                a++;
                b++;
            }
        }
    }

    NSMutableData *swap = _visible;
    _visible = _nextVisible;
    _nextVisible = swap;
    _visibleCount = nextCount;

    NSIndexPath *first = [NSIndexPath indexPathForItem:0 inSection:0];
    if (fullReload && _keepPositionOldIDs.count == _visibleCount && _visibleCount > 0) {
        // Same cards, new order: refresh only the slots holding another item,
        // another snapshot row (the card's click/menu blocks capture it) or a
        // card whose pin state just changed.
        NSArray<NSNumber *> *ids = [self visibleItemIDs];
        const uint32_t *rows = _visible.bytes;
        const uint32_t *oldRows = _keepPositionOldRows.bytes;
        NSMutableSet<NSIndexPath *> *changed = [NSMutableSet set];
        for (NSUInteger i = 0; i < _visibleCount; i++) {
            if (![ids[i] isEqualToNumber:_keepPositionOldIDs[i]] || rows[i] != oldRows[i] ||
                [_keepPositionRefreshIDs containsObject:ids[i]])
                [changed addObject:[NSIndexPath indexPathForItem:(NSInteger)i inSection:0]];
        }
        if (changed.count > 0)
            [_collection reloadItemsAtIndexPaths:changed];
    } else if (fullReload) {
        [_collection reloadData];
        if (_visibleCount > 0 && !_keepScrollOnFilter)
            [_collection scrollToItemsAtIndexPaths:[NSSet setWithObject:first]
                                    scrollPosition:NSCollectionViewScrollPositionLeadingEdge];
    } else {
        // Apply the change without moving cards frame by frame (NSCollectionView
        // layout animation stutters with shadowed cards) and cross-fade the
        // old strip into the new one on the GPU instead. Cards that stay keep
        // their views; re-shown ones get their thumbnail from the cache.
        CATransition *fade = [CATransition animation];
        fade.type = kCATransitionFade;
        fade.duration = 0.18;
        fade.timingFunction = [CAMediaTimingFunction functionWithName:kCAMediaTimingFunctionEaseOut];
        [_scroll.layer addAnimation:fade forKey:@"filter"];
        [NSAnimationContext runAnimationGroup:^(NSAnimationContext *context) {
            context.duration = 0;
            context.allowsImplicitAnimation = NO;
            [self->_collection performBatchUpdates:^{
                [self->_collection deleteItemsAtIndexPaths:deleted];
                [self->_collection insertItemsAtIndexPaths:inserted];
            } completionHandler:nil];
        }];
        NSClipView *clip = _scroll.contentView;
        // A new query/filter starts from the first card; a delete keeps the
        // strip where it is (the selection stays at the deleted spot).
        if (clip.bounds.origin.x != 0 && !_keepScrollOnFilter) {
            [clip scrollToPoint:NSMakePoint(0, clip.bounds.origin.y)];
            [_scroll reflectScrolledClipView:clip];
        }
    }
    _empty.stringValue = NSLocalizedString(count == 0 ? @"clip.empty" : @"clip.search.noResults", nil);
    _empty.hidden = _visibleCount > 0;
    clip_selection_reset(&_sel, _visibleCount);
    [self applySelectionScrolling:NO];
}

/// Shows _sel in the collection view and, when asked, scrolls the cursor
/// card into view. Programmatic selection bypasses the delegate veto.
- (void)applySelectionScrolling:(BOOL)scroll
{
    size_t lo, hi;
    if (clip_selection_range(&_sel, &lo, &hi) == 0) {
        _collection.selectionIndexPaths = [NSSet set];
        return;
    }
    NSMutableSet<NSIndexPath *> *paths = [NSMutableSet setWithCapacity:hi - lo + 1];
    for (size_t i = lo; i <= hi; i++)
        [paths addObject:[NSIndexPath indexPathForItem:(NSInteger)i inSection:0]];
    _collection.selectionIndexPaths = paths;
    if (scroll) {
        NSIndexPath *cursor = [NSIndexPath indexPathForItem:(NSInteger)_sel.cursor inSection:0];
        [_collection scrollToItemsAtIndexPaths:[NSSet setWithObject:cursor]
                                scrollPosition:NSCollectionViewScrollPositionNearestVerticalEdge |
                                               NSCollectionViewScrollPositionNearestHorizontalEdge];
    }
}

/// Snapshot rows of the selected cards, in on-screen order (newest first).
- (NSIndexSet *)selectedRows
{
    size_t lo, hi;
    NSMutableIndexSet *rows = [NSMutableIndexSet indexSet];
    if (clip_selection_range(&_sel, &lo, &hi) == 0 || hi >= _visibleCount)
        return rows;
    const uint32_t *visible = _visible.bytes;
    for (size_t i = lo; i <= hi; i++)
        [rows addIndex:visible[i]];
    return rows;
}

/// Item ids of the selected cards, in selection order (anchor → cursor):
/// a selection grown right to left starts with the rightmost card.
- (NSArray<NSNumber *> *)selectedItemIDs
{
    // Walk the shown cards, not the row numbers: a row set is sorted by history row, which
    // differs from the order shown (pinned cards, search) and so from the order clicked.
    size_t lo, hi;
    NSMutableArray<NSNumber *> *ids = [NSMutableArray array];
    if (clip_selection_range(&_sel, &lo, &hi) == 0 || hi >= _visibleCount)
        return ids;
    const uint32_t *visible = _visible.bytes;
    for (size_t i = lo; i <= hi; i++)
        [ids addObject:_rowIDs[visible[i]]];
    if (clip_selection_is_reversed(&_sel))
        return ids.reverseObjectEnumerator.allObjects;
    return ids;
}

- (void)copySelected
{
    NSArray<NSNumber *> *ids = [self selectedItemIDs];
    if (ids.count > 0)
        _onPick(ids, NO);
}

/// Removes the selected cards from the history; the picker stays open, the
/// strip cross-fades to the remaining cards and the selection stays where the
/// deleted cards were (the card that moves into that spot, or the last one).
/// Pinned cards are skipped: they must be unpinned first. When only pinned
/// cards were selected nothing is deleted and a short hint says so.
- (void)deleteSelected
{
    NSIndexSet *selected = [self selectedRows];
    if (selected.count == 0)
        return;
    NSMutableIndexSet *rows = [NSMutableIndexSet indexSet];
    [selected enumerateIndexesUsingBlock:^(NSUInteger row, BOOL *stop) {
        (void)stop;
        if (![self isPinnedRow:row])
            [rows addIndex:row];
    }];
    if (rows.count == 0) {
        [self showHint:NSLocalizedString(@"clip.pin.deleteHint", nil)];
        return;
    }
    size_t lo, hi;
    clip_selection_range(&_sel, &lo, &hi);
    NSMutableArray<NSNumber *> *ids = [NSMutableArray arrayWithCapacity:rows.count];
    [rows enumerateIndexesUsingBlock:^(NSUInteger row, BOOL *stop) {
        (void)stop;
        [ids addObject:self->_rowIDs[row]];
    }];
    [_deletedRows addIndexes:rows];
    _onDelete(ids);
    _keepScrollOnFilter = YES;
    [self applyFilter];
    _keepScrollOnFilter = NO;
    clip_selection_set(&_sel, lo);   // clamped to the last remaining card
    [self applySelectionScrolling:YES];
}

#pragma mark - Notes

/// Edits the note of the single selected card in a field over its footer:
/// Return saves, Esc or a click elsewhere cancels.
- (void)editNoteOfSelected
{
    NSIndexSet *rows = [self selectedRows];
    if (rows.count != 1 || _noteField)
        return;
    uint32_t row = (uint32_t)rows.firstIndex;
    uint64_t itemID = _rowIDs[row].unsignedLongLongValue;
    const uint32_t *visible = _visible.bytes;
    NSView *card = nil;
    for (NSUInteger i = 0; i < _visibleCount; i++) {
        if (visible[i] == row) {
            // The selected card may be scrolled out of view: bring it in first,
            // so the editor has a card to sit on.
            NSIndexPath *path = [NSIndexPath indexPathForItem:(NSInteger)i inSection:0];
            [_collection scrollToItemsAtIndexPaths:[NSSet setWithObject:path]
                                    scrollPosition:NSCollectionViewScrollPositionNearestVerticalEdge |
                                                   NSCollectionViewScrollPositionNearestHorizontalEdge];
            [_collection layoutSubtreeIfNeeded];
            card = [_collection itemAtIndexPath:path].view;
            break;
        }
    }
    if (!card)
        return;
    // A field inside the panel itself, over the card's footer: the panel is
    // the key window (a popover's own window never becomes key while the
    // non-activating panel leaves another app frontmost).
    NSTextField *field = [NSTextField textFieldWithString:[_dataSource clipNoteForItemID:itemID] ?: @""];
    field.placeholderString = NSLocalizedString(@"clip.note.placeholder", nil);
    field.font = [NSFont systemFontOfSize:12.0];
    field.bezelStyle = NSTextFieldRoundedBezel;
    field.delegate = self;
    NSRect bounds = card.bounds;
    CGFloat height = 24.0;
    CGFloat y = card.isFlipped ? NSHeight(bounds) - height - 8.0 : 8.0;
    field.frame = NSMakeRect(8.0, y, NSWidth(bounds) - 16.0, height);
    [card addSubview:field];
    _noteField = field;
    _noteItemID = itemID;
    [self makeFirstResponder:field];
}

/// Ends note editing: Return saves, Esc / focus leaving the field cancels.
- (void)finishNoteEditingSaving:(BOOL)save
{
    NSTextField *field = _noteField;
    uint64_t itemID = _noteItemID;
    if (!field)
        return;
    _noteField = nil;   // first: the end-editing notification below re-enters
    _noteItemID = 0;
    NSString *text = field.stringValue;
    [self makeFirstResponder:nil];
    [field removeFromSuperview];
    if (save) {
        [_dataSource clipSetNote:text itemID:itemID];
        [self reloadAfterNoteChangeOfItemID:itemID];
    }
}

- (void)stripDidScroll:(NSNotification *)notification
{
    (void)notification;
    if (_noteField)
        [self finishNoteEditingSaving:NO];
}

/// YES while the note field is being edited.
- (BOOL)isEditingNote
{
    NSText *editor = _noteField.currentEditor;
    return editor != nil && self.firstResponder == editor;
}

/// Focus left the note field some other way (a click on a card or the
/// search field): cancel, like Esc.
- (void)controlTextDidEndEditing:(NSNotification *)notification
{
    if (_noteField && notification.object == _noteField)
        [self finishNoteEditingSaving:NO];
}

- (void)editNoteFromMenu:(id)sender
{
    (void)sender;
    [self editNoteOfSelected];
}

/// Re-reads the snapshot after a note changed: the haystack is rebuilt (the
/// note is searchable) and the strip keeps its position; the card is refreshed.
- (void)reloadAfterNoteChangeOfItemID:(uint64_t)itemID
{
    [self rememberVisibleCards];
    _keepPositionRefreshIDs = [NSSet setWithObject:@(itemID)];
    // A note changes no row's place: keep filtering with the current haystack
    // until the rebuilt one (with the note) arrives, rather than matching
    // nothing (an emptied strip, a lost selection).
    [self rebuildHaystackKeepingPosition];
    _needsFullReload = YES;
    [self refilterKeepingPosition];
}

#pragma mark - Pinning

/// Live pinned state of a snapshot row (NO when the item is gone).
- (BOOL)isPinnedRow:(NSUInteger)row
{
    ClipItem item;
    return [_dataSource clipItemWithID:_rowIDs[row].unsignedLongLongValue item:&item] &&
           (item.flags & CLIP_ITEM_PINNED) != 0;
}

/// Shown cards at the front of the strip that are pinned (the pinned group).
- (NSUInteger)visiblePinnedCount
{
    const uint32_t *visible = _visible.bytes;
    NSUInteger n = 0;
    while (n < _visibleCount && [self isPinnedRow:visible[n]])
        n++;
    return n;
}

- (void)showHint:(NSString *)text
{
    [NSObject cancelPreviousPerformRequestsWithTarget:self selector:@selector(fadeHint) object:nil];
    _hint.stringValue = text;
    _hint.alphaValue = 1;
    _hint.hidden = NO;
    [self performSelector:@selector(fadeHint) withObject:nil afterDelay:kHintDuration];
}

- (void)fadeHint
{
    [NSAnimationContext runAnimationGroup:^(NSAnimationContext *context) {
        context.duration = 0.3;
        self->_hint.animator.alphaValue = 0;
    }];
}

/// Pins every selected card when any of them is unpinned, else unpins them all.
- (void)togglePinSelected
{
    NSArray<NSNumber *> *ids = [self selectedItemIDs];
    if (ids.count == 0)
        return;
    __block BOOL anyUnpinned = NO;
    [[self selectedRows] enumerateIndexesUsingBlock:^(NSUInteger row, BOOL *stop) {
        if (![self isPinnedRow:row]) {
            anyUnpinned = YES;
            *stop = YES;
        }
    }];
    [_dataSource clipSetPinned:anyUnpinned itemIDs:ids];
    [self reloadKeepingPositionRefreshingIDs:ids];
}

/// Re-reads the history after pin/unpin moved cards, without moving the strip:
/// the scroll offset stays and the selection stays at the same spot (the card
/// that now fills it, or the last one), so pinning a card far down the strip
/// does not jump back to the front. The cards of `ids` changed state (pin
/// badge, age), so they are refreshed even when they keep their slot.
- (void)reloadKeepingPositionRefreshingIDs:(NSArray<NSNumber *> *)ids
{
    [self rememberVisibleCards];   // before the snapshot renumbers the rows
    _keepPositionRefreshIDs = [NSSet setWithArray:ids];
    if (![self reorderSnapshot]) {
        [self takeSnapshot];
        // The search haystack is rebuilt off-main; its re-filter must not move the strip either.
        _haystackKeepsPosition = YES;
    }
    [self refilterKeepingPosition];
}

/// Item ids of the shown cards, by position.
- (NSArray<NSNumber *> *)visibleItemIDs
{
    const uint32_t *visible = _visible.bytes;
    NSMutableArray<NSNumber *> *ids = [NSMutableArray arrayWithCapacity:_visibleCount];
    for (NSUInteger i = 0; i < _visibleCount; i++)
        [ids addObject:_rowIDs[visible[i]]];
    return ids;
}

/// Re-applies the search/filter keeping the scroll offset and the selection spot.
/// When the same number of cards is shown (pin/unpin only reorders), the cards
/// stay where they are and only the slots now holding another item are
/// refreshed in place; otherwise the strip is reloaded at the same offset.
- (void)refilterKeepingPosition
{
    size_t lo, hi;
    BOOL hadSelection = clip_selection_range(&_sel, &lo, &hi) != 0;
    NSClipView *clip = _scroll.contentView;
    NSPoint origin = clip.bounds.origin;
    if (!_keepPositionOldIDs)
        [self rememberVisibleCards];
    [CATransaction begin];
    [CATransaction setDisableActions:YES];
    [NSAnimationContext runAnimationGroup:^(NSAnimationContext *context) {
        context.duration = 0;
        context.allowsImplicitAnimation = NO;
        self->_keepScrollOnFilter = YES;
        [self applyFilter];
        self->_keepScrollOnFilter = NO;
        [self->_collection layoutSubtreeIfNeeded];
        NSPoint to = origin;
        to.x = MAX(0, MIN(to.x, NSWidth(self->_collection.frame) - NSWidth(clip.bounds)));
        [clip scrollToPoint:to];
        [self->_scroll reflectScrolledClipView:clip];
        if (hadSelection)
            clip_selection_set(&self->_sel, lo);   // clamped to the last remaining card
        [self applySelectionScrolling:NO];
    }];
    [CATransaction commit];
    _keepPositionOldIDs = nil;
    _keepPositionOldRows = nil;
    _keepPositionRefreshIDs = nil;
}

/// Records the shown cards (ids and snapshot rows) for -refilterKeepingPosition.
- (void)rememberVisibleCards
{
    _keepPositionOldIDs = [self visibleItemIDs];
    _keepPositionOldRows = [NSData dataWithBytes:_visible.bytes length:_visibleCount * sizeof(uint32_t)];
}

- (void)togglePinFromMenu:(id)sender
{
    (void)sender;
    [self togglePinSelected];
}

- (void)deleteFromMenu:(id)sender
{
    (void)sender;
    [self deleteSelected];
}

/// Re-reads the history after its order changed (pin, unpin, reorder), keeps
/// the search/filter, and selects the given cards (the span from the first to
/// the last one shown).
- (void)reloadSelectingIDs:(NSArray<NSNumber *> *)ids
{
    [self takeSnapshot];
    [self applyFilter];
    const uint32_t *visible = _visible.bytes;
    NSSet<NSNumber *> *wanted = [NSSet setWithArray:ids];
    NSInteger first = -1, last = -1;
    for (NSUInteger i = 0; i < _visibleCount; i++) {
        if ([wanted containsObject:_rowIDs[visible[i]]]) {
            if (first < 0)
                first = (NSInteger)i;
            last = (NSInteger)i;
        }
    }
    if (first >= 0) {
        clip_selection_set(&_sel, (size_t)first);
        clip_selection_extend_to(&_sel, (size_t)last);
    }
    [self applySelectionScrolling:YES];
}

/// Right-click on a card outside the selection selects that card first.
- (NSMenu *)menuForRow:(uint32_t)row
{
    const uint32_t *visible = _visible.bytes;
    if (![[self selectedRows] containsIndex:row]) {
        for (NSUInteger i = 0; i < _visibleCount; i++) {
            if (visible[i] == row) {
                clip_selection_set(&_sel, i);
                [self applySelectionScrolling:NO];
                break;
            }
        }
    }
    __block BOOL anyUnpinned = NO;
    [[self selectedRows] enumerateIndexesUsingBlock:^(NSUInteger r, BOOL *stop) {
        if (![self isPinnedRow:r]) {
            anyUnpinned = YES;
            *stop = YES;
        }
    }];
    NSMenu *menu = [[NSMenu alloc] init];
    menu.autoenablesItems = NO;
    NSMenuItem *pin = [menu addItemWithTitle:NSLocalizedString(anyUnpinned ? @"clip.pin.pin" : @"clip.pin.unpin", nil)
                                      action:@selector(togglePinFromMenu:) keyEquivalent:@"p"];
    pin.target = self;
    NSIndexSet *rows = [self selectedRows];
    BOOL single = rows.count == 1;
    BOOL hasNote = single && [_dataSource clipNoteForItemID:_rowIDs[rows.firstIndex].unsignedLongLongValue] != nil;
    NSMenuItem *note = [menu addItemWithTitle:NSLocalizedString(hasNote ? @"clip.note.edit" : @"clip.note.add", nil)
                                       action:@selector(editNoteFromMenu:) keyEquivalent:@"n"];
    note.target = self;
    note.enabled = single;
    NSMenuItem *changeType = [menu addItemWithTitle:NSLocalizedString(@"clip.menu.changeType", nil)
                                             action:NULL keyEquivalent:@""];
    NSMenu *types = single ? [self changeTypeMenuForItemID:_rowIDs[rows.firstIndex].unsignedLongLongValue] : nil;
    changeType.submenu = types;
    changeType.enabled = types != nil;
    NSMenuItem *del = [menu addItemWithTitle:NSLocalizedString(@"clip.pin.delete", nil)
                                      action:@selector(deleteFromMenu:) keyEquivalent:@"\b"];
    del.target = self;
    del.enabled = anyUnpinned;
    return menu;
}

/// Starts dragging a pinned card; only drops inside the pinned group land.
/// Only while the whole list is shown: with a search or filter some pins are
/// hidden, so a drop position would not say where among them the card goes.
/// Returns NO (no drag; the card swallows the gesture, nothing is pasted) otherwise.
- (BOOL)beginPinDragOfItemID:(uint64_t)itemID fromView:(NSView *)view event:(NSEvent *)event
{
    if (_search.stringValue.length > 0 || _filterIndex != 0)
        return NO;
    NSPasteboardItem *pb = [[NSPasteboardItem alloc] init];
    [pb setString:[NSString stringWithFormat:@"%llu", (unsigned long long)itemID] forType:kPinDragType];
    NSDraggingItem *dragItem = [[NSDraggingItem alloc] initWithPasteboardWriter:pb];
    NSBitmapImageRep *rep = [view bitmapImageRepForCachingDisplayInRect:view.bounds];
    [view cacheDisplayInRect:view.bounds toBitmapImageRep:rep];
    NSImage *image = [[NSImage alloc] initWithSize:view.bounds.size];
    [image addRepresentation:rep];
    [dragItem setDraggingFrame:view.bounds contents:image];
    _draggingItemID = itemID;
    [view beginDraggingSessionWithItems:@[ dragItem ] event:event source:self];
    return YES;
}

- (NSDragOperation)draggingSession:(NSDraggingSession *)session
    sourceOperationMaskForDraggingContext:(NSDraggingContext)context
{
    (void)session;
    return context == NSDraggingContextWithinApplication ? NSDragOperationMove : NSDragOperationNone;
}

- (void)draggingSession:(NSDraggingSession *)session
           endedAtPoint:(NSPoint)screenPoint
              operation:(NSDragOperation)operation
{
    (void)session;
    (void)screenPoint;
    (void)operation;
    _draggingItemID = 0;
}

- (NSDragOperation)collectionView:(NSCollectionView *)collectionView
                     validateDrop:(id<NSDraggingInfo>)draggingInfo
                proposedIndexPath:(NSIndexPath **)proposedDropIndexPath
                    dropOperation:(NSCollectionViewDropOperation *)proposedDropOperation
{
    (void)collectionView;
    if (_draggingItemID == 0 || draggingInfo.draggingSource != self)
        return NSDragOperationNone;
    *proposedDropOperation = NSCollectionViewDropBefore;
    if ((NSUInteger)(*proposedDropIndexPath).item > [self visiblePinnedCount])
        return NSDragOperationNone;
    return NSDragOperationMove;
}

- (BOOL)collectionView:(NSCollectionView *)collectionView
            acceptDrop:(id<NSDraggingInfo>)draggingInfo
             indexPath:(NSIndexPath *)indexPath
         dropOperation:(NSCollectionViewDropOperation)dropOperation
{
    (void)collectionView;
    (void)dropOperation;
    uint64_t itemID = _draggingItemID;
    if (itemID == 0 || draggingInfo.draggingSource != self)
        return NO;
    NSUInteger index = (NSUInteger)indexPath.item;
    NSUInteger pinned = [self visiblePinnedCount];
    if (index > pinned)
        return NO;
    // Dropped before a pinned card, or after the last shown one (bottom of the group).
    uint64_t beforeID = index < pinned
        ? _rowIDs[((const uint32_t *)_visible.bytes)[index]].unsignedLongLongValue : 0;
    if (beforeID == itemID || ![_dataSource clipMovePinnedItemID:itemID beforeItemID:beforeID])
        return NO;
    // Reload after the drag session has finished with the collection view.
    dispatch_async(dispatch_get_main_queue(), ^{
        [self reloadSelectingIDs:@[ @(itemID) ]];
    });
    return YES;
}

#pragma mark - NSCollectionViewDelegate

- (NSSet<NSIndexPath *> *)collectionView:(NSCollectionView *)collectionView
    shouldSelectItemsAtIndexPaths:(NSSet<NSIndexPath *> *)indexPaths
{
    (void)collectionView;
    (void)indexPaths;
    return [NSSet set];
}

- (NSSet<NSIndexPath *> *)collectionView:(NSCollectionView *)collectionView
    shouldDeselectItemsAtIndexPaths:(NSSet<NSIndexPath *> *)indexPaths
{
    (void)collectionView;
    (void)indexPaths;
    return [NSSet set];
}

/// Typing re-filters after a short pause, so a burst of keys animates once
/// instead of once per key.
- (void)scheduleFilter
{
    _haystackKeepsPosition = NO;   // a new query starts from the first card
    [NSObject cancelPreviousPerformRequestsWithTarget:self selector:@selector(applyFilter) object:nil];
    [self performSelector:@selector(applyFilter) withObject:nil afterDelay:0.08];
}

- (void)selectFilter:(NSInteger)index
{
    _filterIndex = index;
    for (ClipFilterChip *chip in _chips)
        chip.chipSelected = chip.tag == index;
}

- (void)filterChanged:(ClipFilterChip *)sender
{
    [self selectFilter:sender.tag];
    [self applyFilter];
}

/// Typing goes to the search field whatever has focus: NSCollectionView
/// swallows printable keys in its own -keyDown:, so catch them here first.
- (void)sendEvent:(NSEvent *)event
{
    if (event.type == NSEventTypeKeyDown && [self handleEditingShortcut:event])
        return;
    if (event.type == NSEventTypeKeyDown && [self isEditingNote]) {
        NSEventModifierFlags flags = event.modifierFlags & NSEventModifierFlagDeviceIndependentFlagsMask &
                                     (NSEventModifierFlagCommand | NSEventModifierFlagShift |
                                      NSEventModifierFlagOption | NSEventModifierFlagControl);
        if (flags == NSEventModifierFlagCommand &&
            [event.charactersIgnoringModifiers.lowercaseString isEqualToString:@"p"]) {
            // Cmd+P keeps the typed note: save it, then pin / unpin the card,
            // with one reload of the strip (the pin's) and one haystack rebuild.
            uint64_t itemID = _noteItemID;
            NSString *text = _noteField.stringValue;
            [self finishNoteEditingSaving:NO];
            [_dataSource clipSetNote:text itemID:itemID];
            [self togglePinSelected];
            [self rebuildHaystackKeepingPosition];
            return;
        }
        // Other keys belong to the note field (Return / Esc reach its
        // delegate); no card keys and no redirect to the search field.
        [super sendEvent:event];
        return;
    }
    if (event.type == NSEventTypeKeyDown &&
        (event.modifierFlags & NSEventModifierFlagDeviceIndependentFlagsMask & ~(NSEventModifierFlagNumericPad | NSEventModifierFlagFunction)) ==
            NSEventModifierFlagCommand &&
        (event.keyCode == 123 || event.keyCode == 124)) {   // Cmd+← / Cmd+→
        [self stepFilter:event.keyCode == 123 ? -1 : 1];
        return;
    }
    if (event.type == NSEventTypeKeyDown && [self handleSelectionKey:event])
        return;
    if (event.type == NSEventTypeKeyDown && self.firstResponder != _search.currentEditor &&
        [self startSearchWithEvent:event])
        return;
    [super sendEvent:event];
}

- (void)controlTextDidChange:(NSNotification *)notification
{
    if (notification.object != _search)
        return;   // the note editor's field
    [_glow pulse];
    [self scheduleFilter];
}

/// Visible background with the search row shown (`expanded`) or hidden; the
/// bottom edge stays put, so it grows upward.
- (NSRect)backgroundFrameExpanded:(BOOL)expanded
{
    return NSMakeRect(0, 0, self.frame.size.width, expanded ? panel_height() : strip_height());
}

/// Reveals the search row: the background grows upward (a soft spring-like
/// ease-out) while the row fades in and the glow starts turning.
- (void)showSearchRow
{
    if (_searchShown)
        return;
    _searchShown = YES;
    _searchRow.hidden = NO;
    [_glow startAnimating];
    [NSAnimationContext runAnimationGroup:^(NSAnimationContext *context) {
        context.duration = 0.32;
        context.allowsImplicitAnimation = YES;
        context.timingFunction = [CAMediaTimingFunction functionWithControlPoints:0.2f :0.9f :0.25f :1.0f];
        [[self->_background animator] setFrame:[self backgroundFrameExpanded:YES]];
        [[self->_searchRow animator] setAlphaValue:1];
    } completionHandler:^{
        [self invalidateShadow];
    }];
}

/// Hides the search row again: fade out while the background shrinks back.
- (void)hideSearchRow
{
    if (!_searchShown)
        return;
    _searchShown = NO;
    [NSAnimationContext runAnimationGroup:^(NSAnimationContext *context) {
        context.duration = 0.22;
        context.allowsImplicitAnimation = YES;
        context.timingFunction = [CAMediaTimingFunction functionWithControlPoints:0.4f :0.0f :0.2f :1.0f];
        [[self->_background animator] setFrame:[self backgroundFrameExpanded:NO]];
        [[self->_searchRow animator] setAlphaValue:0];
    } completionHandler:^{
        if (!self->_searchShown) {
            self->_searchRow.hidden = YES;
            [self->_glow stopAnimating];
        }
        [self invalidateShadow];
    }];
}

/// Cmd+← / Cmd+→: previous / next kind filter (wraps), revealing the row.
- (void)stepFilter:(NSInteger)delta
{
    NSInteger count = (NSInteger)_chips.count;
    [self showSearchRow];
    [self selectFilter:(_filterIndex + delta + count) % count];
    [self applyFilter];
}

/// Esc: clears and hides the search first, closes when it is already hidden.
- (void)handleEscape
{
    if (_searchShown || _search.stringValue.length > 0 || _filterIndex != 0) {
        _search.stringValue = @"";
        [self selectFilter:0];
        [self applyFilter];
        [self makeFirstResponder:_collection];
        [self hideSearchRow];
        return;
    }
    [self dismiss];
}

/// Moves the card cursor by `delta`; with `extend` (Shift) the anchor stays
/// and the selection grows/shrinks, otherwise it collapses to one card.
- (void)moveSelectionBy:(NSInteger)delta extend:(BOOL)extend
{
    clip_selection_move(&_sel, (long)delta, extend ? 1 : 0);
    [self applySelectionScrolling:YES];
}

/// Card keys, whatever has focus unless noted:
/// - Left/Right, optionally with Shift: move / extend the card selection;
/// - bare Cmd+C: copy the selected cards (the field's own Cmd+C with
///   selected text is handled earlier by -handleEditingShortcut:);
/// - Cmd+P: pin / unpin the selected cards;
/// - Cmd+N: add / edit the note of the selected card;
/// - Cmd+Delete: delete the selected cards; plain Delete / Forward Delete
///   only when the search field is not being edited (there it edits text).
- (BOOL)handleSelectionKey:(NSEvent *)event
{
    NSEventModifierFlags flags = event.modifierFlags & NSEventModifierFlagDeviceIndependentFlagsMask &
                                 (NSEventModifierFlagCommand | NSEventModifierFlagShift |
                                  NSEventModifierFlagOption | NSEventModifierFlagControl);
    if ((event.keyCode == 123 || event.keyCode == 124) &&
        (flags == 0 || flags == NSEventModifierFlagShift)) {
        [self moveSelectionBy:event.keyCode == 123 ? -1 : 1 extend:flags == NSEventModifierFlagShift];
        return YES;
    }
    if (flags == NSEventModifierFlagCommand &&
        [event.charactersIgnoringModifiers.lowercaseString isEqualToString:@"c"]) {
        [self copySelected];
        return YES;
    }
    if (flags == NSEventModifierFlagCommand &&
        [event.charactersIgnoringModifiers.lowercaseString isEqualToString:@"p"]) {
        [self togglePinSelected];
        return YES;
    }
    if (flags == NSEventModifierFlagCommand &&
        [event.charactersIgnoringModifiers.lowercaseString isEqualToString:@"n"]) {
        [self editNoteOfSelected];
        return YES;
    }
    BOOL deleteKey = event.keyCode == 51 || event.keyCode == 117;   // Delete, Forward Delete
    BOOL editing = _search.currentEditor != nil && self.firstResponder == _search.currentEditor;
    if (deleteKey && (flags == NSEventModifierFlagCommand || (flags == 0 && !editing))) {
        [self deleteSelected];
        return YES;
    }
    return NO;
}

- (BOOL)control:(NSControl *)control textView:(NSTextView *)textView doCommandBySelector:(SEL)command
{
    (void)textView;
    if (control != _search) {
        // The note editor's field: Return saves, Esc cancels; other keys edit text.
        if (_noteField && control == _noteField &&
            (command == @selector(insertNewline:) || command == @selector(cancelOperation:))) {
            [self finishNoteEditingSaving:command == @selector(insertNewline:)];
            return YES;
        }
        return NO;
    }
    if (command == @selector(moveLeft:) || command == @selector(moveLeftAndModifySelection:)) {
        [self moveSelectionBy:-1 extend:command == @selector(moveLeftAndModifySelection:)];
        return YES;
    }
    if (command == @selector(moveRight:) || command == @selector(moveRightAndModifySelection:)) {
        [self moveSelectionBy:1 extend:command == @selector(moveRightAndModifySelection:)];
        return YES;
    }
    if (command == @selector(insertNewline:)) {
        [self pickSelected];
        return YES;
    }
    if (command == @selector(cancelOperation:)) {
        [self handleEscape];
        return YES;
    }
    return NO;
}

/// Standard text editing shortcuts in the search or note field. The app has
/// no Edit menu (menu bar agent), so AppKit never routes Cmd+A/C/X/V/Z to the
/// field editor; send the actions ourselves while a field is being edited.
- (BOOL)handleEditingShortcut:(NSEvent *)event
{
    NSText *editor = [self isEditingNote] ? _noteField.currentEditor : _search.currentEditor;
    if (!editor || self.firstResponder != editor)
        return NO;
    NSEventModifierFlags flags = event.modifierFlags & NSEventModifierFlagDeviceIndependentFlagsMask &
                                 (NSEventModifierFlagCommand | NSEventModifierFlagShift |
                                  NSEventModifierFlagOption | NSEventModifierFlagControl);
    BOOL shift = flags == (NSEventModifierFlagCommand | NSEventModifierFlagShift);
    if (flags != NSEventModifierFlagCommand && !shift)
        return NO;
    NSString *key = event.charactersIgnoringModifiers.lowercaseString;
    SEL action = NULL;
    if (!shift && [key isEqualToString:@"a"])
        action = @selector(selectAll:);
    else if (!shift && [key isEqualToString:@"c"] && [(NSTextView *)editor selectedRange].length > 0)
        action = @selector(copy:);   // otherwise Cmd+C copies the selected cards
    else if (!shift && [key isEqualToString:@"x"])
        action = @selector(cut:);
    else if (!shift && [key isEqualToString:@"v"])
        action = @selector(paste:);
    else if ([key isEqualToString:@"z"])
        action = shift ? @selector(redo:) : @selector(undo:);
    if (!action)
        return NO;
    if (action == @selector(undo:) || action == @selector(redo:)) {
        NSUndoManager *undo = editor.undoManager;
        if (action == @selector(undo:) && undo.canUndo)
            [undo undo];
        else if (action == @selector(redo:) && undo.canRedo)
            [undo redo];
    } else {
        [NSApp sendAction:action to:editor from:self];
    }
    return YES;
}

/// Printable text typed while the cards have focus starts a search.
- (BOOL)startSearchWithEvent:(NSEvent *)event
{
    if (event.modifierFlags & (NSEventModifierFlagCommand | NSEventModifierFlagControl))
        return NO;
    NSString *characters = event.characters;
    if (characters.length == 0)
        return NO;
    unichar c = [characters characterAtIndex:0];
    // Control characters and the function-key range (arrows, F-keys, ...).
    if (c < 0x20 || c == 0x7F || (c >= 0xF700 && c <= 0xF8FF))
        return NO;
    [self showSearchRow];
    [self makeFirstResponder:_search];
    NSText *editor = _search.currentEditor;
    [editor insertText:characters];
    return YES;
}

- (void)startAgeTimer
{
    if (_ageTimer)
        return;
    _ageTimer = [NSTimer scheduledTimerWithTimeInterval:kAgeRefreshInterval target:self
                                               selector:@selector(refreshAges:) userInfo:nil repeats:YES];
    _ageTimer.tolerance = kAgeRefreshInterval * 0.1;
}

- (void)stopAgeTimer
{
    [_ageTimer invalidate];
    _ageTimer = nil;
}

/// Cards keep their own created_unix and recompute the relative-age string;
/// only visible cards are touched.
- (void)refreshAges:(NSTimer *)timer
{
    (void)timer;
    for (NSCollectionViewItem *item in _collection.visibleItems) {
        if ([item isKindOfClass:ClipCardItem.class])
            [((ClipCardItem *)item).cardView refreshAge];
    }
}

- (void)pickSelected
{
    NSArray<NSNumber *> *ids = [self selectedItemIDs];
    if (ids.count > 0)
        _onPick(ids, YES);
}

- (void)keyDown:(NSEvent *)event
{
    switch (event.keyCode) {
    case 53:          // Esc
        [self handleEscape];
        return;
    case 36:          // Return
    case 76:          // Enter (keypad)
        [self pickSelected];
        return;
    default:
        if (![self startSearchWithEvent:event])
            [super keyDown:event];
    }
}

/// NSCollectionView's key view loop turns Return into this action message
/// before it ever reaches -keyDown:, so Return must be handled here too.
- (void)insertNewline:(id)sender
{
    (void)sender;
    [self pickSelected];
}

- (void)cancelOperation:(id)sender
{
    (void)sender;
    [self handleEscape];
}

- (void)windowDidResignKey:(NSNotification *)notification
{
    (void)notification;
    // Close when focus leaves the app (click in another app). Another window
    // of ours taking focus (e.g. a Snap selection overlay capturing the picker)
    // keeps it on screen; checked on the next turn, once the new key window is set.
    dispatch_async(dispatch_get_main_queue(), ^{
        if (!self.isKeyWindow && NSApp.keyWindow == nil)
            [self dismiss];
    });
}

- (nullable NSImage *)iconForBundleID:(NSString *)bundleID
{
    if (bundleID.length == 0)
        return nil;
    if ([bundleID isEqualToString:ClipPasteboardWatcher.otherDeviceSourceID])
        return [NSImage imageWithSystemSymbolName:@"iphone" accessibilityDescription:nil];
    NSImage *icon = [_icons objectForKey:bundleID];
    if (!icon) {
        NSURL *url = [NSWorkspace.sharedWorkspace URLForApplicationWithBundleIdentifier:bundleID];
        if (!url)
            return nil;
        icon = [NSWorkspace.sharedWorkspace iconForFile:url.path];
        [_icons setObject:icon forKey:bundleID];
    }
    return icon;
}

/// Resolves the app's display name for the origin line (brief section 1),
/// e.g. "Finder", "Visual Studio Code". Touches disk (LaunchServices lookup
/// + a filesystem stat for the display name), so callers must invoke this
/// off-main; ClipCardView does so alongside its other async work.
/// NSCache is thread-safe for concurrent get/set, so this is safe to call
/// from the background queue ClipCardView resolves the origin line on.
- (nullable NSString *)appNameForBundleID:(NSString *)bundleID
{
    if (bundleID.length == 0)
        return nil;
    NSString *name = [_appNames objectForKey:bundleID];
    if (name)
        return name;
    NSString *display = resolve_app_name(bundleID);
    if (display.length > 0)
        [_appNames setObject:display forKey:bundleID];
    return display;
}

#pragma mark - NSCollectionViewDataSource

- (NSInteger)collectionView:(NSCollectionView *)collectionView numberOfItemsInSection:(NSInteger)section
{
    (void)collectionView;
    (void)section;
    return _hidden ? 0 : (NSInteger)_visibleCount;
}

- (NSCollectionViewItem *)collectionView:(NSCollectionView *)collectionView
     itemForRepresentedObjectAtIndexPath:(NSIndexPath *)indexPath
{
    ClipCardItem *card = [collectionView makeItemWithIdentifier:kCardID forIndexPath:indexPath];
    uint32_t row = ((const uint32_t *)_visible.bytes)[indexPath.item];
    uint64_t itemID = _rowIDs[row].unsignedLongLongValue;
    ClipItem item = { 0 };
    // The item may have been removed (expiry/clear) since the snapshot was
    // taken; render an empty placeholder card rather than stale data.
    BOOL found = [_dataSource clipItemWithID:itemID item:&item];
    // Resolved off-main by ClipCardView, alongside the thumbnail/icon work:
    // clipOriginalPathForItem: reads the ".path" sidecar from disk.
    __weak id<ClipPickerDataSource> weakDataSource = _dataSource;
    NSString * (^originalPathBlock)(void) = nil;
    if (found) {
        ClipItem itemCopy = item;
        originalPathBlock = ^NSString * {
            id<ClipPickerDataSource> dataSource = weakDataSource;
            return dataSource ? [dataSource clipOriginalPathForItem:&itemCopy] : nil;
        };
    }
    // Also resolved off-main by ClipCardView, alongside the above: see
    // -appNameForBundleID:.
    __weak ClipPickerPanel *weakSelfForName = self;
    NSString * (^appNameBlock)(void) = nil;
    if (found) {
        NSString *bundleID = @(item.source_app);
        appNameBlock = ^NSString * {
            ClipPickerPanel *strongSelf = weakSelfForName;
            return strongSelf ? [strongSelf appNameForBundleID:bundleID] : nil;
        };
    }
    // Also resolved off-main by ClipCardView; cached for the whole launch.
    NSArray<NSColor *> * (^appGradientBlock)(void) = nil;
    if (found) {
        NSString *bundleID = @(item.source_app);
        appGradientBlock = ^NSArray<NSColor *> * {
            return [ClipAppColor headerGradientForBundleID:bundleID];
        };
    }
    BOOL isPassword = found && item.kind == CLIP_KIND_PASSWORD;
    [card.cardView configureWithItem:item
                            blobPath:found && !isPassword ? [_dataSource clipBlobPathForItem:&item] : nil
                             appIcon:found ? [self iconForBundleID:@(item.source_app)] : nil
                        appNameBlock:appNameBlock
                    appGradientBlock:appGradientBlock
                       fileIconCache:_fileIcons
                   originalPathBlock:originalPathBlock
                                note:found ? [_dataSource clipNoteForItemID:itemID] : nil];
    __weak ClipPickerPanel *weakSelf = self;
    card.cardView.onClick = ^{
        ClipPickerPanel *strongSelf = weakSelf;
        if (strongSelf)
            strongSelf->_onPick(@[ @(itemID) ], YES);
    };
    // Shift+click: extend the selection from the anchor to this card, found
    // by its row (its index may have moved since the item was configured).
    card.cardView.onShiftClick = ^{
        ClipPickerPanel *strongSelf = weakSelf;
        if (!strongSelf)
            return;
        const uint32_t *visible = strongSelf->_visible.bytes;
        for (NSUInteger i = 0; i < strongSelf->_visibleCount; i++) {
            if (visible[i] == row) {
                clip_selection_extend_to(&strongSelf->_sel, i);
                [strongSelf applySelectionScrolling:NO];
                return;
            }
        }
    };
    ClipCardView *cardView = card.cardView;
    __weak ClipCardView *weakCard = cardView;
    cardView.onDragStart = ^BOOL(NSEvent *mouseDown) {
        ClipPickerPanel *strongSelf = weakSelf;
        ClipCardView *strongCard = weakCard;
        return strongSelf && strongCard &&
               [strongSelf beginPinDragOfItemID:itemID fromView:strongCard event:mouseDown];
    };
    cardView.onMenu = ^NSMenu * {
        ClipPickerPanel *strongSelf = weakSelf;
        return strongSelf ? [strongSelf menuForRow:row] : nil;
    };
    cardView.onKindMenu = found && [self isConvertibleKind:item.kind] ? ^NSMenu * {
        ClipPickerPanel *strongSelf = weakSelf;
        return strongSelf ? [strongSelf changeTypeMenuForItemID:itemID] : nil;
    } : nil;
    cardView.onRevealToggle = isPassword ? ^(BOOL show) {
        ClipPickerPanel *strongSelf = weakSelf;
        ClipCardView *strongCard = weakCard;
        if (!strongSelf || !strongCard)
            return;
        if (show)
            [strongSelf->_revealedIDs addObject:@(itemID)];
        else
            [strongSelf->_revealedIDs removeObject:@(itemID)];
        [strongSelf applyPasswordStateToCard:strongCard itemID:itemID];
    } : nil;
    if (isPassword)
        [self applyPasswordStateToCard:cardView itemID:itemID];
    return card;
}

#pragma mark - Password reveal

/// Shows the plaintext when the card's eye is on or ⌥ is held, else the mask;
/// "unavailable" when the payload does not decrypt (key missing).
- (void)applyPasswordStateToCard:(ClipCardView *)card itemID:(uint64_t)itemID
{
    ClipItem item;
    if (![_dataSource clipItemWithID:itemID item:&item] || item.kind != CLIP_KIND_PASSWORD)
        return;
    BOOL show = _optionHeld || [_revealedIDs containsObject:@(itemID)];
    NSNumber *readable = _passwordReadable[@(itemID)];
    if (!show && readable) {
        // Masked and already known: no decrypt (keeps scrolling and ⌥ cheap).
        [card setPasswordText:nil unavailable:!readable.boolValue];
        return;
    }
    // Decrypted once per item per open to learn "unavailable", then only
    // while shown; the plaintext is not kept for a masked card.
    NSString *path = [_dataSource clipBlobPathForItem:&item];
    NSData *cipher = path ? [NSData dataWithContentsOfFile:path] : nil;
    NSData *plain = cipher ? [_dataSource clipDecryptPassword:cipher] : nil;
    NSString *text = plain ? [[NSString alloc] initWithData:plain encoding:NSUTF8StringEncoding] : nil;
    _passwordReadable[@(itemID)] = @(text != nil);
    [card setPasswordText:show ? text : nil unavailable:text == nil];
}

/// Re-applies the reveal state to every Password card on screen.
- (void)refreshVisiblePasswordCards
{
    for (NSIndexPath *path in _collection.indexPathsForVisibleItems) {
        ClipCardItem *card = (ClipCardItem *)[_collection itemAtIndexPath:path];
        NSUInteger shown = (NSUInteger)path.item;
        if (![card isKindOfClass:ClipCardItem.class] || shown >= _visibleCount)
            continue;
        uint32_t row = ((const uint32_t *)_visible.bytes)[shown];
        if (((const ClipKind *)_kinds.bytes)[row] == CLIP_KIND_PASSWORD)
            [self applyPasswordStateToCard:card.cardView itemID:_rowIDs[row].unsignedLongLongValue];
    }
}

/// Holding ⌥ reveals every shown Password card; releasing it (or closing)
/// masks them again, except the ones whose eye toggle is on.
- (void)startOptionReveal
{
    _revealedIDs = [NSMutableSet set];
    _passwordReadable = [NSMutableDictionary dictionary];
    _optionHeld = NO;
    if (_flagsMonitor)
        return;
    __weak ClipPickerPanel *weakSelf = self;
    _flagsMonitor = [NSEvent addLocalMonitorForEventsMatchingMask:NSEventMaskFlagsChanged handler:^NSEvent *(NSEvent *event) {
        ClipPickerPanel *strongSelf = weakSelf;
        if (strongSelf && event.window == strongSelf) {
            BOOL held = (event.modifierFlags & NSEventModifierFlagDeviceIndependentFlagsMask) == NSEventModifierFlagOption;
            if (held != strongSelf->_optionHeld) {
                strongSelf->_optionHeld = held;
                [strongSelf refreshVisiblePasswordCards];
            }
        }
        return event;
    }];
}

- (void)stopOptionReveal
{
    if (_flagsMonitor)
        [NSEvent removeMonitor:_flagsMonitor];
    _flagsMonitor = nil;
    _optionHeld = NO;
    [_revealedIDs removeAllObjects];
    [_passwordReadable removeAllObjects];
}

- (void)resignKeyWindow
{
    [super resignKeyWindow];
    if (_optionHeld) {
        _optionHeld = NO;
        [self refreshVisiblePasswordCards];
    }
}

#pragma mark - Change Type

- (BOOL)isConvertibleKind:(ClipKind)kind
{
    return kind == CLIP_KIND_TEXT || kind == CLIP_KIND_LINK || kind == CLIP_KIND_PASSWORD;
}

/// Text / Link / Password, the current kind checked and the ones the payload
/// cannot become (clip_kind_can_convert) disabled.
- (nullable NSMenu *)changeTypeMenuForItemID:(uint64_t)itemID
{
    ClipItem item;
    if (![_dataSource clipItemWithID:itemID item:&item] || ![self isConvertibleKind:item.kind])
        return nil;
    static const ClipKind targets[] = { CLIP_KIND_TEXT, CLIP_KIND_LINK, CLIP_KIND_PASSWORD };
    static NSString *const titles[] = { @"clip.card.text", @"clip.card.link", @"clip.card.password" };
    NSIndexSet *allowed = [_dataSource clipConvertTargetsForItemID:itemID];   // one decrypt per menu
    NSMenu *menu = [[NSMenu alloc] init];
    menu.autoenablesItems = NO;
    for (NSUInteger i = 0; i < sizeof(targets) / sizeof(targets[0]); i++) {
        NSMenuItem *entry = [menu addItemWithTitle:NSLocalizedString(titles[i], nil)
                                            action:@selector(changeTypeFromMenu:) keyEquivalent:@""];
        entry.target = self;
        entry.tag = targets[i];
        entry.representedObject = @(itemID);
        entry.state = item.kind == targets[i] ? NSControlStateValueOn : NSControlStateValueOff;
        entry.enabled = [allowed containsIndex:(NSUInteger)targets[i]];
    }
    return menu;
}

- (void)changeTypeFromMenu:(NSMenuItem *)sender
{
    uint64_t itemID = [sender.representedObject unsignedLongLongValue];
    ClipKind kind = (ClipKind)sender.tag;
    if (![_dataSource clipConvertItemID:itemID toKind:kind])
        return;
    NSUInteger row = [_rowIDs indexOfObject:@(itemID)];
    if (row != NSNotFound)
        ((ClipKind *)_kinds.mutableBytes)[row] = kind;
    [_revealedIDs removeObject:@(itemID)];
    [_passwordReadable removeObjectForKey:@(itemID)];
    // Same refresh as a note edit: the content to search changed, the place did not.
    [self reloadAfterNoteChangeOfItemID:itemID];
}

@end
