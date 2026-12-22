// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import "TermSFTPTransferListView.h"

#import "TMTTheme.h"

static NSUserInterfaceItemIdentifier const kRowCell = @"transfer";

static NSString *byte_text(uint64_t n)
{
    static NSByteCountFormatter *f;
    if (!f) {
        f = [[NSByteCountFormatter alloc] init];
        f.countStyle = NSByteCountFormatterCountStyleFile;
    }
    return [f stringFromByteCount:(long long)n];
}

NSString *TermSFTPTransferDetail(TermSFTPTransfer *t)
{
    NSString *text;
    switch (t.state) {
    case TermSFTPTransferWaiting:
        return NSLocalizedString(@"term.sftp.state.waiting", nil);
    case TermSFTPTransferPreparing:
        return NSLocalizedString(@"term.sftp.state.preparing", nil);
    case TermSFTPTransferRunning:
        if (t.folder)
            return [NSString stringWithFormat:NSLocalizedString(@"term.sftp.state.files", nil), (long)t.filesDone,
                    (long)t.filesTotal, byte_text(t.bytesDone), byte_text(t.bytesTotal)];
        if (t.bytesTotal == 0)
            return byte_text(t.bytesDone);
        return [NSString stringWithFormat:NSLocalizedString(@"term.sftp.state.bytes", nil), byte_text(t.bytesDone),
                byte_text(t.bytesTotal)];
    case TermSFTPTransferDone:
        if (t.skipped > 0)
            return [NSString stringWithFormat:NSLocalizedString(@"term.sftp.state.doneSkipped", nil), (long)t.skipped];
        return NSLocalizedString(@"term.sftp.state.done", nil);
    case TermSFTPTransferFailed:
        text = [NSString stringWithFormat:NSLocalizedString(@"term.sftp.state.failed", nil),
                TermSFTPErrorText(t.error ?: TermSFTPMakeError(TermSFTPErrorProtocol))];
        break;
    case TermSFTPTransferCancelled:
        text = NSLocalizedString(@"term.sftp.state.cancelled", nil);
        break;
    }
    if (t.upload && t.partialOnServer)
        text = [NSString stringWithFormat:NSLocalizedString(@"term.sftp.state.partial", nil), text];
    return text;
}

/// One transfer row. Sets a view only when its value changes.
@interface TermSFTPTransferCell : NSTableCellView
@property (nonatomic) NSImageView *icon;
@property (nonatomic) NSTextField *nameLabel, *detailLabel;
@property (nonatomic) NSProgressIndicator *bar;
@property (nonatomic) NSButton *cancelButton;
@property (nonatomic, weak) TermSFTPTransfer *transfer;
@property (nonatomic, weak) TermSFTPTransferListView *owner;
@end

@implementation TermSFTPTransferCell

