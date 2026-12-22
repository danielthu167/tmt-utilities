// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import "TermSFTPClient.h"

#import "TermSSHSession.h"
#import "TermVault.h"

#include <errno.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>

#include "term_proc.h"

enum {
    kRecvSize = 4 + SFTP_MAX_PACKET + 65536,
    kSendSize = 256 * 1024,
    kControlReserve = 16 * 1024,    // bulk requests never use the last 16 KiB of the send buffer
    kStderrKeep = 4096,
    kMaxEntries = 100000,
};
static const int64_t kExitRetryNs = 50 * NSEC_PER_MSEC;
static const int64_t kKillDelayNs = 1 * NSEC_PER_SEC;
static const int64_t kEOFGraceNs = 2 * NSEC_PER_SEC;

/// The process lives in a box so the exit source can still reap the child after the client is gone.
@interface TermSFTPProcBox : NSObject {
@public
    TermProc proc;
}
@end
@implementation TermSFTPProcBox
@end

/// A control request waiting for room in the send buffer.
@interface TermSFTPPendingControl : NSObject
@property (copy) BOOL (^encode)(SftpBuf *buf, uint32_t reqID);
@property (copy) void (^reply)(const SftpReply *reply);
@end
@implementation TermSFTPPendingControl
@end

@implementation TermSFTPClient {
    TermHost _host;
    BOOL _hasJump;
    TermHost _jump;
    TermVault *_vault;
    TermSSHAuth *_auth;                // main queue
    BOOL _started, _userClosed;        // main queue
#ifdef TERM_SSH_TESTING
    NSString *_testPath;
    NSArray<NSString *> *_testArgv;
#endif

    // Queue-only state.
    TermSFTPProcBox *_box;
    unsigned char *_recv, *_sendMem;
    size_t _recvLen;
    SftpBuf _send;
    size_t _sendOff;                   // bytes of _send already written
    dispatch_source_t _outSource, _errSource, _inSource, _procSource;
    BOOL _inResumed;
    NSMutableData *_stderr;
    BOOL _handshakeDone, _ready, _closed, _exited, _outEnded;
    int _exitStatus;
    uint32_t _nextID;
    NSMutableDictionary<NSNumber *, void (^)(const SftpReply *)> *_controls;
    NSMutableArray<TermSFTPPendingControl *> *_backlog;
    NSError *_closeError;
}

- (instancetype)initCommon
{
    if ((self = [super init])) {
        _queue = dispatch_queue_create("term.sftp", DISPATCH_QUEUE_SERIAL);
        _box = [TermSFTPProcBox new];
        _box->proc.in_fd = _box->proc.out_fd = _box->proc.err_fd = -1;
        _box->proc.pid = -1;
        _box->proc.status = -1;
        _stderr = [NSMutableData data];
        _controls = [NSMutableDictionary dictionary];
        _backlog = [NSMutableArray array];
        _nextID = 1;
        _exitStatus = -1;
    }
    return self;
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
    }
    return self;
}

#ifdef TERM_SSH_TESTING
- (instancetype)initWithExecutable:(NSString *)path argv:(NSArray<NSString *> *)argv
{
    if ((self = [self initCommon])) {
        _testPath = [path copy];
        _testArgv = [argv copy];
    }
    return self;
}

- (void)testKillProcess
{
    TermSFTPProcBox *box = _box;
    dispatch_sync(_queue, ^{
        if (box->proc.pid > 0)
            kill(-(pid_t)box->proc.pid, SIGKILL);
    });
}
#endif

- (void)dealloc
{
    [_auth invalidate];
    unsigned char *recv = _recv, *send = _sendMem;
    dispatch_source_t outSource = _outSource, errSource = _errSource, inSource = _inSource;
    BOOL inResumed = _inResumed, closed = _closed;
    TermSFTPProcBox *box = _box;
    // Queued blocks hold only a weak self: they see nil and never touch these again.
    dispatch_async(_queue, ^{
        if (!closed) {
            if (outSource)
                dispatch_source_cancel(outSource);
            if (errSource)
                dispatch_source_cancel(errSource);
            if (inSource) {
                dispatch_source_cancel(inSource);
                if (!inResumed)
                    dispatch_resume(inSource);
            }
            if (box->proc.pid > 0)
                kill(-(pid_t)box->proc.pid, SIGTERM);
        }
        free(recv);
        free(send);
    });
}

