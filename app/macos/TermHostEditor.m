// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import "TermHostEditor.h"

#import "TermVault.h"

#include <string.h>

static NSString *const kSecretPassword = @"password";
static NSString *const kSecretPassphrase = @"passphrase";

/// Copies s into a fixed field; NO when it does not fit.
static BOOL TermCopyField(char *dst, size_t size, NSString *s)
{
    const char *utf8 = s.UTF8String ?: "";
    if (strlen(utf8) >= size)
        return NO;
    strlcpy(dst, utf8, size);
    return YES;
}

static NSMutableArray<NSValue *> *TermHostList(TermVault *vault)
{
    return [vault.hosts mutableCopy] ?: [NSMutableArray array];
}

static BOOL TermSaveList(NSArray<NSValue *> *list, TermVault *vault, NSError **error)
{
    int n = (int)list.count;
    TermHost *buf = n ? calloc((size_t)n, sizeof(TermHost)) : NULL;
    if (n && !buf) {
        if (error)
            *error = [NSError errorWithDomain:TermVaultErrorDomain code:TermVaultErrorIO userInfo:nil];
        return NO;
    }
    for (int i = 0; i < n; i++)
        [list[(NSUInteger)i] getValue:&buf[i] size:sizeof(TermHost)];
    BOOL ok = [vault saveHosts:buf count:n error:error];
    free(buf);
    return ok;
}

@interface TermHostEditor () <NSTextFieldDelegate>
@end

@implementation TermHostEditor {
    TermVault *_vault;
    TermHost _original;
    BOOL _isNew;
    NSWindow *_sheet;
    NSTextField *_label, *_group, *_host, *_port, *_user, *_keyPath, *_secretLabel, *_keyLabel;
    NSSecureTextField *_secret;
    NSPopUpButton *_authPopup, *_jumpPopup;
    NSButton *_chooseKey, *_save;
    NSGridView *_grid;
    void (^_done)(BOOL, NSError *);
}

#pragma mark - Host list helpers

+ (BOOL)hostIsValid:(const TermHost *)h
{
    return h && term_host_valid(h);
}

+ (TermHost)duplicateOfHost:(const TermHost *)h
{
    TermHost copy = *h;
    strlcpy(copy.id, NSUUID.UUID.UUIDString.UTF8String, sizeof copy.id);
    NSString *base = h->label[0] ? @(h->label) : [NSString stringWithFormat:@"%s", h->host];
    NSString *label = [base stringByAppendingString:NSLocalizedString(@"term.ssh.copySuffix", nil)];
    if (!TermCopyField(copy.label, sizeof copy.label, label))
        strlcpy(copy.label, h->label, sizeof copy.label);   // too long: keep the original label
    return copy;
}

+ (BOOL)storeHost:(const TermHost *)h vault:(TermVault *)vault error:(NSError **)error
{
    NSMutableArray<NSValue *> *list = TermHostList(vault);
    NSValue *value = [NSValue valueWithBytes:h objCType:@encode(TermHost)];
    NSUInteger index = [list indexOfObjectPassingTest:^BOOL(NSValue *v, NSUInteger i, BOOL *stop) {
        (void)i; (void)stop;
        TermHost x;
        [v getValue:&x size:sizeof x];
        return strcmp(x.id, h->id) == 0;
    }];
    if (index == NSNotFound)
        [list addObject:value];
    else
        list[index] = value;
    return TermSaveList(list, vault, error);
}

+ (BOOL)deleteHostID:(NSString *)hostID vault:(TermVault *)vault error:(NSError **)error
{
    NSMutableArray<NSValue *> *list = [NSMutableArray array];
    for (NSValue *v in vault.hosts) {
        TermHost x;
        [v getValue:&x size:sizeof x];
        if ([@(x.id) isEqualToString:hostID])
            continue;
        if ([@(x.jump_id) isEqualToString:hostID])
            x.jump_id[0] = '\0';
        [list addObject:[NSValue valueWithBytes:&x objCType:@encode(TermHost)]];
    }
    if (!TermSaveList(list, vault, error))
        return NO;
    [vault deleteSecretsForHost:hostID];
    return YES;
}

