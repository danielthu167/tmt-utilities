// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import "TermController.h"

#import "TMTTheme.h"
#import "TermConsoleView.h"
#import "TermPlotView.h"
#import "TermSession.h"
#import "TermHostEditor.h"
#import "TermSFTPTabController.h"
#import "TermSSHTabController.h"
#import "TermSidebar.h"
#import "TermTabStrip.h"
#import "TermVault.h"

#include <errno.h>
#include <time.h>

#include "term_config.h"
#include "term_hex.h"
#include "term_history.h"
#include "term_lines.h"
#include "term_serial.h"

static NSString *const kLastPort = @"term.lastPort";
static NSString *const kConfig = @"term.config";
static NSString *const kViewMode = @"term.viewMode";
static NSString *const kTimestamps = @"term.timestamps";
static NSString *const kEcho = @"term.echo";
static NSString *const kEol = @"term.eol";
static NSString *const kMacros = @"term.macros";
static NSString *const kHistory = @"term.history";
static NSString *const kAutoReconnect = @"term.autoReconnect";
static NSString *const kOptionAsMeta = @"term.ssh.optionAsMeta";
static NSString *const kSerialTab = @"serial";

static NSString *const kMacroTitle = @"title";
static NSString *const kMacroPayload = @"payload";
static NSString *const kMacroHex = @"hex";

enum {
    kMaxPorts = 64,
    kMaxMacros = 8,
    kEolNone = 3,          // line-ending popup index after LF, CR, CR+LF (TermEol order)
    kSendMax = 4096,       // hex payload bytes per send
};
static const CGFloat kPlotHeight = 160;

static void on_plot_line(void *ctx, const unsigned char *line, size_t len, int truncated);

@interface TermController () <NSTextFieldDelegate>
@end

@implementation TermController {
    NSUserDefaults *_defaults;
    TermSession *_session;
    TermSerialConfig _config;
    TermHistory _history;
    NSMutableArray<NSString *> *_historyList;   // persisted copy of _history, oldest first
    TermLines _plotLines;

    NSStackView *_view;
    NSTextField *_statusLabel, *_sendError;
    NSPopUpButton *_portPopup, *_dataPopup, *_parityPopup, *_stopPopup, *_flowPopup, *_eolPopup, *_sendModePopup;
    NSComboBox *_baudCombo;
    NSButton *_connectButton, *_autoReconnectBox, *_dtrBox, *_rtsBox;
    NSButton *_timestampsBox, *_echoBox, *_plotButton, *_pauseBox, *_logButton, *_addMacroButton;
    NSSegmentedControl *_viewModeControl;
    TermConsoleView *_console;
    TermPlotView *_plot;
    NSLayoutConstraint *_plotHeight;
    NSTextField *_sendField;
    NSStackView *_macroBar;

    // Window layout: sidebar | tab strip + tabless tab view.
    NSSplitView *_root;
    TermSidebar *_sidebar;
    TermTabStrip *_tabStrip;
    NSTabView *_tabView;
    NSButton *_touchIDBox, *_optionMetaBox;
    NSMutableDictionary<NSString *, TermSSHTabController *> *_sshTabs;
    NSMutableDictionary<NSString *, TermSFTPTabController *> *_sftpTabs;
    TermVault *_vault;
    TermHostEditor *_editor;   // held while its sheet is up
    NSMutableArray<dispatch_block_t> *_pendingVaultBlocks;   // non-nil while an unlock is in flight
}

- (instancetype)initWithDefaults:(NSUserDefaults *)defaults
{
    if ((self = [super init])) {
        _defaults = defaults;
        [_defaults registerDefaults:@{ kEcho: @YES, kAutoReconnect: @YES, kEol: @(TERM_EOL_LF) }];
        [self loadConfig];
        term_history_init(&_history);
        _historyList = [NSMutableArray array];
        for (id item in [_defaults arrayForKey:kHistory] ?: @[])
            if ([item isKindOfClass:NSString.class])
                [self rememberHistory:item];
        term_lines_init(&_plotLines);
        _sshTabs = [NSMutableDictionary dictionary];
        _sftpTabs = [NSMutableDictionary dictionary];
        NSString *bid = NSBundle.mainBundle.bundleIdentifier;
        if (bid.length) {
            NSURL *support = [[NSFileManager.defaultManager URLsForDirectory:NSApplicationSupportDirectory
                                                                   inDomains:NSUserDomainMask].firstObject
                URLByAppendingPathComponent:bid isDirectory:YES];
            _vault = [[TermVault alloc] initWithBundleID:bid supportDir:support defaults:defaults];
        }

        _session = [[TermSession alloc] init];
        _session.autoReconnect = [_defaults boolForKey:kAutoReconnect];
        __weak TermController *weakSelf = self;
        _session.onData = ^(const unsigned char *bytes, size_t n, uint64_t ns) { [weakSelf received:bytes length:n at:ns]; };
        _session.onStateChange = ^(TermSessionState state) { [weakSelf sessionStateChanged:state]; };
        _session.onPortsChanged = ^{ [weakSelf reloadPorts]; };
    }
    return self;
}

- (BOOL)isBusy
{
    TermSessionState state = _session.state;
    return state == TermSessionStateOpen || state == TermSessionStateWaiting || _sshTabs.count > 0
        || _sftpTabs.count > 0;
}

- (void)handleQuit
{
    [_session stopLog];
    [_session close];
    for (TermSSHTabController *tab in _sshTabs.allValues)
        [tab terminate];
    for (TermSFTPTabController *tab in _sftpTabs.allValues)
        [tab terminate];   // cancels transfers and removes their temp files first
    [_sidebar stopWatching];
}

#pragma mark - Settings

- (void)loadConfig
{
    term_config_default(&_config);
    NSDictionary *d = [_defaults dictionaryForKey:kConfig];
    if (!d)
        return;
    TermSerialConfig c = {
        .baud = [d[@"baud"] unsignedLongValue],
        .data_bits = [d[@"dataBits"] intValue],
        .parity = (TermParity)[d[@"parity"] intValue],
        .stop_bits = [d[@"stopBits"] intValue],
        .flow = (TermFlow)[d[@"flow"] intValue],
    };
    if (term_config_valid(&c) && c.parity <= TERM_PARITY_EVEN && c.flow <= TERM_FLOW_XONXOFF)
        _config = c;
}

