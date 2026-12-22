// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import "TermSSHSession.h"

#import "TermSSHAuth.h"
#import "TermVault.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>

#include "term_pty.h"

NSErrorDomain const TermSSHSessionErrorDomain = @"TermSSHSessionErrorDomain";

enum {
    kReadSize = 65536,
    kDrainBudget = 262144,   // bytes parsed per turn before other work on the queue gets a chance
    kScrollback = 10000,
    kReplyMax = 256,
};
static const int64_t kFrameNs = 16 * NSEC_PER_MSEC;   // <= 60 screen-change callbacks per second
static const int64_t kExitRetryNs = 50 * NSEC_PER_MSEC;

static char kQueueKey;   // marks _queue, so terminate/dealloc never dispatch_sync onto it from it

/// The pty lives in a box so the exit source can still reap the child after the session is gone.
@interface TermSSHPtyBox : NSObject {
@public
    TermPty pty;
}
@end
@implementation TermSSHPtyBox
@end

static int clamp_dim(int v)
{
    return v < 1 ? 1 : (v > VT_SCREEN_MAX_DIM ? VT_SCREEN_MAX_DIM : v);
}

@implementation TermSSHSession {
    TermHost _host;
    BOOL _hasJump;
    TermHost _jump;
    TermVault *_vault;
    TermSSHAuth *_auth;            // askpass socket, vault answers, save-after-success (main queue)
    BOOL _started, _terminated;
#ifdef TERM_SSH_TESTING
    NSString *_testPath;
    NSArray<NSString *> *_testArgv;
#endif

    dispatch_queue_t _queue;
    // Queue-only state.
    TermSSHPtyBox *_box;
    VtScreen *_screen;
    unsigned char *_readBuf;
    dispatch_source_t _readSource, _writeSource, _procSource;
    BOOL _writeResumed;
    NSMutableData *_outPending;
    BOOL _changeScheduled;
    BOOL _exitReported;
}

- (instancetype)initCommon
{
    if ((self = [super init])) {
        _queue = dispatch_queue_create("term.ssh", DISPATCH_QUEUE_SERIAL);
        dispatch_queue_set_specific(_queue, &kQueueKey, (__bridge void *)self, NULL);
        _box = [TermSSHPtyBox new];
        _box->pty.fd = -1;
        _box->pty.pid = -1;
        _box->pty.status = -1;
        _outPending = [NSMutableData data];
    }
    return self;
}

/// (Re)creates the auth for the current host and vault; its prompts go to self.promptUI.
- (void)makeAuth
{
    [_auth invalidate];
    _auth = [[TermSSHAuth alloc] initWithHost:_host vault:_vault];
    __weak TermSSHSession *weakSelf = self;
    _auth.promptUI = ^(NSString *prompt, TermAskpassKind kind, NSString *secretKind, TermSSHPromptReply reply) {
        TermSSHSession *s = weakSelf;
        if (!s.promptUI) {
            reply(nil, NO);
            return;
        }
        s.promptUI(prompt, kind, secretKind, reply);
    };
}

- (instancetype)initWithHost:(TermHost)host jump:(NSValue *)jump vault:(TermVault *)vault
{
    if ((self = [self initCommon])) {
        _host = host;
        _vault = vault;
        if (jump) {
            memset(&_jump, 0, sizeof _jump);
            [jump getValue:&_jump size:sizeof _jump];
            _hasJump = YES;
        }
        [self makeAuth];
    }
    return self;
}

#ifdef TERM_SSH_TESTING
- (instancetype)initWithExecutable:(NSString *)path argv:(NSArray<NSString *> *)argv
{
    if ((self = [self initCommon])) {
        _testPath = [path copy];
        _testArgv = [argv copy];
        [self makeAuth];
    }
    return self;
}

- (void)testSetVault:(TermVault *)vault hostID:(NSString *)hostID
{
    _vault = vault;
    memset(_host.id, 0, sizeof _host.id);
    strlcpy(_host.id, hostID.UTF8String ?: "", sizeof _host.id);
    [self makeAuth];
}

