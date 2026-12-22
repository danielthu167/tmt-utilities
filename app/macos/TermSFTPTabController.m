// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import "TermSFTPTabController.h"

#import "TMTTheme.h"
#import "TermSFTPClient.h"
#import "TermSFTPPaneView.h"
#import "TermSFTPTransferListView.h"
#import "TermSFTPTransfers.h"
#import "TermSSHPrompts.h"
#import "TermSSHSession.h"
#import "TermSidebar.h"
#import "TermVault.h"

#include <string.h>
#include <sys/stat.h>

static NSString *const kShowHidden = @"term.sftp.showHidden";
static const CGFloat kPaneMinWidth = 260;
static const CGFloat kListMinHeight = 120;

@interface TermSFTPTabController () <NSSplitViewDelegate>
@end

@implementation TermSFTPTabController {
    TermHost _host;
    TermVault *_vault;
    NSUserDefaults *_defaults;
    TermSFTPClient *_client;
    TermSFTPTransfers *_transfers;
    NSString *_remoteHome;
    NSUInteger _localGen, _remoteGen;   // drop listings that a newer navigation replaced
    BOOL _closed;

    NSView *_view;
    TermSFTPPaneView *_localPane, *_remotePane;
    TermSFTPTransferListView *_list;
    NSButton *_uploadButton, *_downloadButton, *_hiddenBox;
    NSView *_overlay;
    NSTextField *_overlayText, *_outputLabel;
    NSScrollView *_outputScroll;
    NSTextView *_outputText;
    NSButton *_reconnect;
}

- (instancetype)initWithHost:(TermHost)host vault:(TermVault *)vault defaults:(NSUserDefaults *)defaults
{
    if ((self = [super init])) {
        _host = host;
        _vault = vault;
        _defaults = defaults;
        _identifier = [@"sftp-" stringByAppendingString:NSUUID.UUID.UUIDString];
        _title = [self titleForHost:[NSValue valueWithBytes:&host objCType:@encode(TermHost)]];
        _transfers = [TermSFTPTransfers new];
        __weak TermSFTPTabController *weakSelf = self;
        _transfers.onChange = ^(TermSFTPTransfer *t) { [weakSelf transferChanged:t]; };
        [self buildView];
        [self navigateLocal:NSHomeDirectory()];
    }
    return self;
}

- (NSString *)titleForHost:(NSValue *)host
{
    return [NSString stringWithFormat:NSLocalizedString(@"term.sftp.tabTitle", nil), [TermSidebar titleForHost:host]];
}

#pragma mark - View

static NSView *pane_column(TermSFTPPaneView *pane, NSButton *button)
{
    NSStackView *buttons = [NSStackView stackViewWithViews:@[ button ]];
    buttons.orientation = NSUserInterfaceLayoutOrientationHorizontal;
    NSStackView *col = [NSStackView stackViewWithViews:@[ pane, buttons ]];
    col.orientation = NSUserInterfaceLayoutOrientationVertical;
    col.alignment = NSLayoutAttributeTrailing;
    col.spacing = 8;
    col.edgeInsets = NSEdgeInsetsMake(0, 4, 8, 4);
    [pane.widthAnchor constraintEqualToAnchor:col.widthAnchor constant:-8].active = YES;
    [col.widthAnchor constraintGreaterThanOrEqualToConstant:kPaneMinWidth].active = YES;
    [pane setContentHuggingPriority:NSLayoutPriorityDefaultLow forOrientation:NSLayoutConstraintOrientationVertical];
    return col;
}

