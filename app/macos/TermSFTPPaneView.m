// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import "TermSFTPPaneView.h"

#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>

#import "TMTTheme.h"

NSPasteboardType const TermSFTPRemoteDragType = @"com.tmt.utilities.term.sftp-item";
NSPasteboardType const TermSFTPLocalDragType = @"com.tmt.utilities.term.sftp-local";

static NSUserInterfaceItemIdentifier const kNameColumn = @"name";
static NSUserInterfaceItemIdentifier const kSizeColumn = @"size";
static NSUserInterfaceItemIdentifier const kDateColumn = @"modified";
static NSString *const kDragTab = @"tab";
static NSString *const kDragToken = @"token";

/// A remote row dragged out: a file promise for Finder, plus the tab/token pair the local pane of
/// the same tab accepts.
@interface TermSFTPPromiseProvider : NSFilePromiseProvider
@property (nonatomic) TermSFTPEntry *entry;
@property (nonatomic, copy) NSString *folder, *tabID, *token;
@end

@implementation TermSFTPPromiseProvider

- (NSArray<NSPasteboardType> *)writableTypesForPasteboard:(NSPasteboard *)pasteboard
{
    return [[super writableTypesForPasteboard:pasteboard] arrayByAddingObject:TermSFTPRemoteDragType];
}

- (id)pasteboardPropertyListForType:(NSPasteboardType)type
{
    if ([type isEqualToString:TermSFTPRemoteDragType])
        return @{ kDragTab: self.tabID ?: @"", kDragToken: self.token ?: @"" };
    return [super pasteboardPropertyListForType:type];
}

@end

@interface TermSFTPPaneView () <NSTableViewDataSource, NSTableViewDelegate, NSFilePromiseProviderDelegate>
@end

@implementation TermSFTPPaneView {
    TermSFTPPaneSide _side;
    NSString *_tabID;
    NSTextField *_titleLabel, *_status;
    NSTextField *_pathField;
    NSButton *_up, *_home, *_refresh;
    NSTableView *_table;
    NSArray<TermSFTPEntry *> *_all, *_rows;
    NSByteCountFormatter *_sizeFormatter;
    NSDateFormatter *_dateFormatter;
    NSMutableDictionary<NSString *, NSImage *> *_iconCache;   // remote icons by extension
    NSString *_pendingToken;                                  // token of the drag being built
}

- (instancetype)initWithSide:(TermSFTPPaneSide)side tabIdentifier:(NSString *)tabID
{
    if ((self = [super initWithFrame:NSMakeRect(0, 0, 400, 300)])) {
        _side = side;
        _tabID = [tabID copy];
        _all = @[];
        _rows = @[];
        _enabled = YES;
        _iconCache = [NSMutableDictionary dictionary];
        _sizeFormatter = [[NSByteCountFormatter alloc] init];
        _sizeFormatter.countStyle = NSByteCountFormatterCountStyleFile;
        _dateFormatter = [[NSDateFormatter alloc] init];
        _dateFormatter.dateStyle = NSDateFormatterShortStyle;
        _dateFormatter.timeStyle = NSDateFormatterShortStyle;
        [self buildView];
    }
    return self;
}

static NSButton *tool_button(NSString *symbol, NSString *tip, id target, SEL action)
{
    NSImage *img = [NSImage imageWithSystemSymbolName:symbol accessibilityDescription:tip];
    NSButton *b = [NSButton buttonWithImage:img target:target action:action];
    b.bezelStyle = NSBezelStyleTexturedRounded;
    b.toolTip = tip;
    return b;
}

- (NSTableColumn *)columnWithID:(NSString *)identifier title:(NSString *)title width:(CGFloat)width
{
    NSTableColumn *c = [[NSTableColumn alloc] initWithIdentifier:identifier];
    c.title = title;
    c.width = width;
    c.minWidth = 40;
    return c;
}