- (void)testSetHost:(TermHost)host
{
    _host = host;
    [self makeAuth];
}

- (void)testPrompt:(NSString *)prompt kind:(TermAskpassKind)kind reply:(void (^)(NSMutableData *))reply
{
    [_auth handlePrompt:prompt kind:kind reply:reply];
}

- (NSMutableData *)testPendingSecret
{
    return [_auth testPendingSecret];
}
#endif

- (void)dealloc
{
    [self terminate];
    if (_screen || _readBuf) {
        VtScreen *screen = _screen;
        unsigned char *buf = _readBuf;
        _screen = NULL;
        _readBuf = NULL;
        // Queued blocks hold only a weak self: they see nil and never touch these again.
        dispatch_async(_queue, ^{
            vt_screen_destroy(screen);
            free(buf);
        });
    }
}

- (void)onQueue:(dispatch_block_t)block
{
    if (dispatch_get_specific(&kQueueKey) == (__bridge void *)self)
        block();
    else
        dispatch_sync(_queue, block);
}

- (void)withScreen:(void (^)(VtScreen *))block
{
    [self onQueue:^{ block(self->_screen); }];
}

#pragma mark - Start

static NSError *ssh_error(NSInteger code, NSError *underlying)
{
    return [NSError errorWithDomain:TermSSHSessionErrorDomain code:code
                           userInfo:underlying ? @{NSUnderlyingErrorKey: underlying} : nil];
}

static NSString *user_host(const TermHost *h)
{
    NSString *host = @(h->host);
    return h->user[0] ? [NSString stringWithFormat:@"%s@%@", h->user, host] : host;
}

/// True when s holds a shell metacharacter or '%' (ssh expands % tokens in ProxyCommand).
static BOOL has_proxy_meta(const char *s)
{
    return strpbrk(s, "'\"\\$`;&|<>()*?[]{}~!#%") != NULL;
}

/// Single-quotes s for `$SHELL -c`. Callers reject '%' first: a path passes through ssh's
/// token expansion more than once (outer ProxyCommand, inner option), so escaping is unreliable.
static NSString *proxy_quote(NSString *s)
{
    NSString *q = [s stringByReplacingOccurrencesOfString:@"'" withString:@"'\\''"];
    return [NSString stringWithFormat:@"'%@'", q];
}

static NSArray<NSString *> *build_argv(const TermHost *host, const TermHost *jump,
                                       NSString *knownHosts, BOOL subsystem, NSError **err)
{
    // '%' in a path is expanded by ssh as a token: fail closed instead of escaping it.
    // The known-hosts path is passed in double quotes (see below): refuse what would end them.
    // With a jump host ssh puts the host name inside '[%h]:%p' for the shell: refuse a quote there.
    if (!term_host_valid(host) || strchr(host->key_path, '%') || [knownHosts containsString:@"%"]
        || [knownHosts containsString:@"\""] || [knownHosts containsString:@"\\"]
        || (jump && strchr(host->host, '\''))) {
        if (err)
            *err = ssh_error(TermSSHSessionErrorInvalidHost, nil);
        return nil;
    }
    if (jump && (!term_host_valid(jump) || has_proxy_meta(jump->host) || has_proxy_meta(jump->user)
                 || strchr(jump->key_path, '%'))) {
        if (err)
            *err = ssh_error(TermSSHSessionErrorInvalidJump, nil);
        return nil;
    }
    // UserKnownHostsFile is a space-separated list: without the quotes a path with a space
    // ("Application Support") is read as two files.
    NSString *knownOption = [NSString stringWithFormat:@"UserKnownHostsFile=\"%@\"", knownHosts];
    NSMutableArray *a = [NSMutableArray arrayWithObject:@"ssh"];
    [a addObjectsFromArray:@[@"-F", @"/dev/null",
                             @"-o", knownOption,
                             @"-o", @"StrictHostKeyChecking=ask"]];
    if (jump) {
        // Not -J: its generated proxy command drops UserKnownHostsFile and the jump's key, so
        // the jump host would be checked against ~/.ssh/known_hosts. ssh runs this via $SHELL -c.
        NSMutableString *cmd = [NSMutableString stringWithFormat:
            @"/usr/bin/ssh -F /dev/null -o %@ -o StrictHostKeyChecking=ask",
            proxy_quote(knownOption)];
        if (jump->auth == TERM_AUTH_KEY)
            [cmd appendFormat:@" -i %@ -o IdentitiesOnly=yes", proxy_quote(@(jump->key_path))];
        [cmd appendFormat:@" -p %d -W '[%%h]:%%p' %@", jump->port, user_host(jump)];
        [a addObjectsFromArray:@[@"-o", [@"ProxyCommand=" stringByAppendingString:cmd]]];
    }
    if (host->auth == TERM_AUTH_KEY)
        [a addObjectsFromArray:@[@"-i", @(host->key_path), @"-o", @"IdentitiesOnly=yes"]];
    // SFTP: keepalives so a dead link fails a listing within a minute; no tty; a subsystem.
    if (subsystem)
        [a addObjectsFromArray:@[@"-o", @"ServerAliveInterval=15", @"-T", @"-s"]];
    [a addObjectsFromArray:@[@"-p", [NSString stringWithFormat:@"%d", host->port], user_host(host)]];
    if (subsystem)
        [a addObject:@"sftp"];
    return a;
}