- (void)buildView
{
    __weak TermSFTPTabController *weakSelf = self;
    _view = [[NSView alloc] init];

    _hiddenBox = [NSButton checkboxWithTitle:NSLocalizedString(@"term.sftp.showHidden", nil)
                                      target:self action:@selector(toggleHidden:)];
    _hiddenBox.state = [_defaults boolForKey:kShowHidden] ? NSControlStateValueOn : NSControlStateValueOff;
    TMTThemeTint(_hiddenBox);

    _localPane = [[TermSFTPPaneView alloc] initWithSide:TermSFTPPaneLocal tabIdentifier:_identifier];
    _localPane.title = NSLocalizedString(@"term.sftp.local", nil);
    _remotePane = [[TermSFTPPaneView alloc] initWithSide:TermSFTPPaneRemote tabIdentifier:_identifier];
    _remotePane.title = [TermSidebar titleForHost:[NSValue valueWithBytes:&_host objCType:@encode(TermHost)]];
    _remotePane.enabled = NO;
    BOOL hidden = _hiddenBox.state == NSControlStateValueOn;
    _localPane.showHidden = hidden;
    _remotePane.showHidden = hidden;
    _localPane.onNavigate = ^(NSString *path) { [weakSelf navigateLocal:path]; };
    _localPane.onHome = ^{ [weakSelf navigateLocal:NSHomeDirectory()]; };
    _localPane.onOpenLink = ^(TermSFTPEntry *e) { [weakSelf openLocalLink:e]; };
    _localPane.onSelectionChanged = ^{ [weakSelf updateButtons]; };
    _remotePane.onNavigate = ^(NSString *path) { [weakSelf navigateRemote:path]; };
    _remotePane.onHome = ^{
        TermSFTPTabController *s = weakSelf;
        if (s->_remoteHome)
            [s navigateRemote:s->_remoteHome];
    };
    _remotePane.onOpenLink = ^(TermSFTPEntry *e) { [weakSelf openRemoteLink:e]; };
    _remotePane.onSelectionChanged = ^{ [weakSelf updateButtons]; };

    // Drag and drop: Finder or the local pane -> remote (upload); remote -> local pane or Finder.
    _remotePane.onDropFileURLs = ^(NSArray<NSURL *> *urls) { [weakSelf uploadURLs:urls]; };
    _localPane.acceptsRemoteDrag = ^BOOL(NSString *token) {
        TermSFTPTabController *s = weakSelf;
        return s && [s ready] && [token isEqualToString:s->_remotePane.dragToken];
    };
    _localPane.onDropRemoteDrag = ^(NSString *token) {
        TermSFTPTabController *s = weakSelf;
        if (s && [token isEqualToString:s->_remotePane.dragToken] && s->_remotePane.dragFolder)
            [s downloadEntries:s->_remotePane.draggedEntries ?: @[] from:s->_remotePane.dragFolder];
    };
    _remotePane.onPromise = ^(TermSFTPEntry *entry, NSString *folder, NSURL *destination,
                              void (^done)(NSError *)) {
        [weakSelf promiseEntry:entry folder:folder destination:destination done:done];
    };

    _uploadButton = [TMTButton primaryButtonWithTitle:NSLocalizedString(@"term.sftp.upload", nil)
                                               target:self action:@selector(upload:)];
    _downloadButton = [TMTButton primaryButtonWithTitle:NSLocalizedString(@"term.sftp.download", nil)
                                                 target:self action:@selector(download:)];

    NSSplitView *panes = [[NSSplitView alloc] init];
    panes.vertical = YES;
    panes.dividerStyle = NSSplitViewDividerStyleThin;
    [panes addArrangedSubview:pane_column(_localPane, _uploadButton)];
    [panes addArrangedSubview:pane_column(_remotePane, _downloadButton)];

    _list = [[TermSFTPTransferListView alloc] initWithFrame:NSMakeRect(0, 0, 600, 160)];
    _list.onCancel = ^(TermSFTPTransfer *t) {
        TermSFTPTabController *s = weakSelf;
        [s->_transfers cancel:t];
    };
    _list.onClearFinished = ^{
        TermSFTPTabController *s = weakSelf;
        [s->_transfers clearFinished];
    };
    [_list.heightAnchor constraintGreaterThanOrEqualToConstant:kListMinHeight].active = YES;

    NSSplitView *split = [[NSSplitView alloc] init];
    split.vertical = NO;
    split.dividerStyle = NSSplitViewDividerStyleThin;
    split.delegate = self;
    [split addArrangedSubview:panes];
    [split addArrangedSubview:_list];
    [split setHoldingPriority:NSLayoutPriorityDefaultLow - 1 forSubviewAtIndex:0];
    [split setHoldingPriority:NSLayoutPriorityDefaultLow + 1 forSubviewAtIndex:1];

    _hiddenBox.translatesAutoresizingMaskIntoConstraints = NO;
    split.translatesAutoresizingMaskIntoConstraints = NO;
    [_view addSubview:_hiddenBox];
    [_view addSubview:split];

    [self buildOverlay];
    [NSLayoutConstraint activateConstraints:@[
        [_hiddenBox.topAnchor constraintEqualToAnchor:_view.topAnchor constant:2],
        [_hiddenBox.leadingAnchor constraintEqualToAnchor:_view.leadingAnchor constant:4],
        [split.topAnchor constraintEqualToAnchor:_hiddenBox.bottomAnchor constant:8],
        [split.leadingAnchor constraintEqualToAnchor:_view.leadingAnchor],
        [split.trailingAnchor constraintEqualToAnchor:_view.trailingAnchor constant:-10],
        [split.bottomAnchor constraintEqualToAnchor:_view.bottomAnchor constant:-8],
        [_overlay.centerXAnchor constraintEqualToAnchor:_view.centerXAnchor],
        [_overlay.centerYAnchor constraintEqualToAnchor:_view.centerYAnchor],
        [_overlay.widthAnchor constraintLessThanOrEqualToAnchor:_view.widthAnchor constant:-40],
    ]];
    [self updateButtons];
}