- (void)saveConfig
{
    [_defaults setObject:@{
        @"baud": @(_config.baud), @"dataBits": @(_config.data_bits), @"parity": @(_config.parity),
        @"stopBits": @(_config.stop_bits), @"flow": @(_config.flow),
    } forKey:kConfig];
}

- (void)applyConfig:(TermSerialConfig)config
{
    if (!term_config_valid(&config)) {
        NSBeep();
        [self refreshControls];
        return;
    }
    _config = config;
    [self saveConfig];
    [_session applyConfig:config];
    [self refreshStatus];
}

#pragma mark - Settings section

- (NSString *)sectionTitle
{
    return NSLocalizedString(@"window.section.term", nil);
}

- (NSImage *)sectionIcon
{
    return [NSImage imageWithSystemSymbolName:@"terminal" accessibilityDescription:nil];
}

- (BOOL)sectionFillsWidth
{
    return YES;
}

- (BOOL)sectionFillsHeight
{
    return YES;
}

static NSPopUpButton *TermPopup(NSArray<NSString *> *titles, id target, SEL action)
{
    NSPopUpButton *popup = [[NSPopUpButton alloc] initWithFrame:NSZeroRect pullsDown:NO];
    [popup addItemsWithTitles:titles];
    popup.target = target;
    popup.action = action;
    return popup;
}

static NSButton *TermCheckbox(NSString *key, id target, SEL action)
{
    NSButton *box = [NSButton checkboxWithTitle:NSLocalizedString(key, nil) target:target action:action];
    TMTThemeTint(box);
    return box;
}

static NSStackView *TermRow(NSArray<NSView *> *views)
{
    NSStackView *row = [NSStackView stackViewWithViews:views];
    row.orientation = NSUserInterfaceLayoutOrientationHorizontal;
    row.spacing = 10;
    return row;
}

static NSView *TermSpacer(void)
{
    NSView *spacer = [[NSView alloc] init];
    [spacer setContentHuggingPriority:1 forOrientation:NSLayoutConstraintOrientationHorizontal];
    return spacer;
}

#pragma mark - Layout: sidebar and tabs

- (NSView *)sectionView
{
    if (_root)
        return _root;
    __weak TermController *weakSelf = self;

    _sidebar = [[TermSidebar alloc] initWithFrame:NSMakeRect(0, 0, 220, 400)];
    _sidebar.onExpandSSH = ^{ [weakSelf withVault:^{ [weakSelf revealHosts]; }]; };
    _sidebar.onOpenHost = ^(NSValue *host) { [weakSelf withVault:^{ [weakSelf openHost:host]; }]; };
    _sidebar.onOpenSFTP = ^(NSValue *host) { [weakSelf withVault:^{ [weakSelf openSFTP:host]; }]; };
    _sidebar.onOpenPort = ^(NSString *path, NSString *name) { [weakSelf openPort:path name:name]; };
    _sidebar.onAddHost = ^{ [weakSelf withVault:^{ [weakSelf editHost:nil]; }]; };
    _sidebar.onEditHost = ^(NSValue *host) { [weakSelf withVault:^{ [weakSelf editHost:host]; }]; };
    _sidebar.onDuplicateHost = ^(NSValue *host) { [weakSelf withVault:^{ [weakSelf duplicateHost:host]; }]; };
    _sidebar.onDeleteHost = ^(NSValue *host) { [weakSelf withVault:^{ [weakSelf confirmDeleteHost:host]; }]; };
    _touchIDBox = TermCheckbox(@"term.ssh.touchID", self, @selector(toggleTouchID:));
    _optionMetaBox = TermCheckbox(@"term.ssh.optionAsMeta", self, @selector(toggleOptionAsMeta:));
    [_sidebar setFooterViews:@[ _touchIDBox, _optionMetaBox ]];
    [_sidebar.widthAnchor constraintGreaterThanOrEqualToConstant:180].active = YES;
    NSLayoutConstraint *width = [_sidebar.widthAnchor constraintEqualToConstant:220];
    width.priority = NSLayoutPriorityDefaultLow;
    width.active = YES;

    _tabStrip = [[TermTabStrip alloc] initWithFrame:NSZeroRect];
    _tabStrip.translatesAutoresizingMaskIntoConstraints = NO;
    _tabStrip.onSelect = ^(NSString *identifier) { [weakSelf selectTab:identifier]; };
    _tabStrip.onClose = ^(NSString *identifier) { [weakSelf closeTab:identifier]; };
    _tabView = [[NSTabView alloc] init];
    _tabView.tabViewType = NSNoTabsNoBorder;
    _tabView.translatesAutoresizingMaskIntoConstraints = NO;
    NSView *content = [[NSView alloc] initWithFrame:NSMakeRect(0, 0, 600, 400)];
    [content addSubview:_tabStrip];
    [content addSubview:_tabView];
    [NSLayoutConstraint activateConstraints:@[
        [_tabStrip.topAnchor constraintEqualToAnchor:content.topAnchor],
        [_tabStrip.leadingAnchor constraintEqualToAnchor:content.leadingAnchor constant:10],
        [_tabStrip.trailingAnchor constraintEqualToAnchor:content.trailingAnchor],
        [_tabView.topAnchor constraintEqualToAnchor:_tabStrip.bottomAnchor constant:8],
        [_tabView.leadingAnchor constraintEqualToAnchor:content.leadingAnchor constant:10],
        [_tabView.trailingAnchor constraintEqualToAnchor:content.trailingAnchor],
        [_tabView.bottomAnchor constraintEqualToAnchor:content.bottomAnchor],
    ]];

    _root = [[NSSplitView alloc] init];
    _root.vertical = YES;
    _root.dividerStyle = NSSplitViewDividerStyleThin;
    _root.translatesAutoresizingMaskIntoConstraints = NO;
    [_root addArrangedSubview:_sidebar];
    [_root addArrangedSubview:content];
    [_root setHoldingPriority:NSLayoutPriorityDefaultLow + 10 forSubviewAtIndex:0];
    [_root setHoldingPriority:NSLayoutPriorityDefaultLow forSubviewAtIndex:1];

    [self refreshSSHSettings];
    [self openPort:nil name:nil];   // the serial tab is open by default, as before
    return _root;
}

