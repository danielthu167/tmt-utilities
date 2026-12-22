// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import <AppKit/AppKit.h>

#include "clip_types.h"

NS_ASSUME_NONNULL_BEGIN

@protocol ClipPickerDataSource <NSObject>
- (NSUInteger)clipItemCount;
/// index 0 is the newest item. Used only to snapshot the ids of the rows
/// shown when the panel opens (see -presentOnScreen:); rendering afterwards
/// looks items up by id, since the history can change while the panel is
/// open.
- (ClipItem)clipItemAtIndex:(NSUInteger)index;
/// Resolves an item captured in the snapshot by id. Returns NO if the item
/// no longer exists (removed by expiry/clear/size cap while the panel was
/// open), in which case the caller renders a placeholder for that row.
- (BOOL)clipItemWithID:(uint64_t)itemID item:(ClipItem *)outItem;
- (nullable NSString *)clipBlobPathForItem:(const ClipItem *)item;
/// The original file path of a Finder-copied image (the "<id>.path" sidecar's
/// first line), or nil when the item has none. Touches disk: callers must
/// read this off-main (see ClipCardView, which reads it alongside the
/// thumbnail/icon work).
- (nullable NSString *)clipOriginalPathForItem:(const ClipItem *)item;
/// Pins (first id ends on top) or unpins the items and saves.
- (void)clipSetPinned:(BOOL)pinned itemIDs:(NSArray<NSNumber *> *)itemIDs;
/// Moves a pinned item right above pinned `beforeID` (0 = bottom of the
/// pinned group). NO when the move was refused.
- (BOOL)clipMovePinnedItemID:(uint64_t)itemID beforeItemID:(uint64_t)beforeID;
/// The item's note, or nil when it has none (in-memory, main thread).
- (nullable NSString *)clipNoteForItemID:(uint64_t)itemID;
/// Sets the item's note (trimmed, one line, capped); an empty one removes it.
- (void)clipSetNote:(NSString *)note itemID:(uint64_t)itemID;
/// Decrypts a Password blob's bytes; nil when the key is missing or the data
/// is not valid. Thread-safe (the search haystack calls it off-main).
- (nullable NSData *)clipDecryptPassword:(NSData *)cipher;
/// The kinds "Change Type" may turn the item into (clip_kind_can_convert on
/// its payload, read and decrypted once). Main thread.
- (NSIndexSet *)clipConvertTargetsForItemID:(uint64_t)itemID;
/// Converts the item (same id, pin and note) and saves. NO when refused.
- (BOOL)clipConvertItemID:(uint64_t)itemID toKind:(ClipKind)kind;
@end

/// Borderless, non-activating panel at the bottom of a screen with a search
/// row (field + kind filter) above a horizontal strip of cards. It becomes key
/// without activating the app, so the app the user was in stays frontmost.
/// Typing filters, ← → move (Shift extends), Return pastes and Cmd+C copies the
/// selected cards (onPick, in on-screen order), Delete removes the unpinned ones
/// (onDelete), Cmd+P or the context menu pins/unpins, Cmd+N or the context menu
/// edits a card's note, the context menu or the kind badge changes a card's
/// type, pinned cards drag to reorder, Esc clears the search then closes;
/// clicking elsewhere closes. Password cards stay masked unless their eye
/// button is on or ⌥ is held.
@interface ClipPickerPanel : NSPanel <NSCollectionViewDataSource, NSCollectionViewDelegate, NSWindowDelegate, NSTextFieldDelegate,
                                      NSDraggingSource>

- (instancetype)initWithDataSource:(id<ClipPickerDataSource>)dataSource
                            onPick:(void (^)(NSArray<NSNumber *> *itemIDs, BOOL paste))onPick
                          onDelete:(void (^)(NSArray<NSNumber *> *itemIDs))onDelete;
- (void)presentOnScreen:(NSScreen *)screen;
- (void)dismiss;

@end

NS_ASSUME_NONNULL_END
