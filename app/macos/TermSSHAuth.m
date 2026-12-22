// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import "TermSSHAuth.h"

#import "TermSSHSession.h"
#import "TermVault.h"

#include <stdlib.h>
#include <string.h>

static const int64_t kSaveDelayNs = 5 * NSEC_PER_SEC;  // no repeat prompt for this long = secret accepted

char **TermSSHMakeCVec(NSArray<NSString *> *items)
{
    char **v = calloc(items.count + 1, sizeof *v);
    if (!v)
        return NULL;
    for (NSUInteger i = 0; i < items.count; i++) {
        v[i] = strdup(items[i].UTF8String ?: "");
        if (!v[i]) {
            for (NSUInteger j = 0; j < i; j++)
                free(v[j]);
            free(v);
            return NULL;
        }
    }
    return v;
}

void TermSSHFreeCVec(char **v)
{
    if (!v)
        return;
    for (char **p = v; *p; p++)
        free(*p);
    free(v);
}

static NSError *auth_error(NSInteger code, NSError *underlying)
{
    return [NSError errorWithDomain:TermSSHSessionErrorDomain code:code
                           userInfo:underlying ? @{NSUnderlyingErrorKey: underlying} : nil];
}

@implementation TermSSHAuth {
    TermHost _host;
    TermVault *_vault;
    TermAskpass *_askpass;
    BOOL _ended;                   // invalidated or ssh exited: no more prompts, no more saves
    BOOL _vaultTried[2];           // [0] password, [1] passphrase: the vault answers only once each
    // A secret the user asked to save, held until ssh accepts it (no repeat prompt for 5 s, or a
    // clean exit), so a wrong password is never stored. Held in a wipeable buffer; the holder
    // (this object) wipes its own copy on drop.
    NSMutableData *_pendingSecret;
    NSString *_pendingKind;
    NSUInteger _pendingGen;
    NSMutableSet<NSString *> *_committedKinds;   // kinds saved to the vault by this auth
}

- (instancetype)initWithHost:(TermHost)host vault:(TermVault *)vault
{
    if ((self = [super init])) {
        _host = host;
        _vault = vault;
        _helperPath = [[NSBundle.mainBundle.executablePath stringByDeletingLastPathComponent]
            stringByAppendingPathComponent:@"tmt-term-askpass"] ?: @"";
    }
    return self;
}

- (void)dealloc
{
    [self invalidate];
}

#ifdef TERM_SSH_TESTING
- (NSMutableData *)testPendingSecret
{
    return _pendingSecret;
}
#endif

- (NSArray<NSString *> *)environmentWithBase:(NSArray<NSString *> *)base error:(NSError **)error
{
    NSString *helper = self.helperPath;
    if (!helper.length || ![NSFileManager.defaultManager isExecutableFileAtPath:helper]) {
        if (error)
            *error = auth_error(TermSSHSessionErrorAskpassMissing, nil);
        return nil;
    }
    NSError *askErr = nil;
    TermAskpass *askpass = [[TermAskpass alloc] initWithError:&askErr];
    if (!askpass) {
        if (error)
            *error = auth_error(TermSSHSessionErrorAskpass, askErr);
        return nil;
    }
    [_askpass invalidate];
    _askpass.onPrompt = nil;
    _askpass = askpass;
    __weak TermSSHAuth *weakSelf = self;
    askpass.onPrompt = ^(NSString *prompt, TermAskpassKind kind, void (^reply)(NSMutableData *)) {
        TermSSHAuth *strongSelf = weakSelf;
        if (!strongSelf) {
            reply(nil);
            return;
        }
        [strongSelf handlePrompt:prompt kind:kind reply:reply];
    };

    NSMutableArray *e = [NSMutableArray arrayWithArray:base];
    [e addObjectsFromArray:@[
        [@"SSH_ASKPASS=" stringByAppendingString:helper], @"SSH_ASKPASS_REQUIRE=force",
        @"DISPLAY=:0",   // needed only for OpenSSH < 8.4, which ignores SSH_ASKPASS without it
        [@"TMT_ASKPASS_SOCK=" stringByAppendingString:askpass.socketPath],
        [@"TMT_ASKPASS_TOKEN=" stringByAppendingString:askpass.token],
    ]];
    NSDictionary *procEnv = NSProcessInfo.processInfo.environment;
    for (NSString *key in @[@"HOME", @"USER", @"LOGNAME", @"SSH_AUTH_SOCK"]) {
        NSString *v = procEnv[key];
        if (v.length)
            [e addObject:[NSString stringWithFormat:@"%@=%@", key, v]];
    }
    return e;
}