#pragma mark - Start (main)

static NSError *posix_error(int err)
{
    return [NSError errorWithDomain:NSPOSIXErrorDomain code:err userInfo:nil];
}

- (BOOL)buildPath:(NSString **)path argv:(NSArray **)argv env:(NSArray **)env error:(NSError **)error
{
    NSArray<NSString *> *base = @[@"LANG=en_US.UTF-8", @"PATH=/usr/bin:/bin"];
#ifdef TERM_SSH_TESTING
    if (_testPath) {
        *path = _testPath;
        *argv = _testArgv;
        *env = base;
        return YES;
    }
#endif
    NSURL *support = [NSFileManager.defaultManager URLsForDirectory:NSApplicationSupportDirectory
                                                         inDomains:NSUserDomainMask].firstObject;
    NSString *known = TermSSHKnownHostsPath(NSBundle.mainBundle.bundleIdentifier, support, error);
    if (!known)
        return NO;
    NSArray<NSString *> *a = TermSSHBuildSFTPArgv(&_host, _hasJump ? &_jump : NULL, known, error);
    if (!a)
        return NO;
    TermSSHAuth *auth = [[TermSSHAuth alloc] initWithHost:_host vault:_vault];
    __weak TermSFTPClient *weakSelf = self;
    auth.promptUI = ^(NSString *prompt, TermAskpassKind kind, NSString *secretKind, TermSSHPromptReply reply) {
        TermSFTPClient *s = weakSelf;
        if (!s.promptUI) {
            reply(nil, NO);
            return;
        }
        s.promptUI(prompt, kind, secretKind, reply);
    };
    NSArray<NSString *> *e = [auth environmentWithBase:base error:error];
    if (!e)
        return NO;
    _auth = auth;
    *path = @"/usr/bin/ssh";
    *argv = a;
    *env = e;
    return YES;
}

- (BOOL)startWithError:(NSError **)error
{
    if (_started || _userClosed) {
        if (error)
            *error = [NSError errorWithDomain:TermSSHSessionErrorDomain code:TermSSHSessionErrorAlreadyStarted
                                     userInfo:nil];
        return NO;
    }
    NSString *path;
    NSArray *argv, *env;
    if (![self buildPath:&path argv:&argv env:&env error:error])
        return NO;

    unsigned char *recv = malloc(kRecvSize), *send = malloc(kSendSize);
    char **cargv = TermSSHMakeCVec(argv), **cenv = TermSSHMakeCVec(env);
    int rc = -ENOMEM;
    TermProc proc = {-1, -1, -1, -1, -1};
    if (recv && send && cargv && cenv)
        rc = term_proc_spawn(&proc, path.fileSystemRepresentation, cargv, cenv);
    TermSSHFreeCVec(cargv);
    TermSSHFreeCVec(cenv);
    if (rc != 0) {
        free(recv);
        free(send);
        [_auth invalidate];
        _auth = nil;
        if (error)
            *error = posix_error(-rc);
        return NO;
    }
    _started = YES;
    _state = TermSFTPClientConnecting;

    TermSFTPProcBox *box = _box;
    dispatch_queue_t queue = _queue;
    __weak TermSFTPClient *weakSelf = self;
    dispatch_source_t outSource = dispatch_source_create(DISPATCH_SOURCE_TYPE_READ, (uintptr_t)proc.out_fd, 0, queue);
    dispatch_source_t errSource = dispatch_source_create(DISPATCH_SOURCE_TYPE_READ, (uintptr_t)proc.err_fd, 0, queue);
    dispatch_source_t inSource = dispatch_source_create(DISPATCH_SOURCE_TYPE_WRITE, (uintptr_t)proc.in_fd, 0, queue);
    dispatch_source_t procSource = dispatch_source_create(DISPATCH_SOURCE_TYPE_PROC, (uintptr_t)proc.pid,
                                                          DISPATCH_PROC_EXIT, queue);
    dispatch_source_set_event_handler(outSource, ^{ [weakSelf q_readOut]; });
    dispatch_source_set_event_handler(errSource, ^{ [weakSelf q_readErr]; });
    dispatch_source_set_event_handler(inSource, ^{ [weakSelf q_writable]; });
    // Each fd is closed once the source watching it has finished cancelling.
    dispatch_source_set_cancel_handler(outSource, ^{
        if (box->proc.out_fd >= 0) close(box->proc.out_fd);
        box->proc.out_fd = -1;
    });
    dispatch_source_set_cancel_handler(errSource, ^{
        if (box->proc.err_fd >= 0) close(box->proc.err_fd);
        box->proc.err_fd = -1;
    });
    dispatch_source_set_cancel_handler(inSource, ^{
        term_proc_close_input(&box->proc);   // ssh reads EOF and ends the session
    });
    // Holds the box, not self: a child still running when the client goes away is reaped here.
    dispatch_source_set_event_handler(procSource, ^{
        int status = -1;
        if (term_proc_wait(&box->proc, &status) != 0) {
            dispatch_source_cancel(procSource);
            [weakSelf q_processExited:status];
            return;
        }
        // Exit seen before waitpid can reap it: retry once shortly after.
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, kExitRetryNs), queue, ^{
            int st = -1;
            if (dispatch_source_testcancel(procSource) || term_proc_wait(&box->proc, &st) == 0)
                return;
            dispatch_source_cancel(procSource);
            [weakSelf q_processExited:st];
        });
    });

    dispatch_sync(queue, ^{
        self->_box->proc = proc;
        self->_recv = recv;
        self->_sendMem = send;
        sftp_buf_init(&self->_send, send, kSendSize);
        self->_outSource = outSource;
        self->_errSource = errSource;
        self->_inSource = inSource;
        self->_procSource = procSource;
        sftp_enc_init(&self->_send);
    });
    dispatch_resume(outSource);
    dispatch_resume(errSource);
    dispatch_resume(procSource);
    dispatch_async(queue, ^{ [weakSelf q_flush]; });
    return YES;
}

