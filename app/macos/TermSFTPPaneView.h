// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import <Cocoa/Cocoa.h>

#import "TermSFTPModel.h"

NS_ASSUME_NONNULL_BEGIN

typedef NS_ENUM(NSInteger, TermSFTPPaneSide) { TermSFTPPaneLocal, TermSFTPPaneRemote };

/// Remote rows being dragged: property list {tab, token}.
extern NSPasteboardType const TermSFTPRemoteDragType;   // "com.tmt.utilities.term.sftp-item"
/// Local rows being dragged: property list {tab}, so another tab's remote pane can refuse them.
extern NSPasteboardType const TermSFTPLocalDragType;    // "com.tmt.utilities.term.sftp-local"

/// One side of the SFTP tab: title; Up / Home / Refresh; editable path (Return navigates); table
/// with Name (icon + name), Size, Date Modified. Shows what its owner lists. Main queue.
@interface TermSFTPPaneView : NSView
- (instancetype)initWithSide:(TermSFTPPaneSide)side tabIdentifier:(NSString *)tabID;
- (instancetype)initWithFrame:(NSRect)frame NS_UNAVAILABLE;
- (instancetype)initWithCoder:(NSCoder *)coder NS_UNAVAILABLE;
@property (nonatomic, copy) NSString *title;
@property (nonatomic) BOOL showHidden;                       // re-filters the shown listing
@property (nonatomic, getter=isEnabled) BOOL enabled;        // remote pane off while disconnected
@property (readonly, copy, nullable) NSString *path;        // folder shown
@property (readonly) NSArray<TermSFTPEntry *> *allEntries;   // unfiltered (conflict checks)
/// YES while allEntries is the listing of path; NO while loading or after an error (no conflict
/// check possible: the remote pane refuses drops).
@property (readonly, getter=isListed) BOOL listed;
@property (readonly) NSArray<TermSFTPEntry *> *selectedEntries;   // supported, not Other
@property (readonly) NSTableView *tableView;
@property (copy, nullable) void (^onNavigate)(NSString *path);    // typed text as is, Up, double-clicked folder
@property (copy, nullable) void (^onHome)(void);
@property (copy, nullable) void (^onOpenLink)(TermSFTPEntry *entry);   // double-clicked link
@property (copy, nullable) void (^onSelectionChanged)(void);

// Drag and drop. Drops always target the pane's current folder (whole-table highlight).
@property (copy, nullable) void (^onDropFileURLs)(NSArray<NSURL *> *urls);      // remote pane: upload
@property (copy, nullable) BOOL (^acceptsRemoteDrag)(NSString *token);           // local pane
@property (copy, nullable) void (^onDropRemoteDrag)(NSString *token);            // local pane: download
@property (copy, nullable) void (^onPromise)(TermSFTPEntry *entry, NSString *folder, NSURL *destination,
                                             void (^done)(NSError *_Nullable error));   // remote -> Finder
@property (readonly, copy, nullable) NSString *dragToken;                        // remote pane: current drag
@property (readonly, nullable) NSArray<TermSFTPEntry *> *draggedEntries;
@property (readonly, copy, nullable) NSString *dragFolder;

- (void)showLoadingPath:(NSString *)path;
- (void)showEntries:(NSArray<TermSFTPEntry *> *)entries path:(NSString *)path;
- (void)showError:(NSString *)message path:(NSString *)path;
@end

NS_ASSUME_NONNULL_END