/// Wraps view so it fills a tab item.
static NSTabViewItem *TermTabItem(NSString *identifier, NSView *view)
{
    NSView *box = [[NSView alloc] init];
    view.translatesAutoresizingMaskIntoConstraints = NO;
    [box addSubview:view];
    [NSLayoutConstraint activateConstraints:@[
        [view.topAnchor constraintEqualToAnchor:box.topAnchor],
        [view.bottomAnchor constraintEqualToAnchor:box.bottomAnchor],
        [view.leadingAnchor constraintEqualToAnchor:box.leadingAnchor],
        [view.trailingAnchor constraintEqualToAnchor:box.trailingAnchor],
    ]];
    NSTabViewItem *item = [[NSTabViewItem alloc] initWithIdentifier:identifier];
    item.view = box;
    return item;
}

- (void)addTab:(NSString *)identifier title:(NSString *)title view:(NSView *)view
{
    [_tabView addTabViewItem:TermTabItem(identifier, view)];
    [_tabStrip addTabWithTitle:title identifier:identifier];
    [self selectTab:identifier];
}

- (void)selectTab:(NSString *)identifier
{
    NSInteger index = [_tabView indexOfTabViewItemWithIdentifier:identifier];
    if (index == NSNotFound)
        return;
    [_tabView selectTabViewItemAtIndex:index];
    [_tabStrip selectTabWithIdentifier:identifier];
    NSView *focus = [identifier isEqualToString:kSerialTab]
        ? _sendField : (_sshTabs[identifier].focusView ?: _sftpTabs[identifier].focusView);
    if (focus)
        [_root.window makeFirstResponder:focus];
}

- (void)closeTab:(NSString *)identifier
{
    TermSFTPTabController *sftp = _sftpTabs[identifier];
    if (!sftp.hasActiveTransfers) {
        [self removeTab:identifier];
        return;
    }
    NSAlert *alert = [[NSAlert alloc] init];
    alert.messageText = NSLocalizedString(@"term.sftp.closeConfirm.title", nil);
    alert.informativeText = NSLocalizedString(@"term.sftp.closeConfirm.message", nil);
    [alert addButtonWithTitle:NSLocalizedString(@"term.ssh.closeTab", nil)];
    [alert addButtonWithTitle:NSLocalizedString(@"term.ssh.cancel", nil)];
    __weak TermController *weakSelf = self;
    [self presentAlert:alert completion:^(NSModalResponse response) {
        if (response == NSAlertFirstButtonReturn)
            [weakSelf removeTab:identifier];
    }];
}

- (void)removeTab:(NSString *)identifier
{
    if ([identifier isEqualToString:kSerialTab]) {
        [_session stopLog];
        [_session close];
    } else if (_sftpTabs[identifier]) {
        [_sftpTabs[identifier] terminate];
        [_sftpTabs removeObjectForKey:identifier];
    } else {
        [_sshTabs[identifier] terminate];
        [_sshTabs removeObjectForKey:identifier];
    }
    NSInteger index = [_tabView indexOfTabViewItemWithIdentifier:identifier];
    if (index != NSNotFound)
        [_tabView removeTabViewItem:[_tabView tabViewItemAtIndex:index]];
    [_tabStrip removeTabWithIdentifier:identifier];
    NSTabViewItem *next = _tabView.numberOfTabViewItems > 0 ? [_tabView tabViewItemAtIndex:_tabView.numberOfTabViewItems - 1] : nil;
    if (next)
        [self selectTab:next.identifier];
}

/// Serial: one tab for the serial terminal (its state is shared). A port double-click picks that
/// port in it when it is not connected, and focuses it. path nil opens the tab only.
- (void)openPort:(nullable NSString *)path name:(nullable NSString *)name
{
    if ([_tabView indexOfTabViewItemWithIdentifier:kSerialTab] == NSNotFound)
        [self addTab:kSerialTab title:NSLocalizedString(@"term.ssh.group.serial", nil) view:[self serialTabView]];
    BOOL connected = _session.state == TermSessionStateOpen || _session.state == TermSessionStateWaiting;
    if (path && !connected) {
        NSInteger index = [_portPopup indexOfItemWithRepresentedObject:path];
        if (index >= 0)
            [_portPopup selectItemAtIndex:index];
        [_tabStrip setTitle:name ?: path.lastPathComponent forIdentifier:kSerialTab];
        [self refreshStatus];
    }
    [self selectTab:kSerialTab];
}

#pragma mark - SSH

/// Runs block once the vault is unlocked. Calls made while an unlock is in flight are queued and
/// run in order on success; on failure they are dropped and one alert is shown.
- (void)withVault:(dispatch_block_t)block
{
    if (!_vault) {
        NSAlert *alert = [NSAlert new];
        alert.messageText = NSLocalizedString(@"term.ssh.appSupportFailed", nil);
        [self presentAlert:alert completion:nil];
        return;
    }
    if (_vault.unlocked) {
        block();
        return;
    }
    if (_pendingVaultBlocks) {
        [_pendingVaultBlocks addObject:[block copy]];
        return;
    }
    _pendingVaultBlocks = [NSMutableArray arrayWithObject:[block copy]];
    [_vault unlockWithReason:NSLocalizedString(@"term.ssh.unlockReason", nil) completion:^(NSError *error) {
        NSArray<dispatch_block_t> *blocks = self->_pendingVaultBlocks;
        self->_pendingVaultBlocks = nil;
        if (error) {
            // One retry block that runs every queued call, so "Start empty vault" drains them all.
            [self handleVaultError:error retry:^{
                for (dispatch_block_t b in blocks)
                    b();
            }];
            return;
        }
        [self reloadHosts];
        for (dispatch_block_t b in blocks)
            b();
    }];
}

/// Sheet on the Term window, or app-modal when the section is not in a window.
- (void)presentAlert:(NSAlert *)alert completion:(void (^_Nullable)(NSModalResponse response))done
{
    NSWindow *window = _root.window;
    if (window) {
        [alert beginSheetModalForWindow:window completionHandler:done];
        return;
    }
    NSModalResponse response = [alert runModal];
    if (done)
        done(response);
}