- (instancetype)init
{
    if ((self = [super initWithFrame:NSMakeRect(0, 0, 400, 40)])) {
        self.identifier = kRowCell;
        _icon = [[NSImageView alloc] init];
        _nameLabel = TMTThemeLabel(@"", 12, NSFontWeightMedium, TMTTheme.textPrimary);
        _detailLabel = TMTThemeLabel(@"", 11, NSFontWeightRegular, TMTTheme.textSecondary);
        _bar = [[NSProgressIndicator alloc] init];
        _bar.style = NSProgressIndicatorStyleBar;
        _bar.indeterminate = NO;
        _bar.minValue = 0;
        _bar.maxValue = 1;
        _bar.controlSize = NSControlSizeSmall;
        NSImage *x = [NSImage imageWithSystemSymbolName:@"xmark.circle"
                                accessibilityDescription:NSLocalizedString(@"term.ssh.cancel", nil)];
        _cancelButton = [NSButton buttonWithImage:x target:self action:@selector(cancel:)];
        _cancelButton.bordered = NO;
        _cancelButton.toolTip = NSLocalizedString(@"term.ssh.cancel", nil);
        for (NSView *v in @[ _icon, _nameLabel, _detailLabel, _bar, _cancelButton ]) {
            v.translatesAutoresizingMaskIntoConstraints = NO;
            [self addSubview:v];
        }
        [NSLayoutConstraint activateConstraints:@[
            [_icon.leadingAnchor constraintEqualToAnchor:self.leadingAnchor constant:4],
            [_icon.centerYAnchor constraintEqualToAnchor:self.centerYAnchor],
            [_icon.widthAnchor constraintEqualToConstant:18],
            [_icon.heightAnchor constraintEqualToConstant:18],
            [_nameLabel.leadingAnchor constraintEqualToAnchor:_icon.trailingAnchor constant:8],
            [_nameLabel.topAnchor constraintEqualToAnchor:self.topAnchor constant:3],
            [_nameLabel.widthAnchor constraintEqualToConstant:180],
            [_detailLabel.leadingAnchor constraintEqualToAnchor:_nameLabel.leadingAnchor],
            [_detailLabel.topAnchor constraintEqualToAnchor:_nameLabel.bottomAnchor constant:1],
            [_detailLabel.trailingAnchor constraintLessThanOrEqualToAnchor:_cancelButton.leadingAnchor constant:-8],
            [_bar.leadingAnchor constraintEqualToAnchor:_nameLabel.trailingAnchor constant:10],
            [_bar.centerYAnchor constraintEqualToAnchor:_nameLabel.centerYAnchor],
            [_bar.trailingAnchor constraintEqualToAnchor:_cancelButton.leadingAnchor constant:-10],
            [_cancelButton.trailingAnchor constraintEqualToAnchor:self.trailingAnchor constant:-6],
            [_cancelButton.centerYAnchor constraintEqualToAnchor:self.centerYAnchor],
        ]];
    }
    return self;
}

- (void)cancel:(id)sender
{
    (void)sender;
    TermSFTPTransfer *t = self.transfer;
    TermSFTPTransferListView *owner = self.owner;
    if (t && owner.onCancel)
        owner.onCancel(t);
}

- (void)updateWithTransfer:(TermSFTPTransfer *)t
{
    self.transfer = t;
    NSString *symbol = t.upload ? @"arrow.up.circle" : @"arrow.down.circle";
    NSString *label = t.upload ? NSLocalizedString(@"term.sftp.upload", nil)
                               : NSLocalizedString(@"term.sftp.download", nil);
    if (![self.icon.image.accessibilityDescription isEqualToString:label])
        self.icon.image = [NSImage imageWithSystemSymbolName:symbol accessibilityDescription:label];
    if (![self.nameLabel.stringValue isEqualToString:t.name])
        self.nameLabel.stringValue = t.name;
    NSString *detail = TermSFTPTransferDetail(t);
    if (![self.detailLabel.stringValue isEqualToString:detail])
        self.detailLabel.stringValue = detail;

    BOOL indeterminate = t.state == TermSFTPTransferPreparing
                         || (t.state == TermSFTPTransferRunning && t.bytesTotal == 0);
    if (self.bar.indeterminate != indeterminate) {
        self.bar.indeterminate = indeterminate;
        if (indeterminate)
            [self.bar startAnimation:nil];
        else
            [self.bar stopAnimation:nil];
    }
    double value = 0;
    if (t.state == TermSFTPTransferDone)
        value = 1;
    else if (t.bytesTotal > 0)
        value = (double)t.bytesDone / (double)t.bytesTotal;
    if (!indeterminate && self.bar.doubleValue != value)
        self.bar.doubleValue = value;
    BOOL hideBar = t.finished;
    if (self.bar.hidden != hideBar)
        self.bar.hidden = hideBar;
    BOOL hideCancel = t.finished;
    if (self.cancelButton.hidden != hideCancel)
        self.cancelButton.hidden = hideCancel;
}

@end

@interface TermSFTPTransferListView () <NSTableViewDataSource, NSTableViewDelegate>
@end

@implementation TermSFTPTransferListView {
    NSTableView *_table;
    NSButton *_clear;
    NSArray<TermSFTPTransfer *> *_transfers;
}

- (instancetype)initWithFrame:(NSRect)frame
{
    if ((self = [super initWithFrame:frame])) {
        _transfers = @[];
        [self buildView];
    }
    return self;
}