NSArray<NSString *> *TermSSHBuildArgv(const TermHost *host, const TermHost *jump,
                                      NSString *knownHosts, NSError **err)
{
    return build_argv(host, jump, knownHosts, NO, err);
}

NSArray<NSString *> *TermSSHBuildSFTPArgv(const TermHost *host, const TermHost *jump,
                                          NSString *knownHosts, NSError **err)
{
    return build_argv(host, jump, knownHosts, YES, err);
}

/// First n characters of s (ssh truncates prompt fields with %.Ns).
static NSString *prefix_of(NSString *s, NSUInteger n)
{
    return s.length > n ? [s substringToIndex:n] : s;
}

NSString *TermSSHSecretKindForPrompt(NSString *prompt, const TermHost *host, NSString *localUser)
{
    NSString *user = host->user[0] ? @(host->user) : localUser;
    NSString *name = @(host->host).lowercaseString;   // ssh lowercases the host it prints
    if (!user.length || !name.length)
        return nil;
    NSString *p = [prompt stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];

    // sshconnect2.c: "%.30s@%.128s's password: "
    NSString *pw = [NSString stringWithFormat:@"%@@%@'s password:", prefix_of(user, 30), prefix_of(name, 128)];
    if ([p isEqualToString:pw])
        return @"password";
    // Keyboard-interactive: sshconnect2.c prints "(%s@%s) %s" with no length limit, so user and
    // host are not truncated here (unlike the password prompt).
    NSString *kbd = [NSString stringWithFormat:@"(%@@%@) ", user, name];
    if ([p hasPrefix:kbd]) {
        NSString *rest = [p substringFromIndex:kbd.length];
        if ([rest caseInsensitiveCompare:@"password:"] == NSOrderedSame)
            return @"password";
    }
    // sshconnect2.c: "Enter passphrase for key '%.100s': " (the -i path, tilde-expanded).
    if (host->auth == TERM_AUTH_KEY && host->key_path[0]) {
        NSString *path = prefix_of(@(host->key_path).stringByExpandingTildeInPath, 100);
        NSString *pp = [NSString stringWithFormat:@"Enter passphrase for key '%@'", path];
        if ([p hasPrefix:pp])
            return @"passphrase";
    }
    return nil;
}