- (void)buildView
{
    _titleLabel = TMTThemeLabel(@"", 13, NSFontWeightSemibold, TMTTheme.textPrimary);
    _up = tool_button(@"arrow.up", NSLocalizedString(@"term.sftp.up", nil), self, @selector(goUp:));
    _home = tool_button(@"house", NSLocalizedString(@"term.sftp.home", nil), self, @selector(goHome:));
    _refresh = tool_button(@"arrow.clockwise", NSLocalizedString(@"term.sftp.refresh", nil), self, @selector(refresh:));
    _pathField = [NSTextField textFieldWithString:@""];
    _pathField.placeholderString = NSLocalizedString(@"term.sftp.path", nil);
    _pathField.target = self;
    _pathField.action = @selector(pathEntered:);
    _pathField.lineBreakMode = NSLineBreakByTruncatingHead;
    _pathField.usesSingleLineMode = YES;
    [_pathField setContentHuggingPriority:NSLayoutPriorityDefaultLow forOrientation:NSLayoutConstraintOrientationHorizontal];
    [_pathField setContentCompressionResistancePriority:NSLayoutPriorityDefaultLow
                                         forOrientation:NSLayoutConstraintOrientationHorizontal];
    NSStackView *bar = [NSStackView stackViewWithViews:@[ _up, _home, _refresh, _pathField ]];
    bar.orientation = NSUserInterfaceLayoutOrientationHorizontal;
    bar.spacing = 6;

    _status = TMTThemeLabel(@"", 11, NSFontWeightRegular, TMTTheme.textSecondary);
    _status.hidden = YES;

    _table = [[NSTableView alloc] init];
    [_table addTableColumn:[self columnWithID:kNameColumn title:NSLocalizedString(@"term.sftp.name", nil) width:220]];
    [_table addTableColumn:[self columnWithID:kSizeColumn title:NSLocalizedString(@"term.sftp.size", nil) width:80]];
    [_table addTableColumn:[self columnWithID:kDateColumn title:NSLocalizedString(@"term.sftp.modified", nil) width:130]];
    _table.style = NSTableViewStylePlain;
    _table.backgroundColor = NSColor.clearColor;
    _table.allowsMultipleSelection = YES;
    _table.columnAutoresizingStyle = NSTableViewFirstColumnOnlyAutoresizingStyle;
    _table.rowHeight = 20;
    _table.dataSource = self;
    _table.delegate = self;
    _table.target = self;
    _table.doubleAction = @selector(doubleClicked:);
    if (_side == TermSFTPPaneRemote) {
        [_table registerForDraggedTypes:@[ NSPasteboardTypeFileURL ]];
        [_table setDraggingSourceOperationMask:NSDragOperationCopy forLocal:YES];
        [_table setDraggingSourceOperationMask:NSDragOperationCopy forLocal:NO];
    } else {
        [_table registerForDraggedTypes:@[ TermSFTPRemoteDragType ]];
        [_table setDraggingSourceOperationMask:NSDragOperationCopy forLocal:YES];
        [_table setDraggingSourceOperationMask:NSDragOperationNone forLocal:NO];   // no copies into Finder
    }
    NSScrollView *scroll = [[NSScrollView alloc] init];
    scroll.documentView = _table;
    scroll.hasVerticalScroller = YES;
    scroll.borderType = NSNoBorder;
    scroll.drawsBackground = NO;
    [scroll setContentHuggingPriority:NSLayoutPriorityDefaultLow forOrientation:NSLayoutConstraintOrientationVertical];

    NSStackView *stack = [NSStackView stackViewWithViews:@[ _titleLabel, bar, _status, scroll ]];
    stack.orientation = NSUserInterfaceLayoutOrientationVertical;
    stack.alignment = NSLayoutAttributeLeading;
    stack.spacing = 6;
    stack.translatesAutoresizingMaskIntoConstraints = NO;
    [self addSubview:stack];
    [NSLayoutConstraint activateConstraints:@[
        [stack.topAnchor constraintEqualToAnchor:self.topAnchor],
        [stack.bottomAnchor constraintEqualToAnchor:self.bottomAnchor],
        [stack.leadingAnchor constraintEqualToAnchor:self.leadingAnchor],
        [stack.trailingAnchor constraintEqualToAnchor:self.trailingAnchor],
        [bar.widthAnchor constraintEqualToAnchor:stack.widthAnchor],
        [scroll.widthAnchor constraintEqualToAnchor:stack.widthAnchor],
        [_status.widthAnchor constraintLessThanOrEqualToAnchor:stack.widthAnchor],
    ]];
}