- (void)handleVaultError:(NSError *)error retry:(nullable dispatch_block_t)block
{
    BOOL vaultError = [error.domain isEqualToString:TermVaultErrorDomain];
    if (vaultError && error.code == TermVaultErrorCancelled)
        return;
    NSAlert *alert = [[NSAlert alloc] init];
    alert.messageText = NSLocalizedString(@"term.ssh.vault.title", nil);
    NSString *text = nil;
    switch (vaultError ? error.code : 0) {
    case TermVaultErrorKeyMissing: text = NSLocalizedString(@"term.ssh.vault.keyMissing", nil); break;
    case TermVaultErrorKeychainUnavailable: text = NSLocalizedString(@"term.ssh.vault.keychain", nil); break;
    case TermVaultErrorAuthUnavailable: text = NSLocalizedString(@"term.ssh.vault.auth", nil); break;
    case TermVaultErrorLocked: text = NSLocalizedString(@"term.ssh.vault.locked", nil); break;
    default:
        text = [NSString stringWithFormat:NSLocalizedString(@"term.ssh.vault.failed", nil), (long)error.code];
        break;
    }
    alert.informativeText = text;
    BOOL keyMissing = vaultError && error.code == TermVaultErrorKeyMissing;
    if (keyMissing) {
        [alert addButtonWithTitle:NSLocalizedString(@"term.ssh.vault.startEmpty", nil)];
        [alert addButtonWithTitle:NSLocalizedString(@"term.ssh.cancel", nil)];
    } else {
        [alert addButtonWithTitle:NSLocalizedString(@"term.ssh.ok", nil)];
    }
    [self presentAlert:alert completion:^(NSModalResponse response) {
        if (!keyMissing || response != NSAlertFirstButtonReturn)
            return;
        NSError *resetError = nil;
        if (![self->_vault resetVault:&resetError]) {
            [self showError:resetError];
            return;
        }
        [self withVault:block ?: ^{}];
    }];
}

- (void)showError:(nullable NSError *)error
{
    if ([error.domain isEqualToString:TermVaultErrorDomain] && error.code != TermVaultErrorIO) {
        [self handleVaultError:error retry:nil];
        return;
    }
    NSAlert *alert = [[NSAlert alloc] init];
    alert.messageText = NSLocalizedString(@"term.ssh.vault.title", nil);
    alert.informativeText = error
        ? [NSString stringWithFormat:NSLocalizedString(@"term.ssh.vault.failed", nil), (long)error.code]
        : NSLocalizedString(@"term.ssh.vault.failedGeneric", nil);
    [self presentAlert:alert completion:nil];
}

- (void)reloadHosts
{
    [_sidebar setHosts:_vault.unlocked ? _vault.hosts : nil];
}

- (void)revealHosts
{
    [self reloadHosts];
    [_sidebar expandSSH];
}

- (void)openHost:(NSValue *)value
{
    TermHost host;
    [value getValue:&host size:sizeof host];
    TermSSHTabController *tab = [[TermSSHTabController alloc] initWithHost:host vault:_vault];
    tab.optionAsMeta = [_defaults boolForKey:kOptionAsMeta];
    NSString *identifier = tab.identifier;
    __weak TermTabStrip *strip = _tabStrip;
    tab.onTitleChanged = ^(NSString *title) { [strip setTitle:title forIdentifier:identifier]; };
    _sshTabs[identifier] = tab;
    [self addTab:identifier title:tab.title view:tab.view];
    [tab connect];
}

- (void)openSFTP:(NSValue *)value
{
    TermHost host;
    [value getValue:&host size:sizeof host];
    TermSFTPTabController *tab = [[TermSFTPTabController alloc] initWithHost:host vault:_vault defaults:_defaults];
    NSString *identifier = tab.identifier;
    __weak TermTabStrip *strip = _tabStrip;
    tab.onTitleChanged = ^(NSString *title) { [strip setTitle:title forIdentifier:identifier]; };
    _sftpTabs[identifier] = tab;
    [self addTab:identifier title:tab.title view:tab.view];
    [tab connect];
}

- (void)editHost:(nullable NSValue *)host
{
    if (_editor)
        return;
    NSWindow *window = _root.window;
    if (!window) {
        NSBeep();
        return;
    }
    _editor = [[TermHostEditor alloc] initWithHost:host vault:_vault];
    NSString *hostID = _editor.hostID;
    [_editor beginSheetForWindow:window completion:^(BOOL saved, NSError *error) {
        self->_editor = nil;
        [self revealHosts];   // the host list may have been saved even when a secret failed
        if (saved)
            [self->_sidebar selectHostID:hostID];
        if (error)
            [self showError:error];
    }];
}

- (void)duplicateHost:(NSValue *)value
{
    TermHost host;
    [value getValue:&host size:sizeof host];
    TermHost copy = [TermHostEditor duplicateOfHost:&host];
    NSError *error = nil;
    BOOL ok = [TermHostEditor storeHost:&copy vault:_vault error:&error];
    [self reloadHosts];
    if (ok)
        [_sidebar selectHostID:@(copy.id)];
    else
        [self showError:error];
}

- (void)confirmDeleteHost:(NSValue *)value
{
    TermHost host;
    [value getValue:&host size:sizeof host];
    NSString *hostID = @(host.id);
    NSAlert *alert = [[NSAlert alloc] init];
    alert.alertStyle = NSAlertStyleWarning;
    alert.messageText = [NSString stringWithFormat:NSLocalizedString(@"term.ssh.deleteConfirm.title", nil),
                                                   [TermSidebar titleForHost:value]];
    alert.informativeText = NSLocalizedString(@"term.ssh.deleteConfirm.message", nil);
    [alert addButtonWithTitle:NSLocalizedString(@"term.ssh.delete", nil)];
    [alert addButtonWithTitle:NSLocalizedString(@"term.ssh.cancel", nil)];
    alert.buttons.firstObject.hasDestructiveAction = YES;
    [self presentAlert:alert completion:^(NSModalResponse response) {
        if (response != NSAlertFirstButtonReturn)
            return;
        NSError *error = nil;
        if (![TermHostEditor deleteHostID:hostID vault:self->_vault error:&error])
            [self showError:error];
        [self reloadHosts];
    }];
}

- (void)refreshSSHSettings
{
    _touchIDBox.state = _vault.requiresUserPresence ? NSControlStateValueOn : NSControlStateValueOff;
    _optionMetaBox.state = [_defaults boolForKey:kOptionAsMeta] ? NSControlStateValueOn : NSControlStateValueOff;
}

