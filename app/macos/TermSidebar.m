// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import "TermSidebar.h"

#import "TMTTheme.h"

#include "term_host.h"
#include "term_serial.h"

enum { kMaxPorts = 64 };

@implementation TermSidebarNode
+ (instancetype)nodeWithKind:(TermSidebarNodeKind)kind title:(NSString *)title
{
    TermSidebarNode *n = [[TermSidebarNode alloc] init];
    n.kind = kind;
    n.title = title;
    n.children = [NSMutableArray array];
    return n;
}
@end

static void on_ports_changed(void *ctx);

@interface TermSidebar () <NSOutlineViewDataSource, NSOutlineViewDelegate, NSMenuDelegate>
@end

@implementation TermSidebar {
    NSOutlineView *_outline;
    NSStackView *_footer;
    TermSidebarNode *_ssh, *_serial;
    BOOL _hostsLoaded;
    void *_watch;
}

+ (NSString *)titleForHost:(NSValue *)value
{
    TermHost h;
    [value getValue:&h size:sizeof h];
    if (h.label[0])
        return @(h.label);
    return h.user[0] ? [NSString stringWithFormat:@"%s@%s", h.user, h.host] : @(h.host);
}

+ (NSArray<TermSidebarNode *> *)sshNodesForHosts:(NSArray<NSValue *> *)hosts
{
    NSMutableDictionary<NSString *, TermSidebarNode *> *groups = [NSMutableDictionary dictionary];
    NSMutableArray<TermSidebarNode *> *loose = [NSMutableArray array];
    for (NSValue *value in hosts) {
        TermHost h;
        [value getValue:&h size:sizeof h];
        TermSidebarNode *node = [TermSidebarNode nodeWithKind:TermSidebarNodeHost title:[self titleForHost:value]];
        node.host = value;
        NSString *group = @(h.group);
        if (group.length == 0) {
            [loose addObject:node];
            continue;
        }
        TermSidebarNode *g = groups[group];
        if (!g)
            g = groups[group] = [TermSidebarNode nodeWithKind:TermSidebarNodeGroup title:group];
        [g.children addObject:node];
    }
    NSSortDescriptor *byTitle = [NSSortDescriptor sortDescriptorWithKey:@"title" ascending:YES
                                                               selector:@selector(localizedStandardCompare:)];
    NSMutableArray<TermSidebarNode *> *out = [NSMutableArray array];
    for (TermSidebarNode *g in [groups.allValues sortedArrayUsingDescriptors:@[ byTitle ]]) {
        [g.children sortUsingDescriptors:@[ byTitle ]];
        [out addObject:g];
    }
    [out addObjectsFromArray:[loose sortedArrayUsingDescriptors:@[ byTitle ]]];
    return out;
}

- (instancetype)initWithFrame:(NSRect)frame
{
    if ((self = [super initWithFrame:frame])) {
        _ssh = [TermSidebarNode nodeWithKind:TermSidebarNodeSection title:NSLocalizedString(@"term.ssh.group.ssh", nil)];
        _serial = [TermSidebarNode nodeWithKind:TermSidebarNodeSection title:NSLocalizedString(@"term.ssh.group.serial", nil)];

        _outline = [[NSOutlineView alloc] init];
        _outline.style = NSTableViewStyleSourceList;
        _outline.headerView = nil;
        _outline.floatsGroupRows = NO;
        NSTableColumn *column = [[NSTableColumn alloc] initWithIdentifier:@"name"];
        [_outline addTableColumn:column];
        _outline.outlineTableColumn = column;
        _outline.dataSource = self;
        _outline.delegate = self;
        _outline.target = self;
        _outline.doubleAction = @selector(doubleClicked:);
        NSMenu *menu = [[NSMenu alloc] init];
        menu.delegate = self;
        _outline.menu = menu;

        NSScrollView *scroll = [[NSScrollView alloc] init];
        scroll.documentView = _outline;
        scroll.hasVerticalScroller = YES;
        scroll.drawsBackground = NO;
        scroll.translatesAutoresizingMaskIntoConstraints = NO;

        NSButton *add = [TMTButton ghostButtonWithTitle:NSLocalizedString(@"term.ssh.addHost", nil)
                                                 target:self action:@selector(addHost:)];
        _footer = [NSStackView stackViewWithViews:@[ add ]];
        _footer.orientation = NSUserInterfaceLayoutOrientationVertical;
        _footer.alignment = NSLayoutAttributeLeading;
        _footer.spacing = 6;
        _footer.edgeInsets = NSEdgeInsetsMake(6, 8, 6, 8);
        _footer.translatesAutoresizingMaskIntoConstraints = NO;

        [self addSubview:scroll];
        [self addSubview:_footer];
        [NSLayoutConstraint activateConstraints:@[
            [scroll.topAnchor constraintEqualToAnchor:self.topAnchor],
            [scroll.leadingAnchor constraintEqualToAnchor:self.leadingAnchor],
            [scroll.trailingAnchor constraintEqualToAnchor:self.trailingAnchor],
            [scroll.bottomAnchor constraintEqualToAnchor:_footer.topAnchor],
            [_footer.leadingAnchor constraintEqualToAnchor:self.leadingAnchor],
            [_footer.trailingAnchor constraintEqualToAnchor:self.trailingAnchor],
            [_footer.bottomAnchor constraintEqualToAnchor:self.bottomAnchor],
        ]];

        [self reloadPorts];
        [_outline reloadData];
        [_outline expandItem:_serial];
        _watch = term_serial_watch_start(on_ports_changed, (__bridge void *)self);
    }
    return self;
}