- (void)close
{
    if (_userClosed)
        return;
    _userClosed = YES;
    _state = TermSFTPClientClosed;
    [_auth invalidate];
    if (!_started)
        return;
    __weak TermSFTPClient *weakSelf = self;
    dispatch_async(_queue, ^{
        [weakSelf q_closeWithError:TermSFTPMakeError(TermSFTPErrorCancelled)];
    });
}

#pragma mark - Main-queue notifications

- (void)m_ready
{
    if (_userClosed || _state != TermSFTPClientConnecting)
        return;
    _state = TermSFTPClientReady;
    [_auth commitPendingSecret];   // ssh has authenticated
    if (self.onReady)
        self.onReady();
}

- (void)m_closed:(NSError *)error exited:(BOOL)exited status:(int)status
{
    if (exited)
        [_auth sshExitedWithStatus:status];
    else
        [_auth invalidate];
    if (_userClosed)
        return;
    _state = TermSFTPClientClosed;
    if (self.onClosed)
        self.onClosed(error);
}

#pragma mark - I/O (queue)

- (uint32_t)q_nextID
{
    uint32_t id = _nextID++;
    if (_nextID == 0)
        _nextID = 1;
    return id;
}

- (NSError *)q_closeError
{
    return _closeError;
}

- (void)q_readOut
{
    if (_closed || !_outSource)
        return;
    for (;;) {
        if (_recvLen == kRecvSize) {   // cannot happen: a full buffer always holds a whole frame
            [self q_closeWithError:TermSFTPMakeError(TermSFTPErrorProtocol)];
            return;
        }
        long n = term_proc_read(_box->proc.out_fd, _recv + _recvLen, kRecvSize - _recvLen);
        if (n == -EINTR)
            continue;
        if (n == 0)
            break;
        if (n < 0) {
            [self q_outputEnded];
            return;
        }
        _recvLen += (size_t)n;
        if (![self q_processPackets])
            return;
    }
    [self q_service];
}