#pragma mark - Properties

- (NSTableView *)tableView
{
    return _table;
}

- (void)setTitle:(NSString *)title
{
    _title = [title copy];
    if (![_titleLabel.stringValue isEqualToString:_title])
        _titleLabel.stringValue = _title;
}

- (void)setShowHidden:(BOOL)showHidden
{
    if (_showHidden == showHidden)
        return;
    _showHidden = showHidden;
    [self reloadRows];
}

- (void)setEnabled:(BOOL)enabled
{
    _enabled = enabled;
    _up.enabled = enabled;
    _home.enabled = enabled;
    _refresh.enabled = enabled;
    _pathField.enabled = enabled;
    _table.enabled = enabled;
    _table.alphaValue = enabled ? 1.0 : 0.5;
}

- (NSArray<TermSFTPEntry *> *)allEntries
{
    return _all;
}

- (NSArray<TermSFTPEntry *> *)selectedEntries
{
    NSMutableArray *out = [NSMutableArray array];
    [_table.selectedRowIndexes enumerateIndexesUsingBlock:^(NSUInteger i, BOOL *stop) {
        (void)stop;
        if (i < self->_rows.count) {
            TermSFTPEntry *e = self->_rows[i];
            if (e.supported && e.kind != TermSFTPEntryOther)
                [out addObject:e];
        }
    }];
    return out;
}

#pragma mark - Showing

- (void)setPathText:(NSString *)path
{
    _path = [path copy];
    if (![_pathField.stringValue isEqualToString:path] && _pathField.currentEditor == nil)
        _pathField.stringValue = path;
}

- (void)setStatusText:(nullable NSString *)text
{
    _status.hidden = text == nil;
    if (text && ![_status.stringValue isEqualToString:text])
        _status.stringValue = text;
}

- (void)showLoadingPath:(NSString *)path
{
    (void)path;
    _listed = NO;
    [self setStatusText:NSLocalizedString(@"term.sftp.loading", nil)];
}

- (void)showEntries:(NSArray<TermSFTPEntry *> *)entries path:(NSString *)path
{
    BOOL samePath = [_path isEqualToString:path];
    NSSet<NSString *> *selected = samePath ? [NSSet setWithArray:[self.selectedEntries valueForKey:@"name"]] : nil;
    [self setPathText:path];
    [self setStatusText:nil];
    _all = [entries copy];
    _listed = YES;
    [self reloadRows];
    if (selected.count) {
        NSMutableIndexSet *keep = [NSMutableIndexSet indexSet];
        [_rows enumerateObjectsUsingBlock:^(TermSFTPEntry *e, NSUInteger i, BOOL *stop) {
            (void)stop;
            if ([selected containsObject:e.name])
                [keep addIndex:i];
        }];
        [_table selectRowIndexes:keep byExtendingSelection:NO];
    } else if (!samePath) {
        [_table scrollRowToVisible:0];
    }
}

- (void)showError:(NSString *)message path:(NSString *)path
{
    [self setPathText:path];
    _all = @[];
    _listed = NO;
    [self reloadRows];
    [self setStatusText:[NSString stringWithFormat:NSLocalizedString(@"term.sftp.folderError", nil), message]];
}

- (void)reloadRows
{
    _rows = TermSFTPSortedEntries(_all, _showHidden);
    [_table reloadData];
    if (self.onSelectionChanged)
        self.onSelectionChanged();
}

#pragma mark - Actions