- (void)dealloc
{
    [self stopWatching];
}

- (void)stopWatching
{
    if (_watch)
        term_serial_watch_stop(_watch);
    _watch = NULL;
}

- (void)setFooterViews:(NSArray<NSView *> *)views
{
    for (NSView *v in views)
        [_footer addArrangedSubview:v];
}

static void on_ports_changed(void *ctx)
{
    [(__bridge TermSidebar *)ctx reloadPorts];
}

- (void)reloadPorts
{
    TermPortInfo ports[kMaxPorts];
    int count = term_serial_list(ports, kMaxPorts);
    [_serial.children removeAllObjects];
    for (int i = 0; i < count; i++) {
        TermSidebarNode *n = [TermSidebarNode nodeWithKind:TermSidebarNodePort title:@(ports[i].name)];
        n.path = @(ports[i].path);
        [_serial.children addObject:n];
    }
    [_outline reloadItem:_serial reloadChildren:YES];
}

static NSString *TermHostID(NSValue *value)
{
    TermHost h;
    [value getValue:&h size:sizeof h];
    return @(h.id);
}

- (void)setHosts:(NSArray<NSValue *> *)hosts
{
    TermSidebarNode *selected = _outline.selectedRow >= 0 ? [_outline itemAtRow:_outline.selectedRow] : nil;
    NSString *selectedID = selected.kind == TermSidebarNodeHost ? TermHostID(selected.host) : nil;
    _hostsLoaded = hosts != nil;
    [_ssh.children setArray:hosts ? [TermSidebar sshNodesForHosts:hosts] : @[]];
    [_outline reloadItem:_ssh reloadChildren:YES];
    if (_hostsLoaded && [_outline isItemExpanded:_ssh])
        for (TermSidebarNode *n in _ssh.children)
            if (n.kind == TermSidebarNodeGroup)
                [_outline expandItem:n];
    if (selectedID)
        [self selectHostID:selectedID];
}

- (void)selectHostID:(NSString *)hostID
{
    TermSidebarNode *found = nil;
    for (TermSidebarNode *n in _ssh.children) {
        if (n.kind == TermSidebarNodeHost && [TermHostID(n.host) isEqualToString:hostID])
            found = n;
        for (TermSidebarNode *k in n.children)
            if ([TermHostID(k.host) isEqualToString:hostID])
                found = k;
    }
    if (!found)
        return;
    [_outline expandItem:_ssh];
    TermSidebarNode *parent = [_outline parentForItem:found];
    if (parent)
        [_outline expandItem:parent];
    NSInteger row = [_outline rowForItem:found];
    if (row < 0)
        return;
    [_outline selectRowIndexes:[NSIndexSet indexSetWithIndex:(NSUInteger)row] byExtendingSelection:NO];
    [_outline scrollRowToVisible:row];
}

- (void)expandSSH
{
    [_outline expandItem:_ssh];
    for (TermSidebarNode *n in _ssh.children)
        if (n.kind == TermSidebarNodeGroup)
            [_outline expandItem:n];
}

#pragma mark - Outline data

- (NSInteger)outlineView:(NSOutlineView *)outlineView numberOfChildrenOfItem:(id)item
{
    (void)outlineView;
    return item ? (NSInteger)((TermSidebarNode *)item).children.count : 2;
}

- (id)outlineView:(NSOutlineView *)outlineView child:(NSInteger)index ofItem:(id)item
{
    (void)outlineView;
    if (!item)
        return index == 0 ? _ssh : _serial;
    return ((TermSidebarNode *)item).children[(NSUInteger)index];
}

- (BOOL)outlineView:(NSOutlineView *)outlineView isItemExpandable:(id)item
{
    (void)outlineView;
    TermSidebarNode *n = item;
    return n == _ssh || n.kind == TermSidebarNodeSection || n.kind == TermSidebarNodeGroup;
}

- (BOOL)outlineView:(NSOutlineView *)outlineView shouldExpandItem:(id)item
{
    (void)outlineView;
    if (item == _ssh && !_hostsLoaded) {
        if (self.onExpandSSH)
            self.onExpandSSH();
        return NO;
    }
    return YES;
}