/// Built like the SSH tab's overlay, plus ssh's own output (verbatim) when there is any.
- (void)buildOverlay
{
    _overlayText = [NSTextField wrappingLabelWithString:@""];
    _overlayText.font = [NSFont systemFontOfSize:14 weight:NSFontWeightSemibold];
    _overlayText.textColor = NSColor.labelColor;
    _overlayText.alignment = NSTextAlignmentCenter;
    _overlayText.preferredMaxLayoutWidth = 420;
    _outputLabel = TMTThemeLabel(NSLocalizedString(@"term.sftp.sshOutput", nil), 11, NSFontWeightRegular,
                                 TMTTheme.textSecondary);
    _outputText = [[NSTextView alloc] initWithFrame:NSMakeRect(0, 0, 420, 90)];
    _outputText.editable = NO;
    _outputText.selectable = YES;
    _outputText.drawsBackground = NO;
    _outputText.font = [NSFont monospacedSystemFontOfSize:11 weight:NSFontWeightRegular];
    _outputText.textColor = TMTTheme.textPrimary;
    _outputText.verticallyResizable = YES;
    _outputText.autoresizingMask = NSViewWidthSizable;
    _outputScroll = [[NSScrollView alloc] init];
    _outputScroll.documentView = _outputText;
    _outputScroll.hasVerticalScroller = YES;
    _outputScroll.borderType = NSNoBorder;
    _outputScroll.drawsBackground = NO;
    [_outputScroll.widthAnchor constraintEqualToConstant:420].active = YES;
    [_outputScroll.heightAnchor constraintEqualToConstant:90].active = YES;
    _reconnect = [TMTButton primaryButtonWithTitle:NSLocalizedString(@"term.ssh.reconnect", nil)
                                            target:self action:@selector(reconnect:)];
    NSStackView *box = [NSStackView stackViewWithViews:@[ _overlayText, _outputLabel, _outputScroll, _reconnect ]];
    box.orientation = NSUserInterfaceLayoutOrientationVertical;
    box.spacing = 10;
    box.edgeInsets = NSEdgeInsetsMake(16, 24, 16, 24);
    // NSBox resolves its colors against the current appearance on every draw.
    NSBox *panel = [[NSBox alloc] init];
    panel.boxType = NSBoxCustom;
    panel.titlePosition = NSNoTitle;
    panel.cornerRadius = 10;
    panel.borderWidth = 1;
    panel.fillColor = TMTTheme.card;
    panel.borderColor = TMTTheme.cardBorder;
    panel.contentViewMargins = NSZeroSize;
    panel.translatesAutoresizingMaskIntoConstraints = NO;
    box.translatesAutoresizingMaskIntoConstraints = NO;
    [panel.contentView addSubview:box];
    [NSLayoutConstraint activateConstraints:@[
        [box.topAnchor constraintEqualToAnchor:panel.contentView.topAnchor],
        [box.bottomAnchor constraintEqualToAnchor:panel.contentView.bottomAnchor],
        [box.leadingAnchor constraintEqualToAnchor:panel.contentView.leadingAnchor],
        [box.trailingAnchor constraintEqualToAnchor:panel.contentView.trailingAnchor],
    ]];
    _overlay = panel;
    _overlay.hidden = YES;
    [_view addSubview:_overlay];
}