- (void)handlePrompt:(NSString *)prompt kind:(TermAskpassKind)kind reply:(void (^)(NSMutableData *))reply
{
    if (_ended) {
        reply(nil);
        return;
    }
    // Only ssh's own prompts for this host map to a vault secret; a jump host's prompt or
    // server-worded text is never auto-filled and never saved.
    NSString *secretKind = kind == TermAskpassKindSecret
        ? TermSSHSecretKindForPrompt(prompt, &_host, NSUserName()) : nil;
    if (secretKind) {
        int slot = [secretKind isEqualToString:@"passphrase"] ? 1 : 0;
        if ([_pendingKind isEqualToString:secretKind])
            [self dropPendingSecret];   // asked again: the secret to save was wrong
        if ([_committedKinds containsObject:secretKind]) {
            // Saved earlier by this auth but asked again: the stored secret is wrong.
            [_committedKinds removeObject:secretKind];
            NSString *hid = @(_host.id);
            if (hid.length)
                [_vault setSecretData:nil forHost:hid kind:secretKind];
        }
        NSString *hostID = @(_host.id);
        if (!_vaultTried[slot] && _vault && hostID.length) {
            _vaultTried[slot] = YES;
            NSMutableData *stored = [_vault secretDataForHost:hostID kind:secretKind];
            if (stored) {
                reply(stored);
                return;
            }
        }
        _vaultTried[slot] = YES;   // a second ask means the stored secret was wrong
    }
    if (!self.promptUI) {
        reply(nil);
        return;
    }
    __weak TermSSHAuth *weakSelf = self;
    self.promptUI(prompt, kind, secretKind, ^(NSMutableData *answer, BOOL save) {
        if (kind == TermAskpassKindHostKey) {
            // Normalize to the literal "yes" ssh expects, whatever promptUI returned for a
            // non-nil answer (TermSSHPrompts already sends "yes"; this keeps any promptUI safe).
            BOOL yes = answer != nil;
            TermWipeData(answer);
            answer = yes ? TermSecretData(@"yes") : nil;
        }
        if (answer && save && secretKind)
            [weakSelf holdSecret:[answer mutableCopy] kind:secretKind];
        reply(answer);
    });
}

/// Keeps a secret to save until ssh has accepted it. Main queue. Takes ownership of secret.
- (void)holdSecret:(NSMutableData *)secret kind:(NSString *)kind
{
    [self dropPendingSecret];
    if (_ended) {
        TermWipeData(secret);
        return;
    }
    _pendingSecret = secret;
    _pendingKind = [kind copy];
    NSUInteger gen = ++_pendingGen;
    __weak TermSSHAuth *weakSelf = self;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, kSaveDelayNs), dispatch_get_main_queue(), ^{
        TermSSHAuth *s = weakSelf;
        if (s && s->_pendingGen == gen)
            [s commitPendingSecret];
    });
}

- (void)commitPendingSecret
{
    if (_ended)
        return;
    NSString *hostID = @(_host.id);
    if (_pendingSecret && _vault && hostID.length
        && [_vault setSecretData:_pendingSecret forHost:hostID kind:_pendingKind]) {
        if (!_committedKinds)
            _committedKinds = [NSMutableSet set];
        [_committedKinds addObject:_pendingKind];
    }
    [self dropPendingSecret];
}

- (void)dropPendingSecret
{
    TermWipeData(_pendingSecret);
    _pendingSecret = nil;
    _pendingKind = nil;
    _pendingGen++;
}

- (void)sshExitedWithStatus:(int)status
{
    if (_ended)
        return;
    if (status != 255)
        [self commitPendingSecret];
    [self invalidate];
}

- (void)invalidate
{
    _ended = YES;
    [self dropPendingSecret];
    [_askpass invalidate];
    _askpass.onPrompt = nil;
    _askpass = nil;
}

@end