- (void)toggleTouchID:(NSButton *)sender
{
    BOOL on = sender.state == NSControlStateValueOn;
    [self refreshSSHSettings];   // shows the stored value until the vault is unlocked
    [self withVault:^{
        self->_vault.requiresUserPresence = on;
        [self refreshSSHSettings];
    }];
}

- (void)toggleOptionAsMeta:(NSButton *)sender
{
    BOOL on = sender.state == NSControlStateValueOn;
    [_defaults setBool:on forKey:kOptionAsMeta];
    for (TermSSHTabController *tab in _sshTabs.allValues)
        tab.optionAsMeta = on;
}

#pragma mark - Serial tab

/// The serial terminal UI, shown as the (single) serial tab.
- (NSView *)serialTabView
{
    if (_view)
        return _view;
    _view = TMTSectionStack();
    _view.spacing = 10;
    _view.alignment = NSLayoutAttributeWidth;
    [_view setHuggingPriority:1 forOrientation:NSLayoutConstraintOrientationVertical];

    _statusLabel = TMTThemeLabel(@"", 12, NSFontWeightMedium, TMTTheme.accent);
    TMTStackAddFullWidth(_view, TMTThemeSectionHeader(@"terminal", NSLocalizedString(@"window.section.term", nil), _statusLabel));

    // Connection: port, connect, line settings.
    _portPopup = TermPopup(@[], self, @selector(selectPort:));
    _connectButton = [TMTButton primaryButtonWithTitle:NSLocalizedString(@"term.connect", nil)
                                                target:self action:@selector(toggleConnect:)];
    _autoReconnectBox = TermCheckbox(@"term.autoReconnect", self, @selector(toggleAutoReconnect:));

    _baudCombo = [[NSComboBox alloc] init];
    for (size_t i = 0; i < TERM_BAUD_PRESET_COUNT; i++)
        [_baudCombo addItemWithObjectValue:[NSString stringWithFormat:@"%lu", term_baud_preset(i)]];
    _baudCombo.numberOfVisibleItems = TERM_BAUD_PRESET_COUNT;
    _baudCombo.target = self;
    _baudCombo.action = @selector(changeBaud:);
    [_baudCombo.widthAnchor constraintEqualToConstant:100].active = YES;
    _dataPopup = TermPopup(@[ @"5", @"6", @"7", @"8" ], self, @selector(changeLineSettings:));
    _parityPopup = TermPopup(@[ NSLocalizedString(@"term.parity.none", nil), NSLocalizedString(@"term.parity.odd", nil),
                                NSLocalizedString(@"term.parity.even", nil) ], self, @selector(changeLineSettings:));
    _stopPopup = TermPopup(@[ @"1", @"2" ], self, @selector(changeLineSettings:));
    _flowPopup = TermPopup(@[ NSLocalizedString(@"term.flow.none", nil), NSLocalizedString(@"term.flow.rtscts", nil),
                              NSLocalizedString(@"term.flow.xonxoff", nil) ], self, @selector(changeLineSettings:));
    _dtrBox = TermCheckbox(@"term.dtr", self, @selector(toggleLines:));
    _rtsBox = TermCheckbox(@"term.rts", self, @selector(toggleLines:));
    _dtrBox.state = _rtsBox.state = NSControlStateValueOn;

    TMTStackAddFullWidth(_view, TMTThemeCard(@[
        TermRow(@[ TMTThemeRow(NSLocalizedString(@"term.port", nil), _portPopup), _connectButton, _autoReconnectBox, TermSpacer() ]),
        TermRow(@[ TMTThemeRow(NSLocalizedString(@"term.baud", nil), _baudCombo),
                   TMTThemeRow(NSLocalizedString(@"term.dataBits", nil), _dataPopup),
                   TMTThemeRow(NSLocalizedString(@"term.parity", nil), _parityPopup), TermSpacer() ]),
        TermRow(@[ TMTThemeRow(NSLocalizedString(@"term.stopBits", nil), _stopPopup),
                   TMTThemeRow(NSLocalizedString(@"term.flow", nil), _flowPopup), _dtrBox, _rtsBox, TermSpacer() ]),
    ]));

    // View options.
    _viewModeControl = [NSSegmentedControl segmentedControlWithLabels:@[
        NSLocalizedString(@"term.view.ascii", nil), NSLocalizedString(@"term.view.hex", nil),
        NSLocalizedString(@"term.view.mixed", nil) ] trackingMode:NSSegmentSwitchTrackingSelectOne
                                                              target:self action:@selector(selectViewMode:)];
    _timestampsBox = TermCheckbox(@"term.timestamps", self, @selector(toggleTimestamps:));
    _echoBox = TermCheckbox(@"term.echo", self, @selector(toggleEcho:));
    _eolPopup = TermPopup(@[ NSLocalizedString(@"term.eol.lf", nil), NSLocalizedString(@"term.eol.cr", nil),
                             NSLocalizedString(@"term.eol.crlf", nil), NSLocalizedString(@"term.eol.none", nil) ],
                          self, @selector(selectEol:));
    NSButton *clear = [TMTButton ghostButtonWithTitle:NSLocalizedString(@"term.clear", nil) target:self action:@selector(clear:)];
    _logButton = [TMTButton ghostButtonWithTitle:NSLocalizedString(@"term.log", nil) target:self action:@selector(toggleLog:)];
    _plotButton = TermCheckbox(@"term.plot", self, @selector(togglePlot:));
    _pauseBox = TermCheckbox(@"term.plot.pause", self, @selector(togglePause:));
    TMTStackAddFullWidth(_view, TermRow(@[ _viewModeControl, _timestampsBox, _echoBox,
                                           TMTThemeRow(NSLocalizedString(@"term.eol", nil), _eolPopup), TermSpacer(),
                                           _plotButton, _pauseBox, clear, _logButton ]));

    // Output.
    _console = [[TermConsoleView alloc] initWithFrame:NSMakeRect(0, 0, 400, 200)];
    [_console setContentHuggingPriority:1 forOrientation:NSLayoutConstraintOrientationVertical];
    [_console setContentCompressionResistancePriority:NSLayoutPriorityDefaultLow forOrientation:NSLayoutConstraintOrientationVertical];
    [_console.heightAnchor constraintGreaterThanOrEqualToConstant:120].active = YES;
    TMTStackAddFullWidth(_view, _console);
    _plot = [[TermPlotView alloc] initWithFrame:NSMakeRect(0, 0, 400, kPlotHeight)];
    _plotHeight = [_plot.heightAnchor constraintEqualToConstant:kPlotHeight];
    _plotHeight.active = YES;
    TMTStackAddFullWidth(_view, _plot);

    // Send box and macros.
    _sendModePopup = TermPopup(@[ NSLocalizedString(@"term.send.text", nil), NSLocalizedString(@"term.send.hex", nil) ],
                               nil, NULL);
    _sendField = [[NSTextField alloc] init];
    _sendField.placeholderString = NSLocalizedString(@"term.send.placeholder", nil);
    _sendField.font = [NSFont monospacedSystemFontOfSize:12 weight:NSFontWeightRegular];
    _sendField.delegate = self;
    [_sendField setContentHuggingPriority:1 forOrientation:NSLayoutConstraintOrientationHorizontal];
    _sendError = TMTThemeLabel(@"", 12, NSFontWeightRegular, NSColor.systemRedColor);
    NSButton *send = [TMTButton primaryButtonWithTitle:NSLocalizedString(@"term.send", nil) target:self action:@selector(send:)];
    TMTStackAddFullWidth(_view, TermRow(@[ _sendModePopup, _sendField, _sendError, send ]));

    _macroBar = TermRow(@[]);
    _macroBar.spacing = 6;
    TMTStackAddFullWidth(_view, _macroBar);

    [self rebuildMacros];
    [self reloadPorts];
    [self refreshSection];
    return _view;
}