- (BOOL)outlineView:(NSOutlineView *)outlineView isGroupItem:(id)item
{
    (void)outlineView;
    return ((TermSidebarNode *)item).kind == TermSidebarNodeSection;
}

- (BOOL)outlineView:(NSOutlineView *)outlineView shouldSelectItem:(id)item
{
    (void)outlineView;
    TermSidebarNodeKind k = ((TermSidebarNode *)item).kind;
    return k == TermSidebarNodeHost || k == TermSidebarNodePort;
}

- (NSView *)outlineView:(NSOutlineView *)outlineView viewForTableColumn:(NSTableColumn *)tableColumn item:(id)item
{
    (void)tableColumn;
    TermSidebarNode *n = item;
    NSTableCellView *cell = [outlineView makeViewWithIdentifier:@"cell" owner:self];
    if (!cell) {
        cell = [[NSTableCellView alloc] init];
        cell.identifier = @"cell";
        NSImageView *image = [[NSImageView alloc] init];
        NSTextField *text = [NSTextField labelWithString:@""];
        text.lineBreakMode = NSLineBreakByTruncatingTail;
        image.translatesAutoresizingMaskIntoConstraints = text.translatesAutoresizingMaskIntoConstraints = NO;
        [cell addSubview:image];
        [cell addSubview:text];
        cell.imageView = image;
        cell.textField = text;
        [NSLayoutConstraint activateConstraints:@[
            [image.leadingAnchor constraintEqualToAnchor:cell.leadingAnchor constant:2],
            [image.centerYAnchor constraintEqualToAnchor:cell.centerYAnchor],
            [image.widthAnchor constraintEqualToConstant:16],
            [text.leadingAnchor constraintEqualToAnchor:image.trailingAnchor constant:6],
            [text.trailingAnchor constraintLessThanOrEqualToAnchor:cell.trailingAnchor],
            [text.centerYAnchor constraintEqualToAnchor:cell.centerYAnchor],
        ]];
    }
    cell.textField.stringValue = n.title;
    NSString *symbol = nil;
    switch (n.kind) {
    case TermSidebarNodeSection: symbol = nil; break;
    case TermSidebarNodeGroup: symbol = @"folder"; break;
    case TermSidebarNodeHost: symbol = @"server.rack"; break;
    case TermSidebarNodePort: symbol = @"cable.connector"; break;
    }
    cell.imageView.image = symbol ? [NSImage imageWithSystemSymbolName:symbol accessibilityDescription:nil] : nil;
    cell.imageView.hidden = symbol == nil;
    cell.toolTip = n.path;
    return cell;
}

#pragma mark - Actions

- (void)doubleClicked:(id)sender
{
    (void)sender;
    TermSidebarNode *n = [_outline itemAtRow:_outline.clickedRow];
    if (n.kind == TermSidebarNodeHost && self.onOpenHost)
        self.onOpenHost(n.host);
    else if (n.kind == TermSidebarNodePort && self.onOpenPort)
        self.onOpenPort(n.path, n.title);
}

- (void)addHost:(id)sender
{
    (void)sender;
    if (self.onAddHost)
        self.onAddHost();
}

- (void)menuNeedsUpdate:(NSMenu *)menu
{
    [menu removeAllItems];
    TermSidebarNode *n = _outline.clickedRow >= 0 ? [_outline itemAtRow:_outline.clickedRow] : nil;
    if (n.kind != TermSidebarNodeHost)
        return;
    NSMenuItem *sftp = [menu addItemWithTitle:NSLocalizedString(@"term.sftp.open", nil)
                                       action:@selector(openSFTP:) keyEquivalent:@""];
    sftp.target = self;
    sftp.representedObject = n.host;
    [menu addItem:NSMenuItem.separatorItem];
    NSArray *items = @[ @[ @"term.ssh.edit", NSStringFromSelector(@selector(editHost:)) ],
                        @[ @"term.ssh.duplicate", NSStringFromSelector(@selector(duplicateHost:)) ],
                        @[ @"term.ssh.delete", NSStringFromSelector(@selector(deleteHost:)) ] ];
    for (NSArray *i in items) {
        NSMenuItem *item = [menu addItemWithTitle:NSLocalizedString(i[0], nil)
                                           action:NSSelectorFromString(i[1]) keyEquivalent:@""];
        item.target = self;
        item.representedObject = n.host;
    }
}

- (void)openSFTP:(NSMenuItem *)sender
{
    if (self.onOpenSFTP)
        self.onOpenSFTP(sender.representedObject);
}

- (void)editHost:(NSMenuItem *)sender
{
    if (self.onEditHost)
        self.onEditHost(sender.representedObject);
}

- (void)duplicateHost:(NSMenuItem *)sender
{
    if (self.onDuplicateHost)
        self.onDuplicateHost(sender.representedObject);
}

- (void)deleteHost:(NSMenuItem *)sender
{
    if (self.onDeleteHost)
        self.onDeleteHost(sender.representedObject);
}

@end