NSString *TermSSHKnownHostsPath(NSString *bundleID, NSURL *base, NSError **err)
{
    NSURL *dir = bundleID.length ? [base URLByAppendingPathComponent:bundleID isDirectory:YES] : nil;
    NSError *fsErr = nil;
    if (!dir || ![NSFileManager.defaultManager createDirectoryAtURL:dir withIntermediateDirectories:YES
                     attributes:@{NSFilePosixPermissions: @0700} error:&fsErr]) {
        if (err)
            *err = ssh_error(TermSSHSessionErrorAppSupport, fsErr);
        return nil;
    }
    // createDirectoryAtURL: does not tighten permissions on a directory that already existed
    // with looser access, so force them explicitly on every call.
    if (![NSFileManager.defaultManager setAttributes:@{NSFilePosixPermissions: @0700}
                     ofItemAtPath:dir.path error:&fsErr]) {
        if (err)
            *err = ssh_error(TermSSHSessionErrorAppSupport, fsErr);
        return nil;
    }
    NSString *path = [dir URLByAppendingPathComponent:@"known_hosts"].path;
    // Earlier versions passed this path unquoted, so ssh cut it at the first space and kept the
    // host keys in that shorter path (~/Library/Application). Copy them once.
    NSFileManager *fm = NSFileManager.defaultManager;
    NSRange space = [path rangeOfString:@" "];
    if (space.location != NSNotFound && ![fm fileExistsAtPath:path]) {
        NSString *legacy = [path substringToIndex:space.location];
        BOOL isDir = NO;
        if ([fm fileExistsAtPath:legacy isDirectory:&isDir] && !isDir)
            [fm copyItemAtPath:legacy toPath:path error:NULL];
    }
    return path;
}

- (BOOL)buildPath:(NSString **)path argv:(NSArray **)argv env:(NSArray **)env error:(NSError **)error
{
#ifdef TERM_SSH_TESTING
    if (_testPath) {
        *path = _testPath;
        *argv = _testArgv;
        *env = @[@"TERM=xterm-256color", @"LANG=en_US.UTF-8", @"PATH=/usr/bin:/bin"];
        return YES;
    }
#endif
    NSURL *support = [NSFileManager.defaultManager URLsForDirectory:NSApplicationSupportDirectory
                                                         inDomains:NSUserDomainMask].firstObject;
    NSString *known = TermSSHKnownHostsPath(NSBundle.mainBundle.bundleIdentifier, support, error);
    if (!known)
        return NO;
    NSArray<NSString *> *a = TermSSHBuildArgv(&_host, _hasJump ? &_jump : NULL, known, error);
    if (!a)
        return NO;
    NSArray<NSString *> *e = [_auth environmentWithBase:@[@"TERM=xterm-256color", @"LANG=en_US.UTF-8",
                                                          @"PATH=/usr/bin:/bin"] error:error];
    if (!e)
        return NO;
    *path = @"/usr/bin/ssh";
    *argv = a;
    *env = e;
    return YES;
}