- (void)refreshSection
{
    [self refreshControls];
    [self refreshStatus];
    [self refreshSSHSettings];
}

- (void)refreshControls
{
    if (!_view)
        return;   // section not built yet
    _baudCombo.stringValue = [NSString stringWithFormat:@"%lu", _config.baud];
    [_dataPopup selectItemWithTitle:[NSString stringWithFormat:@"%d", _config.data_bits]];
    [_parityPopup selectItemAtIndex:_config.parity];
    [_stopPopup selectItemWithTitle:[NSString stringWithFormat:@"%d", _config.stop_bits]];
    [_flowPopup selectItemAtIndex:_config.flow];
    _autoReconnectBox.state = [_defaults boolForKey:kAutoReconnect] ? NSControlStateValueOn : NSControlStateValueOff;

    TermViewMode mode = (TermViewMode)MIN(MAX([_defaults integerForKey:kViewMode], 0), TermViewModeMixed);
    _viewModeControl.selectedSegment = mode;
    _console.mode = mode;
    _console.timestamps = [_defaults boolForKey:kTimestamps];
    _timestampsBox.state = _console.timestamps ? NSControlStateValueOn : NSControlStateValueOff;
    _echoBox.state = [_defaults boolForKey:kEcho] ? NSControlStateValueOn : NSControlStateValueOff;
    [_eolPopup selectItemAtIndex:MIN(MAX([_defaults integerForKey:kEol], 0), kEolNone)];

    BOOL plotShown = _plotButton.state == NSControlStateValueOn;
    _plot.hidden = !plotShown;
    _pauseBox.enabled = plotShown;
    TMTThemeTint(_pauseBox);
    _logButton.title = NSLocalizedString(_session.logging ? @"term.log.stop" : @"term.log", nil);
    _addMacroButton.enabled = [self macros].count < kMaxMacros;
}

#pragma mark - Ports and connection

- (void)reloadPorts
{
    if (!_portPopup)
        return;
    NSString *selected = _portPopup.selectedItem.representedObject ?: _session.path ?: [_defaults stringForKey:kLastPort];
    TermPortInfo ports[kMaxPorts];
    int count = term_serial_list(ports, kMaxPorts);
    [_portPopup removeAllItems];
    for (int i = 0; i < count; i++) {
        [_portPopup addItemWithTitle:@(ports[i].name)];
        _portPopup.lastItem.representedObject = @(ports[i].path);
        _portPopup.lastItem.toolTip = @(ports[i].path);
    }
    if (count <= 0) {
        [_portPopup addItemWithTitle:NSLocalizedString(@"term.port.none", nil)];
        _portPopup.lastItem.enabled = NO;
    }
    NSInteger index = selected ? [_portPopup indexOfItemWithRepresentedObject:selected] : -1;
    if (index >= 0)
        [_portPopup selectItemAtIndex:index];
    [self refreshStatus];
}

- (void)selectPort:(NSPopUpButton *)sender
{
    (void)sender;
    [self refreshStatus];
}

- (void)toggleConnect:(id)sender
{
    (void)sender;
    if (_session.state == TermSessionStateOpen || _session.state == TermSessionStateWaiting) {
        [_session close];
        return;
    }
    NSString *path = _portPopup.selectedItem.representedObject;
    if (!path) {
        NSBeep();
        return;
    }
    [_defaults setObject:path forKey:kLastPort];
    [_session openPath:path config:_config error:NULL];
    [self refreshStatus];
}

- (void)sessionStateChanged:(TermSessionState)state
{
    if (state == TermSessionStateOpen) {
        [_console markOpenAtMonotonicNs:clock_gettime_nsec_np(CLOCK_UPTIME_RAW)];
        term_lines_init(&_plotLines);
    }
    [self refreshStatus];
}

- (void)refreshStatus
{
    if (!_view)
        return;
    TermSessionState state = _session.state;
    BOOL connected = state == TermSessionStateOpen || state == TermSessionStateWaiting;
    _connectButton.title = NSLocalizedString(connected ? @"term.disconnect" : @"term.connect", nil);
    _connectButton.enabled = connected || _portPopup.selectedItem.representedObject != nil;
    _portPopup.enabled = !connected;

    NSString *name = _session.path.lastPathComponent;
    if ([name hasPrefix:@"cu."])
        name = [name substringFromIndex:3];
    char summary[64] = "";
    term_config_summary(&_config, summary, sizeof summary);
    switch (state) {
    case TermSessionStateOpen:
        _statusLabel.stringValue = [NSString stringWithFormat:NSLocalizedString(@"term.state.open", nil), name, @(summary)];
        break;
    case TermSessionStateWaiting:
        _statusLabel.stringValue = [NSString stringWithFormat:NSLocalizedString(@"term.state.waiting", nil), name];
        break;
    case TermSessionStateError:
        _statusLabel.stringValue = _session.lastError == EBUSY
            ? [NSString stringWithFormat:NSLocalizedString(@"term.state.busy", nil), name]
            : [NSString stringWithFormat:NSLocalizedString(@"term.state.error", nil), name, _session.lastError];
        break;
    case TermSessionStateClosed:
        _statusLabel.stringValue = [NSString stringWithFormat:NSLocalizedString(@"term.state.closed", nil), @(summary)];
        break;
    }
}