- (NSView *)focusView
{
    return _remotePane.tableView;
}

- (BOOL)hasActiveTransfers
{
    return _transfers.hasActiveTransfers;
}

- (CGFloat)splitView:(NSSplitView *)splitView constrainMaxCoordinate:(CGFloat)proposed ofSubviewAt:(NSInteger)index
{
    (void)index;
    return MIN(proposed, NSHeight(splitView.bounds) - kListMinHeight - splitView.dividerThickness);
}

#pragma mark - Overlay

- (void)showOverlay:(NSString *)text output:(nullable NSString *)output reconnect:(BOOL)reconnect
{
    _overlayText.stringValue = text;
    BOOL hasOutput = output.length > 0;
    _outputLabel.hidden = !hasOutput;
    _outputScroll.hidden = !hasOutput;
    _outputText.string = hasOutput ? output : @"";
    _reconnect.hidden = !reconnect;
    _overlay.hidden = NO;
}

- (void)hideOverlay
{
    _overlay.hidden = YES;
}

#pragma mark - Connection

- (nullable NSValue *)hostWithID:(const char *)hostID
{
    for (NSValue *v in _vault.hosts) {
        TermHost x;
        [v getValue:&x size:sizeof x];
        if (strcmp(x.id, hostID) == 0)
            return v;
    }
    return nil;
}

- (void)connect
{
    if (_closed)
        return;
    [_client close];
    _client = nil;
    _remotePane.enabled = NO;
    [self updateButtons];

    // Re-read the host: it may have been edited or deleted since the tab opened.
    if (!_vault.unlocked) {
        [self showOverlay:NSLocalizedString(@"term.ssh.vault.locked", nil) output:nil reconnect:YES];
        return;
    }
    NSValue *current = [self hostWithID:_host.id];
    if (!current) {
        [self showOverlay:NSLocalizedString(@"term.ssh.hostMissing", nil) output:nil reconnect:YES];
        return;
    }
    [current getValue:&_host size:sizeof _host];
    _title = [self titleForHost:current];
    _remotePane.title = [TermSidebar titleForHost:current];
    if (self.onTitleChanged)
        self.onTitleChanged(_title);
    NSValue *jump = nil;
    if (_host.jump_id[0]) {
        jump = [self hostWithID:_host.jump_id];
        if (!jump) {   // fail closed: never connect directly when a jump host was asked for
            [self showOverlay:NSLocalizedString(@"term.ssh.jumpMissing", nil) output:nil reconnect:YES];
            return;
        }
    }

    TermSFTPClient *client = [[TermSFTPClient alloc] initWithHost:_host jump:jump vault:_vault];
    __weak TermSFTPTabController *weakSelf = self;
    __weak TermSFTPClient *weakClient = client;
    client.promptUI = ^(NSString *prompt, TermAskpassKind kind, NSString *secretKind, TermSSHPromptReply reply) {
        [TermSSHPrompts presentPrompt:prompt kind:kind secretKind:secretKind
                               window:weakSelf.view.window reply:reply];
    };
    client.onReady = ^{
        TermSFTPTabController *s = weakSelf;
        if (s && s->_client == weakClient)
            [s clientReady];
    };
    client.onClosed = ^(NSError *error) {
        TermSFTPTabController *s = weakSelf;
        if (s && s->_client == weakClient)
            [s clientClosed:error];
    };
    _client = client;
    [self showOverlay:NSLocalizedString(@"term.sftp.connecting", nil) output:nil reconnect:NO];
    NSError *error = nil;
    if (![client startWithError:&error]) {
        _client = nil;
        if ([error.domain isEqualToString:TermSSHSessionErrorDomain] && error.code == TermSSHSessionErrorAppSupport)
            [self showOverlay:NSLocalizedString(@"term.ssh.appSupportFailed", nil) output:nil reconnect:YES];
        else
            [self showOverlay:NSLocalizedString(@"term.ssh.startFailed", nil) output:nil reconnect:YES];
    }
}

