// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import "TermSSHTabController.h"

#import "TMTTheme.h"
#import "TermSSHPrompts.h"
#import "TermSSHSession.h"
#import "TermSidebar.h"
#import "TermVTView.h"
#import "TermVault.h"

#include <string.h>

enum { kExitDisconnected = 255 };

@implementation TermSSHTabController {
    TermHost _host;
    TermVault *_vault;
    TermSSHSession *_session;
    TermVTView *_vtView;
    NSView *_view, *_overlay;
    NSTextField *_overlayText;
    NSButton *_reconnect;
    BOOL _closed;
}

- (instancetype)initWithHost:(TermHost)host vault:(TermVault *)vault
{
    if ((self = [super init])) {
        _host = host;
        _vault = vault;
        _identifier = [@"ssh-" stringByAppendingString:NSUUID.UUID.UUIDString];
        _title = [TermSidebar titleForHost:[NSValue valueWithBytes:&host objCType:@encode(TermHost)]];
        [self buildView];
    }
    return self;
}

- (void)buildView
{
    _view = [[NSView alloc] init];
    _vtView = [[TermVTView alloc] initWithFrame:NSMakeRect(0, 0, 640, 400)];
    _vtView.translatesAutoresizingMaskIntoConstraints = NO;
    [_view addSubview:_vtView];

    _overlayText = TMTThemeLabel(@"", 14, NSFontWeightSemibold, NSColor.labelColor);
    _reconnect = [TMTButton primaryButtonWithTitle:NSLocalizedString(@"term.ssh.reconnect", nil)
                                            target:self action:@selector(reconnect:)];
    NSStackView *box = [NSStackView stackViewWithViews:@[ _overlayText, _reconnect ]];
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

    [NSLayoutConstraint activateConstraints:@[
        [_vtView.topAnchor constraintEqualToAnchor:_view.topAnchor],
        [_vtView.bottomAnchor constraintEqualToAnchor:_view.bottomAnchor],
        [_vtView.leadingAnchor constraintEqualToAnchor:_view.leadingAnchor],
        [_vtView.trailingAnchor constraintEqualToAnchor:_view.trailingAnchor],
        [_overlay.centerXAnchor constraintEqualToAnchor:_view.centerXAnchor],
        [_overlay.centerYAnchor constraintEqualToAnchor:_view.centerYAnchor],
    ]];
}

- (NSView *)focusView
{
    return _vtView;
}

- (void)setOptionAsMeta:(BOOL)on
{
    _optionAsMeta = on;
    _vtView.optionAsMeta = on;
}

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
    [_session terminate];
    _session = nil;
    _vtView.session = nil;
    _overlay.hidden = YES;

    // Re-read the host: it may have been edited or deleted since the tab opened. A locked vault
    // (e.g. after a failed reset) lists no hosts: say so instead of "host was deleted".
    if (!_vault.unlocked) {
        [self showOverlay:NSLocalizedString(@"term.ssh.vault.locked", nil)];
        return;
    }
    NSValue *current = [self hostWithID:_host.id];
    if (!current) {
        [self showOverlay:NSLocalizedString(@"term.ssh.hostMissing", nil)];
        return;
    }
    [current getValue:&_host size:sizeof _host];
    _title = [TermSidebar titleForHost:current];
    if (self.onTitleChanged)
        self.onTitleChanged(_title);
    NSValue *jump = nil;
    if (_host.jump_id[0]) {
        jump = [self hostWithID:_host.jump_id];
        if (!jump) {   // fail closed: never connect directly when a jump host was asked for
            [self showOverlay:NSLocalizedString(@"term.ssh.jumpMissing", nil)];
            return;
        }
    }

    TermSSHSession *session = [[TermSSHSession alloc] initWithHost:_host jump:jump vault:_vault];
    __weak TermSSHTabController *weakSelf = self;
    __weak TermSSHSession *weakSession = session;
    session.onExit = ^(int status) {
        TermSSHTabController *strong = weakSelf;
        if (strong && strong->_session == weakSession)
            [strong sessionExited:status];
    };
    session.promptUI = ^(NSString *prompt, TermAskpassKind kind, NSString *secretKind, TermSSHPromptReply reply) {
        [TermSSHPrompts presentPrompt:prompt kind:kind secretKind:secretKind
                               window:weakSelf.view.window reply:reply];
    };
    _session = session;

    [_view layoutSubtreeIfNeeded];
    int rows = _vtView.rows > 1 ? _vtView.rows : 24, cols = _vtView.cols > 1 ? _vtView.cols : 80;
    NSError *error = nil;
    if (![session startWithRows:rows cols:cols error:&error]) {
        _session = nil;
        if ([error.domain isEqualToString:TermSSHSessionErrorDomain] && error.code == TermSSHSessionErrorAppSupport)
            [self showOverlay:NSLocalizedString(@"term.ssh.appSupportFailed", nil)];
        else
            [self showOverlay:NSLocalizedString(@"term.ssh.startFailed", nil)];
        return;
    }
    _vtView.session = session;
    _vtView.optionAsMeta = _optionAsMeta;
    [_view.window makeFirstResponder:_vtView];
}

- (void)sessionExited:(int)status
{
    if (_closed)
        return;
    NSString *text;
    if (status == kExitDisconnected)
        text = NSLocalizedString(@"term.ssh.disconnected", nil);
    else if (status < 0)
        text = NSLocalizedString(@"term.ssh.ended", nil);
    else
        text = [NSString stringWithFormat:NSLocalizedString(@"term.ssh.endedCode", nil), status];
    [self showOverlay:text];
}

- (void)showOverlay:(NSString *)text
{
    _overlayText.stringValue = text;
    _overlay.hidden = NO;
}

- (void)reconnect:(id)sender
{
    (void)sender;
    [self connect];
}

- (void)terminate
{
    _closed = YES;
    [_session terminate];
    _vtView.session = nil;
    _session = nil;
}

@end