- (BOOL)startWithRows:(int)rows cols:(int)cols error:(NSError **)error
{
    if (_started || _terminated) {
        if (error)
            *error = ssh_error(TermSSHSessionErrorAlreadyStarted, nil);
        return NO;
    }
    rows = clamp_dim(rows);
    cols = clamp_dim(cols);
    NSString *path;
    NSArray *argv, *env;
    if (![self buildPath:&path argv:&argv env:&env error:error])
        return NO;

    VtScreen *screen = vt_screen_create(rows, cols, kScrollback);
    unsigned char *buf = malloc(kReadSize);
    char **cargv = TermSSHMakeCVec(argv), **cenv = TermSSHMakeCVec(env);
    int rc = -ENOMEM;
    TermPty pty = {-1, -1, -1};
    if (screen && buf && cargv && cenv)
        rc = term_pty_spawn(&pty, path.fileSystemRepresentation, cargv, cenv, rows, cols);
    TermSSHFreeCVec(cargv);
    TermSSHFreeCVec(cenv);
    if (rc != 0) {
        vt_screen_destroy(screen);
        free(buf);
        [self makeAuth];   // closes the socket; a later start opens a new one
        if (error)
            *error = !screen ? ssh_error(TermSSHSessionErrorScreen, nil)
                             : [NSError errorWithDomain:NSPOSIXErrorDomain code:-rc userInfo:nil];
        return NO;
    }
    _started = YES;

    TermSSHPtyBox *box = _box;
    dispatch_queue_t queue = _queue;
    __weak TermSSHSession *weakSelf = self;
    dispatch_source_t readSource = dispatch_source_create(DISPATCH_SOURCE_TYPE_READ, (uintptr_t)pty.fd, 0, queue);
    dispatch_source_t writeSource = dispatch_source_create(DISPATCH_SOURCE_TYPE_WRITE, (uintptr_t)pty.fd, 0, queue);
    dispatch_source_t procSource = dispatch_source_create(DISPATCH_SOURCE_TYPE_PROC, (uintptr_t)pty.pid,
                                                          DISPATCH_PROC_EXIT, queue);
    dispatch_source_set_event_handler(readSource, ^{ [weakSelf drain]; });
    dispatch_source_set_event_handler(writeSource, ^{ [weakSelf flushPending]; });
    // Holds the box, not self: a child still running when the session goes away is reaped here.
    dispatch_source_set_event_handler(procSource, ^{
        int status = -1;
        if (term_pty_wait(&box->pty, &status) != 0) {
            dispatch_source_cancel(procSource);
            [weakSelf reportExit:status];
            return;
        }
        // Exit seen before waitpid can reap it: retry once shortly after.
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, kExitRetryNs), queue, ^{
            int st = -1;
            if (dispatch_source_testcancel(procSource) || term_pty_wait(&box->pty, &st) == 0)
                return;
            dispatch_source_cancel(procSource);
            [weakSelf reportExit:st];
        });
    });

    [self onQueue:^{
        self->_box->pty = pty;
        self->_screen = screen;
        self->_readBuf = buf;
        self->_readSource = readSource;
        self->_writeSource = writeSource;
        self->_procSource = procSource;
    }];
    dispatch_resume(readSource);
    dispatch_resume(procSource);
    return YES;
}

#pragma mark - I/O (queue)

- (void)drain
{
    if (!_readSource || !_screen)
        return;
    size_t budget = kDrainBudget;
    for (;;) {
        long n = term_pty_read(&_box->pty, _readBuf, kReadSize);
        if (n == 0)
            break;
        if (n == -EINTR)
            continue;
        if (n < 0) {
            // -EIO: the child side closed. Stop reading; the proc source may have raced, so poll once.
            [self cancelReadWrite];
            int status = -1;
            if (term_pty_wait(&_box->pty, &status) == 1) {
                if (_procSource)
                    dispatch_source_cancel(_procSource);
                [self reportExit:status];
            }
            break;
        }
        vt_screen_feed(_screen, _readBuf, (size_t)n);
        unsigned char reply[kReplyMax];
        size_t r;
        while ((r = vt_screen_take_reply(_screen, reply, sizeof reply)) > 0)
            [self enqueueBytes:reply length:r];
        [self screenChanged];
        // Endless output (`yes`, a long log) must not starve key presses, redraws and Close,
        // which wait on this queue. The read source fires again while data is left.
        if ((size_t)n >= budget)
            break;
        budget -= (size_t)n;
    }
}

- (void)screenChanged
{
    if (_changeScheduled)
        return;
    _changeScheduled = YES;
    __weak TermSSHSession *weakSelf = self;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, kFrameNs), _queue, ^{
        TermSSHSession *strongSelf = weakSelf;
        if (!strongSelf)
            return;
        strongSelf->_changeScheduled = NO;
        dispatch_async(dispatch_get_main_queue(), ^{
            TermSSHSession *s = weakSelf;
            if (s.onScreenChanged)
                s.onScreenChanged();
        });
    });
}