#pragma mark - Sheet

- (NSString *)hostID
{
    return @(_original.id);
}

- (instancetype)initWithHost:(NSValue *)host vault:(TermVault *)vault
{
    if ((self = [super init])) {
        _vault = vault;
        _isNew = host == nil;
        memset(&_original, 0, sizeof _original);
        if (host)
            [host getValue:&_original size:sizeof _original];
        else {
            strlcpy(_original.id, NSUUID.UUID.UUIDString.UTF8String, sizeof _original.id);
            _original.port = 22;
            _original.auth = TERM_AUTH_PASSWORD;
        }
    }
    return self;
}

static NSTextField *TermField(const char *value)
{
    NSTextField *f = [NSTextField textFieldWithString:@(value)];
    [f.widthAnchor constraintGreaterThanOrEqualToConstant:240].active = YES;
    return f;
}

static NSTextField *TermLabel(NSString *key)
{
    NSTextField *l = [NSTextField labelWithString:NSLocalizedString(key, nil)];
    l.alignment = NSTextAlignmentRight;
    return l;
}

- (void)buildSheet
{
    _label = TermField(_original.label);
    _group = TermField(_original.group);
    _host = TermField(_original.host);
    _user = TermField(_original.user);
    _port = TermField("");
    NSNumberFormatter *portFormat = [[NSNumberFormatter alloc] init];
    portFormat.numberStyle = NSNumberFormatterNoStyle;
    portFormat.allowsFloats = NO;
    portFormat.minimum = @1;
    portFormat.maximum = @65535;
    _port.formatter = portFormat;
    _port.stringValue = [NSString stringWithFormat:@"%d", _original.port > 0 ? _original.port : 22];
    for (NSTextField *f in @[ _label, _group, _host, _user, _port ])
        f.delegate = self;

    _authPopup = [[NSPopUpButton alloc] initWithFrame:NSZeroRect pullsDown:NO];
    [_authPopup addItemsWithTitles:@[ NSLocalizedString(@"term.ssh.auth.password", nil),
                                      NSLocalizedString(@"term.ssh.auth.key", nil),
                                      NSLocalizedString(@"term.ssh.auth.agent", nil) ]];
    [_authPopup selectItemAtIndex:(NSInteger)_original.auth];
    _authPopup.target = self;
    _authPopup.action = @selector(authChanged:);

    _keyPath = TermField(_original.key_path);
    _keyPath.delegate = self;
    _chooseKey = [NSButton buttonWithTitle:NSLocalizedString(@"term.ssh.chooseKey", nil)
                                    target:self action:@selector(chooseKey:)];
    NSStackView *keyRow = [NSStackView stackViewWithViews:@[ _keyPath, _chooseKey ]];
    keyRow.spacing = 6;

    _secret = [[NSSecureTextField alloc] init];
    [_secret.widthAnchor constraintGreaterThanOrEqualToConstant:240].active = YES;
    _secretLabel = TermLabel(@"term.ssh.auth.password");
    _keyLabel = TermLabel(@"term.ssh.keyPath");

    _jumpPopup = [[NSPopUpButton alloc] initWithFrame:NSZeroRect pullsDown:NO];
    [_jumpPopup addItemWithTitle:NSLocalizedString(@"term.ssh.none", nil)];
    for (NSValue *v in _vault.hosts) {
        TermHost x;
        [v getValue:&x size:sizeof x];
        if (strcmp(x.id, _original.id) == 0)
            continue;
        [_jumpPopup addItemWithTitle:x.label[0] ? @(x.label) : @(x.host)];
        _jumpPopup.lastItem.representedObject = @(x.id);
        if (strcmp(x.id, _original.jump_id) == 0)
            [_jumpPopup selectItem:_jumpPopup.lastItem];
    }

    _grid = [NSGridView gridViewWithViews:@[
        @[ TermLabel(@"term.ssh.label"), _label ],
        @[ TermLabel(@"term.ssh.group"), _group ],
        @[ TermLabel(@"term.ssh.host"), _host ],
        @[ TermLabel(@"term.ssh.port"), _port ],
        @[ TermLabel(@"term.ssh.user"), _user ],
        @[ TermLabel(@"term.ssh.auth"), _authPopup ],
        @[ _keyLabel, keyRow ],
        @[ _secretLabel, _secret ],
        @[ TermLabel(@"term.ssh.jump"), _jumpPopup ],
    ]];
    _grid.rowSpacing = 8;
    _grid.columnSpacing = 8;
    [_grid columnAtIndex:0].xPlacement = NSGridCellPlacementTrailing;
    _grid.rowAlignment = NSGridRowAlignmentFirstBaseline;

    _save = [NSButton buttonWithTitle:NSLocalizedString(@"term.ssh.save", nil) target:self action:@selector(save:)];
    _save.keyEquivalent = @"\r";
    NSButton *cancel = [NSButton buttonWithTitle:NSLocalizedString(@"term.ssh.cancel", nil) target:self action:@selector(cancel:)];
    cancel.keyEquivalent = @"\033";
    NSView *spacer = [[NSView alloc] init];
    [spacer setContentHuggingPriority:1 forOrientation:NSLayoutConstraintOrientationHorizontal];
    NSStackView *buttons = [NSStackView stackViewWithViews:@[ spacer, cancel, _save ]];
    buttons.spacing = 8;

    NSStackView *root = [NSStackView stackViewWithViews:@[ _grid, buttons ]];
    root.orientation = NSUserInterfaceLayoutOrientationVertical;
    root.alignment = NSLayoutAttributeWidth;
    root.spacing = 16;
    root.edgeInsets = NSEdgeInsetsMake(20, 20, 20, 20);

    _sheet = [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, 440, 360)
                                         styleMask:NSWindowStyleMaskTitled backing:NSBackingStoreBuffered defer:YES];
    _sheet.title = NSLocalizedString(_isNew ? @"term.ssh.addHost" : @"term.ssh.edit", nil);
    _sheet.contentView = root;
    _sheet.initialFirstResponder = _isNew ? _host : _label;
    [self authChanged:nil];
}