/// Frames and routes every complete packet in the receive buffer. NO once the connection closed.
- (BOOL)q_processPackets
{
    size_t off = 0;
    while (!_closed) {
        size_t pktLen = 0;
        int f = sftp_frame(_recv + off, _recvLen - off, &pktLen);
        if (f == 0)
            break;
        SftpReply r;
        if (f < 0 || sftp_parse(_recv + off, pktLen, &r) != 0) {
            [self q_closeWithError:TermSFTPMakeError(_handshakeDone ? TermSFTPErrorProtocol : TermSFTPErrorNotSFTP)];
            return NO;
        }
        [self q_route:&r];
        off += pktLen;
    }
    if (_closed)
        return NO;
    if (off > 0) {
        memmove(_recv, _recv + off, _recvLen - off);
        _recvLen -= off;
    }
    return YES;
}

- (void)q_route:(const SftpReply *)r
{
    if (!_handshakeDone) {
        if (r->type != SFTP_FXP_VERSION || r->version != SFTP_VERSION) {
            [self q_closeWithError:TermSFTPMakeError(TermSFTPErrorVersion)];
            return;
        }
        _handshakeDone = YES;
        _ready = YES;
        __weak TermSFTPClient *weakSelf = self;
        dispatch_async(dispatch_get_main_queue(), ^{ [weakSelf m_ready]; });
        return;
    }
    if (r->type == SFTP_FXP_VERSION) {
        [self q_closeWithError:TermSFTPMakeError(TermSFTPErrorProtocol)];
        return;
    }
    id<TermSFTPBulkPump> pump = self.q_pump;
    if (pump && [pump q_ownsReply:r->id]) {
        [pump q_handleReply:r];
        return;
    }
    NSNumber *key = @(r->id);
    void (^reply)(const SftpReply *) = _controls[key];
    if (!reply) {
        [self q_closeWithError:TermSFTPMakeError(TermSFTPErrorProtocol)];
        return;
    }
    [_controls removeObjectForKey:key];
    reply(r);
}

- (void)q_readErr
{
    if (!_errSource)
        return;
    unsigned char buf[4096];
    for (;;) {
        long n = term_proc_read(_box->proc.err_fd, buf, sizeof buf);
        if (n == -EINTR)
            continue;
        if (n <= 0) {
            if (n < 0 && _errSource) {
                dispatch_source_cancel(_errSource);
                _errSource = nil;
            }
            return;
        }
        [_stderr appendBytes:buf length:(NSUInteger)n];
        if (_stderr.length > kStderrKeep)
            [_stderr replaceBytesInRange:NSMakeRange(0, _stderr.length - kStderrKeep) withBytes:NULL length:0];
    }
}

- (void)q_outputEnded
{
    if (_outSource) {
        dispatch_source_cancel(_outSource);
        _outSource = nil;
    }
    _outEnded = YES;
    if (_exited) {
        [self q_closeWithError:[self q_disconnectedError]];
        return;
    }
    // Wait for the exit status a little; ssh normally exits right after closing its output.
    __weak TermSFTPClient *weakSelf = self;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, kEOFGraceNs), _queue, ^{
        TermSFTPClient *s = weakSelf;
        if (s && !s->_closed)
            [s q_closeWithError:[s q_disconnectedError]];
    });
}

- (void)q_processExited:(int)status
{
    _procSource = nil;
    _exited = YES;
    _exitStatus = status;
    if (_closed)
        return;
    [self q_readErr];
    if (_outSource)
        [self q_readOut];   // last replies that arrived before the exit
    if (!_closed)
        [self q_closeWithError:[self q_disconnectedError]];
}

- (NSError *)q_disconnectedError
{
    NSMutableDictionary *info = [NSMutableDictionary dictionary];
    if (_exited && _exitStatus >= 0)
        info[TermSFTPExitStatusKey] = @(_exitStatus);
    if (_errSource)
        [self q_readErr];
    if (_stderr.length) {
        NSString *text = [[NSString alloc] initWithData:_stderr encoding:NSUTF8StringEncoding]
            ?: [[NSString alloc] initWithData:_stderr encoding:NSISOLatin1StringEncoding];
        if (text.length)
            info[TermSFTPSSHOutputKey] = text;
    }
    return [NSError errorWithDomain:TermSFTPErrorDomain code:TermSFTPErrorDisconnected userInfo:info];
}