- (void)reportExit:(int)status
{
    if (_exitReported)
        return;
    _exitReported = YES;
    _procSource = nil;
    if (status < 0)
        status = 255;
    // A last redraw for output that arrived just before the exit.
    __weak TermSSHSession *weakSelf = self;
    dispatch_async(dispatch_get_main_queue(), ^{
        TermSSHSession *s = weakSelf;
        if (!s)
            return;
        [s->_auth sshExitedWithStatus:status];   // after -terminate the auth has ended: no save
        if (s.onScreenChanged)
            s.onScreenChanged();
        if (s.onExit)
            s.onExit(status);
    });
}

/// Cancels the fd sources and closes the master fd (sending SIGHUP if the child still runs).
- (void)cancelReadWrite
{
    // Close the fd only once every source watching it has finished cancelling.
    TermSSHPtyBox *box = _box;
    __block int watchers = (_readSource != nil) + (_writeSource != nil);
    dispatch_block_t done = ^{
        if (--watchers == 0)
            term_pty_kill(&box->pty);
    };
    if (_writeSource) {
        dispatch_source_t source = _writeSource;
        _writeSource = nil;
        dispatch_source_set_cancel_handler(source, done);
        dispatch_source_cancel(source);
        if (!_writeResumed)
            dispatch_resume(source);   // a suspended source must be resumed to finish cancelling
        _writeResumed = NO;
    }
    if (_readSource) {
        dispatch_source_t source = _readSource;
        _readSource = nil;
        dispatch_source_set_cancel_handler(source, done);
        dispatch_source_cancel(source);
    }
    _outPending.length = 0;
}

- (void)enqueueBytes:(const unsigned char *)bytes length:(size_t)len
{
    if (!_writeSource || len == 0)
        return;
    if (_outPending.length == 0) {
        long n = term_pty_write(&_box->pty, bytes, len);
        while (n == -EINTR)
            n = term_pty_write(&_box->pty, bytes, len);
        if (n < 0)
            return;
        bytes += n;
        len -= (size_t)n;
        if (len == 0)
            return;
    }
    [_outPending appendBytes:bytes length:len];
    if (!_writeResumed) {
        _writeResumed = YES;
        dispatch_resume(_writeSource);
    }
}

- (void)flushPending
{
    while (_outPending.length > 0) {
        long n = term_pty_write(&_box->pty, _outPending.bytes, _outPending.length);
        if (n == -EINTR)
            continue;
        if (n < 0) {
            _outPending.length = 0;
            break;
        }
        if (n == 0)
            return;   // still full: wait for the next writable event
        [_outPending replaceBytesInRange:NSMakeRange(0, (NSUInteger)n) withBytes:NULL length:0];
    }
    if (_writeResumed && _writeSource) {
        _writeResumed = NO;
        dispatch_suspend(_writeSource);
    }
}

#pragma mark - Public

- (void)sendBytes:(NSData *)data
{
    if (data.length == 0)
        return;
    NSData *copy = [data copy];
    dispatch_async(_queue, ^{
        [self enqueueBytes:copy.bytes length:copy.length];
    });
}

- (void)resizeRows:(int)rows cols:(int)cols
{
    rows = clamp_dim(rows);
    cols = clamp_dim(cols);
    dispatch_async(_queue, ^{
        if (!self->_screen)
            return;
        vt_screen_resize(self->_screen, rows, cols);
        if (self->_box->pty.fd >= 0)
            term_pty_resize(&self->_box->pty, rows, cols);
        [self screenChanged];
    });
}

- (void)terminate
{
    if (_terminated)
        return;
    _terminated = YES;
    [_auth invalidate];
    TermSSHPtyBox *box = _box;
    [self onQueue:^{
        BOOL hadRead = self->_readSource != nil;
        [self cancelReadWrite];
        // Read already stopped (EIO): the fd is closed, but the child may still run.
        if (!hadRead && box->pty.pid > 0)
            term_pty_kill(&box->pty);
        // The proc source stays armed: it reaps the child and reports onExit.
    }];
}

@end