- (void)beginSheetForWindow:(NSWindow *)window completion:(void (^)(BOOL, NSError *))done
{
    _done = [done copy];
    [self buildSheet];
    [window beginSheet:_sheet completionHandler:^(NSModalResponse response) {
        (void)response;
        self->_sheet = nil;   // breaks the self <-> block cycle once the sheet is gone
    }];
}

- (void)finish:(BOOL)saved error:(NSError *)error
{
    [_sheet.sheetParent endSheet:_sheet];
    if (_done)
        _done(saved, error);
    _done = nil;
}

#pragma mark - Editing

- (TermAuth)selectedAuth
{
    return (TermAuth)MIN(MAX(_authPopup.indexOfSelectedItem, 0), TERM_AUTH_AGENT);
}

/// Builds the host from the fields; NO when a field does not fit or the port is not a number.
- (BOOL)buildHost:(TermHost *)h
{
    *h = _original;
    NSString *portText = [_port.stringValue stringByReplacingOccurrencesOfString:@"," withString:@""];
    portText = [portText stringByReplacingOccurrencesOfString:@"." withString:@""];
    NSScanner *scan = [NSScanner scannerWithString:portText];
    int port = 0;
    if (![scan scanInt:&port] || !scan.atEnd)
        return NO;
    h->port = port;
    h->auth = [self selectedAuth];
    NSString *jump = _jumpPopup.selectedItem.representedObject ?: @"";
    NSString *keyPath = h->auth == TERM_AUTH_KEY ? _keyPath.stringValue : @"";
    return TermCopyField(h->label, sizeof h->label, _label.stringValue)
        && TermCopyField(h->group, sizeof h->group, _group.stringValue)
        && TermCopyField(h->host, sizeof h->host, _host.stringValue)
        && TermCopyField(h->user, sizeof h->user, _user.stringValue)
        && TermCopyField(h->key_path, sizeof h->key_path, keyPath)
        && TermCopyField(h->jump_id, sizeof h->jump_id, jump);
}