- (void)clientReady
{
    [self hideOverlay];
    _transfers.client = _client;
    _remotePane.enabled = YES;
    [self updateButtons];
    __weak TermSFTPTabController *weakSelf = self;
    TermSFTPClient *client = _client;
    [client realPath:@"." completion:^(NSString *path, NSError *error) {
        TermSFTPTabController *s = weakSelf;
        if (!s || s->_client != client)
            return;
        if (!path) {
            [s->_remotePane showError:TermSFTPErrorText(error) path:@"."];
            return;
        }
        s->_remoteHome = path;
        // Reconnect keeps the folder that was open.
        [s navigateRemote:s->_remotePane.path ?: path];
    }];
}

- (void)clientClosed:(NSError *)error
{
    _remotePane.enabled = NO;
    [self updateButtons];
    NSString *text;
    switch ([error.domain isEqualToString:TermSFTPErrorDomain] ? error.code : TermSFTPErrorDisconnected) {
    case TermSFTPErrorNotSFTP:   text = NSLocalizedString(@"term.sftp.notSftp", nil); break;
    case TermSFTPErrorVersion:   text = NSLocalizedString(@"term.sftp.version", nil); break;
    case TermSFTPErrorProtocol:  text = NSLocalizedString(@"term.sftp.protocol", nil); break;
    default:                     text = NSLocalizedString(@"term.ssh.disconnected", nil); break;
    }
    [self showOverlay:text output:error.userInfo[TermSFTPSSHOutputKey] reconnect:YES];
}

- (void)reconnect:(id)sender
{
    (void)sender;
    [self connect];
}

- (void)terminate
{
    _closed = YES;
    [_transfers cancelAll];
    [_client close];
    _client = nil;
}

#pragma mark - Browsing

- (BOOL)ready
{
    return _client && _client.state == TermSFTPClientReady;
}

- (void)navigateRemote:(NSString *)text
{
    if (![self ready])
        return;
    NSString *path = TermSFTPExpandTilde(text, _remoteHome ?: @"/");
    NSUInteger gen = ++_remoteGen;
    [_remotePane showLoadingPath:path];
    __weak TermSFTPTabController *weakSelf = self;
    TermSFTPClient *client = _client;
    [client realPath:path completion:^(NSString *resolved, NSError *error) {
        TermSFTPTabController *s = weakSelf;
        if (!s || gen != s->_remoteGen)
            return;
        if (!resolved) {
            [s->_remotePane showError:TermSFTPErrorText(error) path:path];
            return;
        }
        [client listDirectory:resolved completion:^(NSArray<TermSFTPEntry *> *entries, NSError *listError) {
            TermSFTPTabController *s2 = weakSelf;
            if (!s2 || gen != s2->_remoteGen)
                return;
            if (entries)
                [s2->_remotePane showEntries:entries path:resolved];
            else
                [s2->_remotePane showError:TermSFTPErrorText(listError) path:resolved];
            [s2 updateButtons];
        }];
    }];
}

- (void)navigateLocal:(NSString *)text
{
    NSString *path = text.stringByExpandingTildeInPath.stringByStandardizingPath;
    NSUInteger gen = ++_localGen;
    [_localPane showLoadingPath:path];
    __weak TermSFTPTabController *weakSelf = self;
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        NSError *error = nil;
        NSArray<TermSFTPEntry *> *entries = TermSFTPListLocal([NSURL fileURLWithPath:path isDirectory:YES], &error);
        dispatch_async(dispatch_get_main_queue(), ^{
            TermSFTPTabController *s = weakSelf;
            if (!s || gen != s->_localGen)
                return;
            if (entries)
                [s->_localPane showEntries:entries path:path];
            else
                [s->_localPane showError:TermSFTPErrorText(error) path:path];
            [s updateButtons];
        });
    });
}