- (void)toggleAutoReconnect:(NSButton *)sender
{
    BOOL on = sender.state == NSControlStateValueOn;
    [_defaults setBool:on forKey:kAutoReconnect];
    _session.autoReconnect = on;
}

- (void)changeBaud:(NSComboBox *)sender
{
    TermSerialConfig c = _config;
    long long baud = sender.stringValue.longLongValue;
    c.baud = baud > 0 ? (unsigned long)baud : 0;
    if (c.baud != _config.baud)
        [self applyConfig:c];
}

- (void)changeLineSettings:(id)sender
{
    (void)sender;
    TermSerialConfig c = _config;
    c.data_bits = _dataPopup.titleOfSelectedItem.intValue;
    c.parity = (TermParity)_parityPopup.indexOfSelectedItem;
    c.stop_bits = _stopPopup.titleOfSelectedItem.intValue;
    c.flow = (TermFlow)_flowPopup.indexOfSelectedItem;
    [self applyConfig:c];
}

- (void)toggleLines:(NSButton *)sender
{
    int on = sender.state == NSControlStateValueOn;
    if (sender == _dtrBox)
        [_session setDTR:on RTS:-1];
    else
        [_session setDTR:-1 RTS:on];
}

#pragma mark - Output

- (void)received:(const unsigned char *)bytes length:(size_t)n at:(uint64_t)ns
{
    [_console appendReceived:bytes length:n monotonicNs:ns];
    if (!_plot.hidden)
        term_lines_feed(&_plotLines, bytes, n, on_plot_line, (__bridge void *)_plot);
}

static void on_plot_line(void *ctx, const unsigned char *line, size_t len, int truncated)
{
    if (!truncated)
        [(__bridge TermPlotView *)ctx addLine:line length:len];
}

- (void)selectViewMode:(NSSegmentedControl *)sender
{
    [_defaults setInteger:sender.selectedSegment forKey:kViewMode];
    _console.mode = (TermViewMode)sender.selectedSegment;
}

- (void)toggleTimestamps:(NSButton *)sender
{
    [_defaults setBool:sender.state == NSControlStateValueOn forKey:kTimestamps];
    _console.timestamps = sender.state == NSControlStateValueOn;
}

- (void)toggleEcho:(NSButton *)sender
{
    [_defaults setBool:sender.state == NSControlStateValueOn forKey:kEcho];
}

- (void)selectEol:(NSPopUpButton *)sender
{
    [_defaults setInteger:sender.indexOfSelectedItem forKey:kEol];
}

- (void)clear:(id)sender
{
    (void)sender;
    [_console clear];
    [_plot clear];
}

- (void)togglePlot:(NSButton *)sender
{
    (void)sender;
    term_lines_init(&_plotLines);
    [self refreshControls];
}

- (void)togglePause:(NSButton *)sender
{
    _plot.paused = sender.state == NSControlStateValueOn;
}

- (void)toggleLog:(id)sender
{
    (void)sender;
    if (_session.logging) {
        [_session stopLog];
        [self refreshControls];
        return;
    }
    NSSavePanel *panel = [NSSavePanel savePanel];
    NSDateFormatter *format = [[NSDateFormatter alloc] init];
    format.locale = [NSLocale localeWithLocaleIdentifier:@"en_US_POSIX"];
    format.dateFormat = @"yyyyMMdd-HHmmss";
    panel.nameFieldStringValue = [NSString stringWithFormat:@"term-%@.log", [format stringFromDate:[NSDate date]]];
    [panel beginSheetModalForWindow:_view.window completionHandler:^(NSModalResponse result) {
        if (result != NSModalResponseOK || !panel.URL)
            return;
        NSError *error = nil;
        if (![self->_session startLogToURL:panel.URL error:&error] && error)
            [[NSAlert alertWithError:error] beginSheetModalForWindow:self->_view.window completionHandler:nil];
        [self refreshControls];
    }];
}

#pragma mark - Sending

/// Text gets the chosen line ending; hex is sent as parsed. Returns NO for invalid hex.
- (BOOL)sendPayload:(NSString *)payload hex:(BOOL)hex
{
    NSMutableData *data;
    if (hex) {
        unsigned char bytes[kSendMax];
        int n = term_hex_parse(payload.UTF8String, bytes, sizeof bytes);
        if (n < 0)
            return NO;
        data = [NSMutableData dataWithBytes:bytes length:(NSUInteger)n];
    } else {
        data = [[payload dataUsingEncoding:NSUTF8StringEncoding] mutableCopy];
        NSInteger eol = [_defaults integerForKey:kEol];
        if (eol >= TERM_EOL_LF && eol <= TERM_EOL_CRLF) {
            const char *end = term_eol_bytes((TermEol)eol);
            [data appendBytes:end length:strlen(end)];
        }
    }
    if (data.length == 0 || _session.state != TermSessionStateOpen) {
        NSBeep();
        return YES;
    }
    [_session send:data];
    if ([_defaults boolForKey:kEcho])
        [_console appendSent:data];
    return YES;
}

- (void)send:(id)sender
{
    (void)sender;
    NSString *text = _sendField.stringValue;
    BOOL hex = _sendModePopup.indexOfSelectedItem == 1;
    if (![self sendPayload:text hex:hex]) {
        _sendError.stringValue = NSLocalizedString(@"term.send.badHex", nil);
        return;
    }
    _sendError.stringValue = @"";
    [self rememberHistory:text];
    [_defaults setObject:_historyList forKey:kHistory];
    _sendField.stringValue = @"";
}

- (void)rememberHistory:(NSString *)line
{
    if (line.length == 0 || [line isEqualToString:_historyList.lastObject])
        return;
    term_history_push(&_history, line.UTF8String);
    [_historyList addObject:line];
    if (_historyList.count > TERM_HISTORY_MAX)
        [_historyList removeObjectAtIndex:0];
}