- (void)q_writable
{
    [self q_flush];
    if (!_closed && _sendOff == 0 && _send.len == 0)
        [self q_service];
}

- (void)q_flush
{
    if (_closed || !_inSource)
        return;
    while (_sendOff < _send.len) {
        long n = term_proc_write(_box->proc.in_fd, _send.p + _sendOff, _send.len - _sendOff);
        if (n == -EINTR)
            continue;
        if (n < 0) {   // ssh is gone: its exit (or the end of its output) closes the connection
            _send.len = 0;
            _sendOff = 0;
            break;
        }
        if (n == 0) {
            if (!_inResumed) {
                _inResumed = YES;
                dispatch_resume(_inSource);
            }
            return;
        }
        _sendOff += (size_t)n;
    }
    _send.len = 0;
    _sendOff = 0;
    if (_inResumed) {
        _inResumed = NO;
        dispatch_suspend(_inSource);
    }
}

/// Encodes waiting control requests and bulk requests, then writes.
- (void)q_service
{
    if (_closed || !_ready)
        return;
    if (_sendOff > 0) {
        sftp_buf_consume(&_send, _sendOff);
        _sendOff = 0;
    }
    while (_backlog.count > 0) {
        TermSFTPPendingControl *c = _backlog.firstObject;
        int r = [self q_encodeControl:c.encode reply:c.reply];
        if (r == 0)
            break;   // still no room
        [_backlog removeObjectAtIndex:0];
        if (r < 0)
            c.reply(NULL);
    }
    id<TermSFTPBulkPump> pump = self.q_pump;
    if (pump && _backlog.count == 0 && _send.len + kControlReserve < _send.cap) {
        SftpBuf view = {_send.p, _send.cap - kControlReserve, _send.len, 0};
        while (view.len < view.cap && [pump q_fillRequests:&view client:self] && !_closed)
            ;
        if (_closed)
            return;
        _send.len = view.len;
    }
    [self q_flush];
}

/// 1 = encoded and registered; 0 = no room now; -1 = cannot be encoded.
- (int)q_encodeControl:(BOOL (^)(SftpBuf *, uint32_t))encode reply:(void (^)(const SftpReply *))reply
{
    uint32_t reqID = [self q_nextID];
    _send.overflow = 0;
    if (!encode(&_send, reqID))
        return _send.overflow ? 0 : -1;
    _controls[@(reqID)] = reply;
    return 1;
}

- (BOOL)q_sendControl:(BOOL (^)(SftpBuf *, uint32_t))encode reply:(void (^)(const SftpReply *))reply
{
    if (_closed || !_ready)
        return NO;
    if (_sendOff > 0) {
        sftp_buf_consume(&_send, _sendOff);
        _sendOff = 0;
    }
    if (_backlog.count == 0) {
        int r = [self q_encodeControl:encode reply:reply];
        if (r < 0)
            return NO;
        if (r > 0) {
            [self q_flush];
            return YES;
        }
    }
    TermSFTPPendingControl *c = [TermSFTPPendingControl new];
    c.encode = encode;
    c.reply = reply;
    [_backlog addObject:c];
    return YES;
}

- (void)q_pumpChanged
{
    [self q_service];
}

- (void)q_closeWithError:(NSError *)error
{
    if (_closed)
        return;
    _closed = YES;
    _ready = NO;
    _closeError = error;
    if (_outSource) {
        dispatch_source_cancel(_outSource);
        _outSource = nil;
    }
    if (_errSource) {
        [self q_readErr];
        if (_errSource) {
            dispatch_source_cancel(_errSource);
            _errSource = nil;
        }
    }
    if (_inSource) {
        dispatch_source_cancel(_inSource);   // its cancel handler closes stdin: ssh reads EOF
        if (!_inResumed)
            dispatch_resume(_inSource);      // a suspended source must be resumed to finish cancelling
        _inResumed = NO;
        _inSource = nil;
    }
    _send.len = 0;
    _sendOff = 0;
    if (!_exited) {
        TermSFTPProcBox *box = _box;
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, kKillDelayNs), _queue, ^{
            if (box->proc.pid > 0)
                term_proc_kill(&box->proc);
        });
    }

    NSDictionary *controls = [_controls copy];
    [_controls removeAllObjects];
    NSArray *backlog = [_backlog copy];
    [_backlog removeAllObjects];
    for (NSNumber *key in [controls.allKeys sortedArrayUsingSelector:@selector(compare:)])
        ((void (^)(const SftpReply *))controls[key])(NULL);
    for (TermSFTPPendingControl *c in backlog)
        c.reply(NULL);
    [self.q_pump q_connectionClosed:error];

    BOOL exited = _exited;
    int status = _exitStatus;
    __weak TermSFTPClient *weakSelf = self;
    dispatch_async(dispatch_get_main_queue(), ^{
        [weakSelf m_closed:error exited:exited status:status];
    });
}