- (void)openRemoteLink:(TermSFTPEntry *)entry
{
    NSString *path = _remotePane.path ? TermSFTPJoinListedPath(_remotePane.path, entry.name) : nil;
    if (!path || ![self ready])
        return;
    __weak TermSFTPTabController *weakSelf = self;
    [_client stat:path completion:^(TermSFTPEntry *target, NSError *error) {
        (void)error;
        if (target.kind == TermSFTPEntryFolder)
            [weakSelf navigateRemote:path];
    }];
}

- (void)openLocalLink:(TermSFTPEntry *)entry
{
    if (!_localPane.path)
        return;
    NSURL *url = [NSURL fileURLWithPath:[_localPane.path stringByAppendingPathComponent:entry.name]];
    NSURL *target = url.URLByResolvingSymlinksInPath;
    NSNumber *dir = nil;
    [target getResourceValue:&dir forKey:NSURLIsDirectoryKey error:NULL];
    if (dir.boolValue)
        [self navigateLocal:target.path];
}

- (void)toggleHidden:(NSButton *)sender
{
    BOOL on = sender.state == NSControlStateValueOn;
    [_defaults setBool:on forKey:kShowHidden];
    _localPane.showHidden = on;
    _remotePane.showHidden = on;
}

#pragma mark - Transfers

- (void)updateButtons
{
    BOOL ready = [self ready];
    BOOL up = ready && _remotePane.path && _localPane.selectedEntries.count > 0;
    BOOL down = ready && _localPane.path && _remotePane.selectedEntries.count > 0;
    if (_uploadButton.enabled != up)
        _uploadButton.enabled = up;
    if (_downloadButton.enabled != down)
        _downloadButton.enabled = down;
}

- (void)transferChanged:(nullable TermSFTPTransfer *)t
{
    if (t)
        [_list refreshTransfer:t];
    else
        [_list setTransfers:_transfers.transfers];
}

/// One alert per batch when any top-level name exists at the destination: Replace (files replaced,
/// folders merged), Skip (those are not queued) or Cancel. done gets the names to leave out, or nil
/// for Cancel.
- (void)resolveConflicts:(NSArray<NSString *> *)conflicts folder:(NSString *)folder
                    done:(void (^)(NSSet<NSString *> *_Nullable skip))done
{
    if (conflicts.count == 0) {
        done([NSSet set]);
        return;
    }
    NSAlert *alert = [[NSAlert alloc] init];
    alert.messageText = [NSString stringWithFormat:NSLocalizedString(@"term.sftp.conflict.title", nil),
                         folder.lastPathComponent.length ? folder.lastPathComponent : folder];
    alert.informativeText = NSLocalizedString(@"term.sftp.conflict.message", nil);
    [alert addButtonWithTitle:NSLocalizedString(@"term.sftp.conflict.replace", nil)];
    [alert addButtonWithTitle:NSLocalizedString(@"term.sftp.conflict.skip", nil)];
    [alert addButtonWithTitle:NSLocalizedString(@"term.ssh.cancel", nil)];
    void (^handler)(NSModalResponse) = ^(NSModalResponse response) {
        if (response == NSAlertFirstButtonReturn)
            done([NSSet set]);
        else if (response == NSAlertSecondButtonReturn)
            done([NSSet setWithArray:conflicts]);
        else
            done(nil);
    };
    NSWindow *window = _view.window;
    if (window)
        [alert beginSheetModalForWindow:window completionHandler:handler];
    else
        handler([alert runModal]);
}

- (void)refreshAfter:(TermSFTPTransfer *)t
{
    __weak TermSFTPTabController *weakSelf = self;
    t.onFinish = ^(TermSFTPTransfer *done) {
        TermSFTPTabController *s = weakSelf;
        if (!s)
            return;
        if (done.upload && [done.destinationFolder isEqualToString:s->_remotePane.path])
            [s navigateRemote:done.destinationFolder];
        else if (!done.upload && [done.destinationFolder isEqualToString:s->_localPane.path])
            [s navigateLocal:done.destinationFolder];
    };
}