- (BOOL)control:(NSControl *)control textView:(NSTextView *)textView doCommandBySelector:(SEL)command
{
    (void)textView;
    if (control != _sendField)
        return NO;
    if (command == @selector(insertNewline:)) {
        [self send:nil];
        return YES;
    }
    const char *line = NULL;
    if (command == @selector(moveUp:))
        line = term_history_prev(&_history);
    else if (command == @selector(moveDown:))
        line = term_history_next(&_history);
    else
        return NO;
    if (line)
        _sendField.stringValue = @(line);
    return YES;
}

#pragma mark - Macros

- (NSArray<NSDictionary *> *)macros
{
    NSMutableArray *valid = [NSMutableArray array];
    for (id m in [_defaults arrayForKey:kMacros] ?: @[])
        if ([m isKindOfClass:NSDictionary.class] && [m[kMacroTitle] isKindOfClass:NSString.class]
            && [m[kMacroPayload] isKindOfClass:NSString.class])
            [valid addObject:m];
    return valid;
}

- (void)rebuildMacros
{
    for (NSView *v in _macroBar.arrangedSubviews.copy)
        [_macroBar removeArrangedSubview:v], [v removeFromSuperview];
    NSArray<NSDictionary *> *macros = [self macros];
    for (NSUInteger i = 0; i < macros.count; i++) {
        NSButton *button = [TMTButton ghostButtonWithTitle:macros[i][kMacroTitle] target:self action:@selector(runMacro:)];
        button.tag = (NSInteger)i;
        button.toolTip = macros[i][kMacroPayload];
        NSMenu *menu = [[NSMenu alloc] init];
        NSMenuItem *edit = [menu addItemWithTitle:NSLocalizedString(@"term.macro.edit", nil) action:@selector(editMacro:) keyEquivalent:@""];
        NSMenuItem *remove = [menu addItemWithTitle:NSLocalizedString(@"term.macro.delete", nil) action:@selector(deleteMacro:) keyEquivalent:@""];
        edit.target = remove.target = self;
        edit.tag = remove.tag = (NSInteger)i;
        button.menu = menu;
        [_macroBar addArrangedSubview:button];
    }
    _addMacroButton = [TMTButton ghostButtonWithTitle:NSLocalizedString(@"term.macro.add", nil) target:self action:@selector(addMacro:)];
    _addMacroButton.enabled = macros.count < kMaxMacros;
    [_macroBar addArrangedSubview:_addMacroButton];
    [_macroBar addArrangedSubview:TermSpacer()];
}

- (void)runMacro:(NSButton *)sender
{
    NSArray<NSDictionary *> *macros = [self macros];
    if (sender.tag < 0 || (NSUInteger)sender.tag >= macros.count)
        return;
    NSDictionary *m = macros[(NSUInteger)sender.tag];
    if (![self sendPayload:m[kMacroPayload] hex:[m[kMacroHex] boolValue]])
        _sendError.stringValue = NSLocalizedString(@"term.send.badHex", nil);
}

- (void)addMacro:(id)sender
{
    (void)sender;
    [self editMacroAtIndex:-1];
}

- (void)editMacro:(NSMenuItem *)sender
{
    [self editMacroAtIndex:sender.tag];
}

- (void)deleteMacro:(NSMenuItem *)sender
{
    NSMutableArray *macros = [[self macros] mutableCopy];
    if (sender.tag < 0 || (NSUInteger)sender.tag >= macros.count)
        return;
    [macros removeObjectAtIndex:(NSUInteger)sender.tag];
    [_defaults setObject:macros forKey:kMacros];
    [self rebuildMacros];
}

/// Title, payload and a hex switch in a sheet; index -1 adds a macro.
- (void)editMacroAtIndex:(NSInteger)index
{
    NSArray<NSDictionary *> *macros = [self macros];
    NSDictionary *current = index >= 0 && (NSUInteger)index < macros.count ? macros[(NSUInteger)index] : nil;
    if (!current && macros.count >= kMaxMacros)
        return;

    NSTextField *title = [NSTextField textFieldWithString:current[kMacroTitle] ?: @""];
    title.placeholderString = NSLocalizedString(@"term.macro.title", nil);
    NSTextField *payload = [NSTextField textFieldWithString:current[kMacroPayload] ?: @""];
    payload.placeholderString = NSLocalizedString(@"term.macro.payload", nil);
    payload.font = [NSFont monospacedSystemFontOfSize:12 weight:NSFontWeightRegular];
    NSButton *hex = [NSButton checkboxWithTitle:NSLocalizedString(@"term.macro.hex", nil) target:nil action:NULL];
    hex.state = [current[kMacroHex] boolValue] ? NSControlStateValueOn : NSControlStateValueOff;
    NSStackView *fields = [NSStackView stackViewWithViews:@[ title, payload, hex ]];
    fields.orientation = NSUserInterfaceLayoutOrientationVertical;
    fields.alignment = NSLayoutAttributeLeading;
    fields.frame = NSMakeRect(0, 0, 300, 84);
    [title.widthAnchor constraintEqualToConstant:300].active = YES;
    [payload.widthAnchor constraintEqualToConstant:300].active = YES;

    NSAlert *alert = [[NSAlert alloc] init];
    alert.messageText = NSLocalizedString(current ? @"term.macro.edit" : @"term.macro.add", nil);
    alert.accessoryView = fields;
    [alert addButtonWithTitle:NSLocalizedString(@"term.macro.save", nil)];
    [alert addButtonWithTitle:NSLocalizedString(@"term.macro.cancel", nil)];
    alert.window.initialFirstResponder = title;
    [alert beginSheetModalForWindow:_view.window completionHandler:^(NSModalResponse response) {
        if (response != NSAlertFirstButtonReturn || title.stringValue.length == 0)
            return;
        BOOL isHex = hex.state == NSControlStateValueOn;
        unsigned char probe[kSendMax];
        if (isHex && term_hex_parse(payload.stringValue.UTF8String, probe, sizeof probe) < 0) {
            NSBeep();
            return;
        }
        NSMutableArray *list = [[self macros] mutableCopy];
        NSDictionary *m = @{ kMacroTitle: title.stringValue, kMacroPayload: payload.stringValue, kMacroHex: @(isHex) };
        if (current)
            list[(NSUInteger)index] = m;
        else
            [list addObject:m];
        [self->_defaults setObject:list forKey:kMacros];
        [self rebuildMacros];
    }];
}

@end