- (void)validate
{
    TermHost h;
    // ssh expands '%' tokens in paths, so the session refuses such a key path.
    BOOL percent = [self selectedAuth] == TERM_AUTH_KEY && [_keyPath.stringValue containsString:@"%"];
    _keyPath.toolTip = percent ? NSLocalizedString(@"term.ssh.keyPathPercent", nil) : nil;
    _save.enabled = !percent && [self buildHost:&h] && [TermHostEditor hostIsValid:&h];
}

- (void)controlTextDidChange:(NSNotification *)note
{
    (void)note;
    [self validate];
}

- (void)authChanged:(id)sender
{
    (void)sender;
    TermAuth auth = [self selectedAuth];
    BOOL key = auth == TERM_AUTH_KEY, agent = auth == TERM_AUTH_AGENT;
    [_grid rowAtIndex:6].hidden = !key;
    [_grid rowAtIndex:7].hidden = agent;
    _secretLabel.stringValue = NSLocalizedString(key ? @"term.ssh.passphrase" : @"term.ssh.auth.password", nil);
    [self validate];
}

- (void)chooseKey:(id)sender
{
    (void)sender;
    NSOpenPanel *panel = [NSOpenPanel openPanel];
    panel.canChooseFiles = YES;
    panel.canChooseDirectories = NO;
    panel.allowsMultipleSelection = NO;
    panel.showsHiddenFiles = YES;
    panel.directoryURL = [NSURL fileURLWithPath:[NSHomeDirectory() stringByAppendingPathComponent:@".ssh"] isDirectory:YES];
    [panel beginSheetModalForWindow:_sheet completionHandler:^(NSModalResponse result) {
        if (result != NSModalResponseOK || !panel.URL)
            return;
        self->_keyPath.stringValue = panel.URL.path;
        [self validate];
    }];
}

- (void)cancel:(id)sender
{
    (void)sender;
    [self finish:NO error:nil];
}

- (void)save:(id)sender
{
    (void)sender;
    TermHost h;
    if (![self buildHost:&h] || ![TermHostEditor hostIsValid:&h]) {
        NSBeep();
        return;
    }
    NSError *error = nil;
    if (![TermHostEditor storeHost:&h vault:_vault error:&error]) {
        [self finish:NO error:error];
        return;
    }
    NSString *hid = @(h.id);
    BOOL ok = YES;
    if (h.auth == TERM_AUTH_AGENT) {
        ok = [_vault deleteSecretsForHost:hid];
    } else {
        NSString *kind = h.auth == TERM_AUTH_KEY ? kSecretPassphrase : kSecretPassword;
        NSString *stale = h.auth == TERM_AUTH_KEY ? kSecretPassword : kSecretPassphrase;
        ok = [_vault setSecretData:nil forHost:hid kind:stale];   // the kind this auth no longer uses
        if (ok && _secret.stringValue.length > 0) {               // an empty field keeps the stored secret
            NSMutableData *d = TermSecretData(_secret.stringValue);
            ok = [_vault setSecretData:d forHost:hid kind:kind];
            TermWipeData(d);
        }
    }
    _secret.stringValue = @"";
    if (!ok) {
        [self finish:NO error:[NSError errorWithDomain:TermVaultErrorDomain
                                                  code:TermVaultErrorKeychainUnavailable userInfo:nil]];
        return;
    }
    [self finish:YES error:nil];
}

@end