- (void)uploadURLs:(NSArray<NSURL *> *)urls
{
    NSString *folder = _remotePane.path;
    if (!folder || ![self ready] || urls.count == 0)
        return;
    if (!_remotePane.listed) {   // loading or failed: existing items unknown, never replace them unasked
        NSBeep();
        return;
    }
    NSMutableArray<NSString *> *names = [NSMutableArray array];
    for (NSURL *u in urls)
        [names addObject:u.lastPathComponent];
    NSArray<NSString *> *existing = [_remotePane.allEntries valueForKey:@"name"];
    __weak TermSFTPTabController *weakSelf = self;
    [self resolveConflicts:TermSFTPConflictingNames(names, existing) folder:folder done:^(NSSet<NSString *> *skip) {
        TermSFTPTabController *s = weakSelf;
        if (!s || !skip)
            return;
        for (NSURL *u in urls)
            if (![skip containsObject:u.lastPathComponent])
                [s refreshAfter:[s->_transfers uploadItemAtURL:u toRemoteFolder:folder]];
    }];
}

- (void)downloadEntries:(NSArray<TermSFTPEntry *> *)entries from:(NSString *)remoteFolder
{
    NSString *folder = _localPane.path;
    if (!folder || ![self ready] || entries.count == 0)
        return;
    NSMutableArray<NSString *> *conflicts = [NSMutableArray array];
    for (TermSFTPEntry *e in entries) {
        struct stat st;
        if (lstat([folder stringByAppendingPathComponent:e.name].fileSystemRepresentation, &st) == 0)
            [conflicts addObject:e.name];
    }
    __weak TermSFTPTabController *weakSelf = self;
    [self resolveConflicts:conflicts folder:folder done:^(NSSet<NSString *> *skip) {
        TermSFTPTabController *s = weakSelf;
        if (!s || !skip)
            return;
        for (TermSFTPEntry *e in entries) {
            if ([skip containsObject:e.name])
                continue;
            NSURL *dest = [NSURL fileURLWithPath:[folder stringByAppendingPathComponent:e.name]];
            [s refreshAfter:[s->_transfers downloadEntry:e fromRemoteFolder:remoteFolder toLocalURL:dest]];
        }
    }];
}

/// Remote -> Finder: downloads straight to the promised destination; the promise completes when
/// the transfer ends (nil when Done).
- (void)promiseEntry:(TermSFTPEntry *)entry folder:(NSString *)folder destination:(NSURL *)destination
                done:(void (^)(NSError *_Nullable error))done
{
    NSError *cancelled = [NSError errorWithDomain:NSCocoaErrorDomain code:NSUserCancelledError userInfo:nil];
    if (![self ready]) {
        done(TermSFTPMakeError(TermSFTPErrorDisconnected));
        return;
    }
    struct stat st;
    NSArray<NSString *> *conflicts = lstat(destination.fileSystemRepresentation, &st) == 0 ? @[ entry.name ] : @[];
    __weak TermSFTPTabController *weakSelf = self;
    [self resolveConflicts:conflicts folder:destination.URLByDeletingLastPathComponent.path
                      done:^(NSSet<NSString *> *skip) {
        TermSFTPTabController *s = weakSelf;
        if (!s || !skip || skip.count > 0 || ![s ready]) {
            done(cancelled);
            return;
        }
        TermSFTPTransfer *t = [s->_transfers downloadEntry:entry fromRemoteFolder:folder toLocalURL:destination];
        t.onFinish = ^(TermSFTPTransfer *finished) {
            if (finished.state == TermSFTPTransferDone)
                done(nil);
            else
                done(finished.error ?: cancelled);
            TermSFTPTabController *s2 = weakSelf;
            if (s2 && [finished.destinationFolder isEqualToString:s2->_localPane.path])
                [s2 navigateLocal:finished.destinationFolder];
        };
    }];
}

- (void)upload:(id)sender
{
    (void)sender;
    NSString *folder = _localPane.path;
    if (!folder)
        return;
    NSMutableArray<NSURL *> *urls = [NSMutableArray array];
    for (TermSFTPEntry *e in _localPane.selectedEntries)
        [urls addObject:[NSURL fileURLWithPath:[folder stringByAppendingPathComponent:e.name]]];
    [self uploadURLs:urls];
}

- (void)download:(id)sender
{
    (void)sender;
    if (_remotePane.path)
        [self downloadEntries:_remotePane.selectedEntries from:_remotePane.path];
}

@end