#pragma mark - Browsing (queue)

static NSString *path_string(const SftpReply *r)
{
    SftpNameIter it;
    SftpName e;
    sftp_name_begin(&it, r);
    if (!sftp_name_next(&it, &e))
        return nil;
    return [[NSString alloc] initWithBytes:e.name length:e.name_len encoding:NSUTF8StringEncoding];
}

- (NSError *)q_errorForReply:(const SftpReply *)r
{
    if (!r)
        return _closeError ?: TermSFTPMakeError(TermSFTPErrorDisconnected);
    if (r->type == SFTP_FXP_STATUS)
        return r->status == SFTP_FX_OK ? TermSFTPMakeError(TermSFTPErrorProtocol) : TermSFTPStatusError(r->status);
    return TermSFTPMakeError(TermSFTPErrorProtocol);
}

- (NSError *)q_notSentError
{
    return (_closed || !_ready) ? (_closeError ?: TermSFTPMakeError(TermSFTPErrorDisconnected))
                                : TermSFTPMakeError(TermSFTPErrorName);
}

- (void)q_realPath:(NSString *)path completion:(void (^)(NSString *, NSError *))done
{
    NSString *p = [path copy];
    __weak TermSFTPClient *weakSelf = self;
    BOOL sent = [self q_sendControl:^BOOL(SftpBuf *buf, uint32_t reqID) {
        const char *c = p.UTF8String;
        return c && sftp_enc_path(buf, SFTP_FXP_REALPATH, reqID, c);
    } reply:^(const SftpReply *r) {
        TermSFTPClient *s = weakSelf;
        if (r && r->type == SFTP_FXP_NAME && r->count >= 1) {
            NSString *result = path_string(r);
            done(result, result ? nil : TermSFTPMakeError(TermSFTPErrorName));
            return;
        }
        done(nil, s ? [s q_errorForReply:r] : TermSFTPMakeError(TermSFTPErrorDisconnected));
    }];
    if (!sent)
        done(nil, [self q_notSentError]);
}

- (void)q_stat:(NSString *)path completion:(void (^)(TermSFTPEntry *, NSError *))done
{
    NSString *p = [path copy];
    __weak TermSFTPClient *weakSelf = self;
    BOOL sent = [self q_sendControl:^BOOL(SftpBuf *buf, uint32_t reqID) {
        const char *c = p.UTF8String;
        return c && sftp_enc_path(buf, SFTP_FXP_STAT, reqID, c);
    } reply:^(const SftpReply *r) {
        TermSFTPClient *s = weakSelf;
        if (r && r->type == SFTP_FXP_ATTRS) {
            done(TermSFTPEntryFromAttrs(p.lastPathComponent, &r->attrs), nil);
            return;
        }
        done(nil, s ? [s q_errorForReply:r] : TermSFTPMakeError(TermSFTPErrorDisconnected));
    }];
    if (!sent)
        done(nil, [self q_notSentError]);
}