- (void)buildView
{
    NSTextField *title = TMTThemeLabel(NSLocalizedString(@"term.sftp.transfers", nil), 13, NSFontWeightSemibold,
                                       TMTTheme.textPrimary);
    _clear = [TMTButton ghostButtonWithTitle:NSLocalizedString(@"term.sftp.clearFinished", nil)
                                      target:self action:@selector(clearFinished:)];
    NSView *spacer = [[NSView alloc] init];
    [spacer setContentHuggingPriority:NSLayoutPriorityDefaultLow forOrientation:NSLayoutConstraintOrientationHorizontal];
    NSStackView *header = [NSStackView stackViewWithViews:@[ title, spacer, _clear ]];
    header.orientation = NSUserInterfaceLayoutOrientationHorizontal;

    _table = [[NSTableView alloc] init];
    NSTableColumn *column = [[NSTableColumn alloc] initWithIdentifier:@"main"];
    column.resizingMask = NSTableColumnAutoresizingMask;
    [_table addTableColumn:column];
    _table.headerView = nil;
    _table.style = NSTableViewStylePlain;
    _table.backgroundColor = NSColor.clearColor;
    _table.columnAutoresizingStyle = NSTableViewUniformColumnAutoresizingStyle;
    _table.rowHeight = 38;
    _table.selectionHighlightStyle = NSTableViewSelectionHighlightStyleNone;
    _table.dataSource = self;
    _table.delegate = self;
    NSScrollView *scroll = [[NSScrollView alloc] init];
    scroll.documentView = _table;
    scroll.hasVerticalScroller = YES;
    scroll.borderType = NSNoBorder;
    scroll.drawsBackground = NO;

    NSStackView *stack = [NSStackView stackViewWithViews:@[ header, scroll ]];
    stack.orientation = NSUserInterfaceLayoutOrientationVertical;
    stack.spacing = 6;
    stack.translatesAutoresizingMaskIntoConstraints = NO;
    [self addSubview:stack];
    [NSLayoutConstraint activateConstraints:@[
        [stack.topAnchor constraintEqualToAnchor:self.topAnchor],
        [stack.bottomAnchor constraintEqualToAnchor:self.bottomAnchor],
        [stack.leadingAnchor constraintEqualToAnchor:self.leadingAnchor],
        [stack.trailingAnchor constraintEqualToAnchor:self.trailingAnchor],
        [header.widthAnchor constraintEqualToAnchor:stack.widthAnchor],
        [scroll.widthAnchor constraintEqualToAnchor:stack.widthAnchor],
    ]];
    [self updateClearButton];
}

- (void)updateClearButton
{
    BOOL any = NO;
    for (TermSFTPTransfer *t in _transfers)
        any = any || t.finished;
    if (_clear.enabled != any)
        _clear.enabled = any;
}

- (void)setTransfers:(NSArray<TermSFTPTransfer *> *)transfers
{
    _transfers = [transfers copy];
    [_table reloadData];
    if (_transfers.count)
        [_table scrollRowToVisible:(NSInteger)_transfers.count - 1];
    [self updateClearButton];
}

- (void)refreshTransfer:(TermSFTPTransfer *)transfer
{
    NSUInteger row = [_transfers indexOfObjectIdenticalTo:transfer];
    if (row == NSNotFound)
        return;
    TermSFTPTransferCell *cell = [_table viewAtColumn:0 row:(NSInteger)row makeIfNecessary:NO];
    [cell updateWithTransfer:transfer];
    [self updateClearButton];
}

- (void)clearFinished:(id)sender
{
    (void)sender;
    if (self.onClearFinished)
        self.onClearFinished();
}

- (NSInteger)numberOfRowsInTableView:(NSTableView *)tableView
{
    (void)tableView;
    return (NSInteger)_transfers.count;
}

- (NSView *)tableView:(NSTableView *)tableView viewForTableColumn:(NSTableColumn *)column row:(NSInteger)row
{
    (void)column;
    if (row < 0 || row >= (NSInteger)_transfers.count)
        return nil;
    TermSFTPTransferCell *cell = [tableView makeViewWithIdentifier:kRowCell owner:self];
    if (!cell)
        cell = [[TermSFTPTransferCell alloc] init];
    cell.owner = self;
    [cell updateWithTransfer:_transfers[(NSUInteger)row]];
    return cell;
}

@end