- (void)pathEntered:(id)sender
{
    (void)sender;
    NSString *text = [_pathField.stringValue stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
    if (text.length && self.onNavigate)
        self.onNavigate(text);
}

- (void)goUp:(id)sender
{
    (void)sender;
    if (!_path)
        return;
    NSString *parent = _side == TermSFTPPaneRemote ? TermSFTPParentPath(_path) : _path.stringByDeletingLastPathComponent;
    if (parent.length && self.onNavigate)
        self.onNavigate(parent);
}

- (void)goHome:(id)sender
{
    (void)sender;
    if (self.onHome)
        self.onHome();
}

- (void)refresh:(id)sender
{
    (void)sender;
    if (_path && self.onNavigate)
        self.onNavigate(_path);
}

- (void)doubleClicked:(id)sender
{
    (void)sender;
    NSInteger row = _table.clickedRow;
    if (row < 0 || row >= (NSInteger)_rows.count || !_path || !_enabled)
        return;
    TermSFTPEntry *e = _rows[(NSUInteger)row];
    if (!e.supported)
        return;
    if (e.kind == TermSFTPEntryFolder) {
        NSString *next = _side == TermSFTPPaneRemote ? TermSFTPJoinListedPath(_path, e.name)
                                                     : [_path stringByAppendingPathComponent:e.name];
        if (next && self.onNavigate)
            self.onNavigate(next);
    } else if (e.kind == TermSFTPEntryLink && self.onOpenLink) {
        self.onOpenLink(e);
    }
}

#pragma mark - Table

- (NSInteger)numberOfRowsInTableView:(NSTableView *)tableView
{
    (void)tableView;
    return (NSInteger)_rows.count;
}

- (NSImage *)iconForEntry:(TermSFTPEntry *)e
{
    if (_side == TermSFTPPaneLocal && _path)
        return [NSWorkspace.sharedWorkspace iconForFile:[_path stringByAppendingPathComponent:e.name]];
    if (e.kind == TermSFTPEntryFolder)
        return [NSImage imageNamed:NSImageNameFolder];
    if (e.kind == TermSFTPEntryLink)
        return [NSImage imageWithSystemSymbolName:@"link"
                         accessibilityDescription:NSLocalizedString(@"term.sftp.link", nil)];
    NSString *ext = e.kind == TermSFTPEntryFile ? e.name.pathExtension.lowercaseString : @"";
    NSImage *cached = _iconCache[ext];
    if (cached)
        return cached;
    UTType *type = ext.length ? [UTType typeWithFilenameExtension:ext] : nil;
    NSImage *icon = [NSWorkspace.sharedWorkspace iconForContentType:type ?: UTTypeData];
    _iconCache[ext] = icon;
    return icon;
}

- (NSTableCellView *)cellInTable:(NSTableView *)table identifier:(NSString *)identifier withImage:(BOOL)withImage
{
    NSTableCellView *cell = [table makeViewWithIdentifier:identifier owner:self];
    if (cell)
        return cell;
    cell = [[NSTableCellView alloc] init];
    cell.identifier = identifier;
    NSTextField *text = TMTThemeLabel(@"", 12, NSFontWeightRegular, TMTTheme.textPrimary);
    text.translatesAutoresizingMaskIntoConstraints = NO;
    [cell addSubview:text];
    cell.textField = text;
    NSMutableArray *constraints = [NSMutableArray arrayWithArray:@[
        [text.centerYAnchor constraintEqualToAnchor:cell.centerYAnchor],
        [text.trailingAnchor constraintEqualToAnchor:cell.trailingAnchor constant:-2],
    ]];
    if (withImage) {
        NSImageView *img = [[NSImageView alloc] init];
        img.translatesAutoresizingMaskIntoConstraints = NO;
        img.imageScaling = NSImageScaleProportionallyUpOrDown;
        [cell addSubview:img];
        cell.imageView = img;
        [constraints addObjectsFromArray:@[
            [img.leadingAnchor constraintEqualToAnchor:cell.leadingAnchor constant:2],
            [img.centerYAnchor constraintEqualToAnchor:cell.centerYAnchor],
            [img.widthAnchor constraintEqualToConstant:16],
            [img.heightAnchor constraintEqualToConstant:16],
            [text.leadingAnchor constraintEqualToAnchor:img.trailingAnchor constant:6],
        ]];
    } else {
        [constraints addObject:[text.leadingAnchor constraintEqualToAnchor:cell.leadingAnchor constant:2]];
    }
    [NSLayoutConstraint activateConstraints:constraints];
    return cell;
}

- (NSView *)tableView:(NSTableView *)tableView viewForTableColumn:(NSTableColumn *)column row:(NSInteger)row
{
    if (row < 0 || row >= (NSInteger)_rows.count)
        return nil;
    TermSFTPEntry *e = _rows[(NSUInteger)row];
    NSString *identifier = column.identifier;
    BOOL name = [identifier isEqualToString:kNameColumn];
    NSTableCellView *cell = [self cellInTable:tableView identifier:identifier withImage:name];
    NSString *text;
    if (name) {
        text = e.name;
        cell.imageView.image = [self iconForEntry:e];
    } else if ([identifier isEqualToString:kSizeColumn]) {
        text = e.kind == TermSFTPEntryFile && e.size ? [_sizeFormatter stringFromByteCount:e.size.longLongValue] : @"";
    } else {
        text = e.modified ? [_dateFormatter stringFromDate:e.modified] : @"";
    }
    cell.textField.stringValue = text;
    cell.textField.textColor = e.supported ? TMTTheme.textPrimary : TMTTheme.textSecondary;
    return cell;
}

- (NSTableRowView *)tableView:(NSTableView *)tableView rowViewForRow:(NSInteger)row
{
    (void)tableView;
    (void)row;
    return [[TMTSelectionRowView alloc] init];
}

- (void)tableViewSelectionDidChange:(NSNotification *)notification
{
    (void)notification;
    if (self.onSelectionChanged)
        self.onSelectionChanged();
}

#pragma mark - Drag source

- (TermSFTPEntry *)draggableEntryAtRow:(NSInteger)row
{
    if (row < 0 || row >= (NSInteger)_rows.count || !_path || !_enabled)
        return nil;
    TermSFTPEntry *e = _rows[(NSUInteger)row];
    return (e.supported && e.kind != TermSFTPEntryOther) ? e : nil;
}

- (id<NSPasteboardWriting>)tableView:(NSTableView *)tableView pasteboardWriterForRow:(NSInteger)row
{
    (void)tableView;
    TermSFTPEntry *e = [self draggableEntryAtRow:row];
    if (!e)
        return nil;
    if (_side == TermSFTPPaneLocal) {
        NSURL *url = [NSURL fileURLWithPath:[_path stringByAppendingPathComponent:e.name]];
        NSPasteboardItem *item = [[NSPasteboardItem alloc] init];
        [item setString:url.absoluteString forType:NSPasteboardTypeFileURL];
        [item setPropertyList:@{ kDragTab: _tabID } forType:TermSFTPLocalDragType];
        return item;
    }
    if (!_pendingToken)
        _pendingToken = NSUUID.UUID.UUIDString;
    UTType *type = e.kind == TermSFTPEntryFolder ? UTTypeFolder
                                                 : ([UTType typeWithFilenameExtension:e.name.pathExtension] ?: UTTypeData);
    TermSFTPPromiseProvider *p = [[TermSFTPPromiseProvider alloc] initWithFileType:type.identifier delegate:self];
    p.entry = e;
    p.folder = _path;
    p.tabID = _tabID;
    p.token = _pendingToken;
    return p;
}

- (void)tableView:(NSTableView *)tableView draggingSession:(NSDraggingSession *)session
    willBeginAtPoint:(NSPoint)screenPoint forRowIndexes:(NSIndexSet *)rowIndexes
{
    (void)tableView;
    (void)session;
    (void)screenPoint;
    if (_side != TermSFTPPaneRemote)
        return;
    NSMutableArray *entries = [NSMutableArray array];
    [rowIndexes enumerateIndexesUsingBlock:^(NSUInteger i, BOOL *stop) {
        (void)stop;
        TermSFTPEntry *e = [self draggableEntryAtRow:(NSInteger)i];
        if (e)
            [entries addObject:e];
    }];
    _dragToken = _pendingToken ?: NSUUID.UUID.UUIDString;
    _pendingToken = nil;
    _draggedEntries = entries;
    _dragFolder = [_path copy];
}

- (void)tableView:(NSTableView *)tableView draggingSession:(NSDraggingSession *)session
     endedAtPoint:(NSPoint)screenPoint operation:(NSDragOperation)operation
{
    (void)tableView;
    (void)session;
    (void)screenPoint;
    (void)operation;
    _pendingToken = nil;   // the token of the finished drag stays valid for its drop and promises
}

#pragma mark - File promises (remote -> Finder)

- (NSString *)filePromiseProvider:(NSFilePromiseProvider *)provider fileNameForType:(NSString *)fileType
{
    (void)fileType;
    return ((TermSFTPPromiseProvider *)provider).entry.name;
}

- (NSOperationQueue *)operationQueueForFilePromiseProvider:(NSFilePromiseProvider *)provider
{
    (void)provider;
    return NSOperationQueue.mainQueue;
}

- (void)filePromiseProvider:(NSFilePromiseProvider *)provider writePromiseToURL:(NSURL *)url
          completionHandler:(void (^)(NSError *_Nullable))completionHandler
{
    TermSFTPPromiseProvider *p = (TermSFTPPromiseProvider *)provider;
    if (!self.onPromise || !p.entry || !p.folder) {
        completionHandler([NSError errorWithDomain:NSCocoaErrorDomain code:NSUserCancelledError userInfo:nil]);
        return;
    }
    self.onPromise(p.entry, p.folder, url, completionHandler);
}

#pragma mark - Drop target

- (NSArray<NSURL *> *)fileURLsIn:(id<NSDraggingInfo>)info
{
    return [info.draggingPasteboard readObjectsForClasses:@[ NSURL.class ]
                                                  options:@{ NSPasteboardURLReadingFileURLsOnlyKey: @YES }] ?: @[];
}

/// The token of a remote drag from this tab, or nil.
- (NSString *)remoteTokenIn:(id<NSDraggingInfo>)info
{
    for (NSPasteboardItem *item in info.draggingPasteboard.pasteboardItems) {
        NSDictionary *d = [item propertyListForType:TermSFTPRemoteDragType];
        if (![d isKindOfClass:NSDictionary.class] || ![d[kDragTab] isEqual:_tabID])
            return nil;
        NSString *token = d[kDragToken];
        return [token isKindOfClass:NSString.class] && token.length ? token : nil;
    }
    return nil;
}

/// NO when any dragged item is a local row of another tab.
- (BOOL)localDragIsOurs:(id<NSDraggingInfo>)info
{
    for (NSPasteboardItem *item in info.draggingPasteboard.pasteboardItems) {
        NSDictionary *d = [item propertyListForType:TermSFTPLocalDragType];
        if (d && (![d isKindOfClass:NSDictionary.class] || ![d[kDragTab] isEqual:_tabID]))
            return NO;
    }
    return YES;
}

- (BOOL)acceptsDrop:(id<NSDraggingInfo>)info
{
    if (!_enabled || !_path || info.draggingSource == _table)
        return NO;
    if (_side == TermSFTPPaneRemote)
        return _listed && self.onDropFileURLs && [self localDragIsOurs:info] && [self fileURLsIn:info].count > 0;
    NSString *token = [self remoteTokenIn:info];
    return token && self.acceptsRemoteDrag && self.acceptsRemoteDrag(token) && self.onDropRemoteDrag;
}

- (NSDragOperation)tableView:(NSTableView *)tableView validateDrop:(id<NSDraggingInfo>)info
                 proposedRow:(NSInteger)row proposedDropOperation:(NSTableViewDropOperation)dropOperation
{
    (void)row;
    (void)dropOperation;
    if (![self acceptsDrop:info])
        return NSDragOperationNone;
    [tableView setDropRow:-1 dropOperation:NSTableViewDropOn];   // always the folder shown
    return NSDragOperationCopy;
}

- (BOOL)tableView:(NSTableView *)tableView acceptDrop:(id<NSDraggingInfo>)info
              row:(NSInteger)row dropOperation:(NSTableViewDropOperation)dropOperation
{
    (void)tableView;
    (void)row;
    (void)dropOperation;
    if (![self acceptsDrop:info])
        return NO;
    if (_side == TermSFTPPaneRemote)
        self.onDropFileURLs([self fileURLsIn:info]);
    else
        self.onDropRemoteDrag([self remoteTokenIn:info]);
    return YES;
}

@end