- (void)q_listDirectory:(NSString *)path completion:(void (^)(NSArray<TermSFTPEntry *> *, NSError *))done
{
    NSString *p = [path copy];
    __weak TermSFTPClient *weakSelf = self;
    BOOL sent = [self q_sendControl:^BOOL(SftpBuf *buf, uint32_t reqID) {
        const char *c = p.UTF8String;
        return c && sftp_enc_path(buf, SFTP_FXP_OPENDIR, reqID, c);
    } reply:^(const SftpReply *r) {
        TermSFTPClient *s = weakSelf;
        if (!s) {
            done(nil, TermSFTPMakeError(TermSFTPErrorDisconnected));
            return;
        }
        if (!r || r->type != SFTP_FXP_HANDLE) {
            done(nil, [s q_errorForReply:r]);
            return;
        }
        NSData *handle = [NSData dataWithBytes:r->handle length:r->handle_len];
        [s q_readDir:handle into:[NSMutableArray array] seen:0 completion:done];
    }];
    if (!sent)
        done(nil, [self q_notSentError]);
}

- (void)q_readDir:(NSData *)handle into:(NSMutableArray<TermSFTPEntry *> *)entries seen:(NSUInteger)seen
       completion:(void (^)(NSArray<TermSFTPEntry *> *, NSError *))done
{
    __weak TermSFTPClient *weakSelf = self;
    BOOL sent = [self q_sendControl:^BOOL(SftpBuf *buf, uint32_t reqID) {
        return sftp_enc_handle(buf, SFTP_FXP_READDIR, reqID, handle.bytes, handle.length);
    } reply:^(const SftpReply *r) {
        TermSFTPClient *s = weakSelf;
        if (!s || !r) {
            done(nil, s ? [s q_errorForReply:r] : TermSFTPMakeError(TermSFTPErrorDisconnected));
            return;
        }
        if (r->type == SFTP_FXP_NAME) {
            [entries addObjectsFromArray:TermSFTPEntriesFromName(r, NULL)];
            // Every name the server sent counts (an empty NAME counts one), also the ones dropped:
            // a server that never says EOF cannot keep this going forever.
            NSUInteger now = seen + (r->count > 0 ? r->count : 1);
            if (now > kMaxEntries) {
                [s q_closeHandle:handle then:^{ done(nil, TermSFTPMakeError(TermSFTPErrorTooMany)); }];
                return;
            }
            [s q_readDir:handle into:entries seen:now completion:done];
            return;
        }
        NSError *err = (r->type == SFTP_FXP_STATUS && r->status == SFTP_FX_EOF) ? nil : [s q_errorForReply:r];
        [s q_closeHandle:handle then:^{ done(err ? nil : entries, err); }];
    }];
    if (!sent)
        done(nil, [self q_notSentError]);
}

/// CLOSE, then `then` whatever the answer (also when the connection is gone).
- (void)q_closeHandle:(NSData *)handle then:(dispatch_block_t)then
{
    BOOL sent = [self q_sendControl:^BOOL(SftpBuf *buf, uint32_t reqID) {
        return sftp_enc_handle(buf, SFTP_FXP_CLOSE, reqID, handle.bytes, handle.length);
    } reply:^(const SftpReply *r) {
        (void)r;
        then();
    }];
    if (!sent)
        then();
}

#pragma mark - Browsing (main)

- (void)realPath:(NSString *)path completion:(void (^)(NSString *, NSError *))done
{
    void (^main)(NSString *, NSError *) = [done copy];
    dispatch_async(_queue, ^{
        [self q_realPath:path completion:^(NSString *result, NSError *error) {
            dispatch_async(dispatch_get_main_queue(), ^{ main(result, error); });
        }];
    });
}

- (void)listDirectory:(NSString *)path completion:(void (^)(NSArray<TermSFTPEntry *> *, NSError *))done
{
    void (^main)(NSArray *, NSError *) = [done copy];
    dispatch_async(_queue, ^{
        [self q_listDirectory:path completion:^(NSArray *entries, NSError *error) {
            dispatch_async(dispatch_get_main_queue(), ^{ main(entries, error); });
        }];
    });
}

- (void)stat:(NSString *)path completion:(void (^)(TermSFTPEntry *, NSError *))done
{
    void (^main)(TermSFTPEntry *, NSError *) = [done copy];
    dispatch_async(_queue, ^{
        [self q_stat:path completion:^(TermSFTPEntry *entry, NSError *error) {
            dispatch_async(dispatch_get_main_queue(), ^{ main(entry, error); });
        }];
    });
}

@end
