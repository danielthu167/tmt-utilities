// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import "TermSession.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

enum {
    kReadSize = 4096,
    kPendingSize = 65536,          // bytes held between two deliveries to the main queue
    kReconnectTries = 10,          // a replugged device node can take a moment to open
};
static const int64_t kDeliverNs = 33 * NSEC_PER_MSEC;   // ≤ 30 UI updates per second
static const int64_t kReconnectDelayNs = 300 * NSEC_PER_MSEC;

static char kQueueKey;   // marks _queue, so dealloc knows when it already runs on it

static void on_ports_changed(void *ctx);

@implementation TermSession {
    dispatch_queue_t _queue;
    dispatch_source_t _readSource;
    void *_watch;
    TermSerialConfig _config;
    int _dtr, _rts;
    NSUInteger _generation;        // bumps on every open/close; stale reconnect retries bail out

    // Queue-only state.
    int _fd;
    unsigned char *_readBuf;
    unsigned char *_pending;
    size_t _pendingLen;
    uint64_t _pendingNs;           // monotonic time of the first byte in _pending
    BOOL _deliverScheduled;
    NSFileHandle *_log;
}

- (instancetype)init
{
    if ((self = [super init])) {
        _queue = dispatch_queue_create("term.serial", DISPATCH_QUEUE_SERIAL);
        dispatch_queue_set_specific(_queue, &kQueueKey, (__bridge void *)self, NULL);
        _readBuf = malloc(kReadSize);
        _pending = malloc(kPendingSize);
        _fd = -1;
        _dtr = _rts = -1;
        term_config_default(&_config);
        _watch = term_serial_watch_start(on_ports_changed, (__bridge void *)self);
    }
    return self;
}

- (void)dealloc
{
    // No weak references to self from here on (deliver/closeSource take one).
    term_serial_watch_stop(_watch);
    dispatch_source_t source = _readSource;
    int *fd = &_fd;
    __unsafe_unretained NSFileHandle *log = _log;
    dispatch_block_t finish = ^{
        *fd = -1;
        [log closeFile];
    };
    // The last release can come from a block running on _queue: a sync there would deadlock.
    if (dispatch_get_specific(&kQueueKey) == (__bridge void *)self)
        finish();
    else
        dispatch_sync(_queue, finish);
    if (source)
        dispatch_source_cancel(source);
    free(_readBuf);
    free(_pending);
}

#pragma mark - Open / close

- (BOOL)openPath:(NSString *)path config:(TermSerialConfig)config error:(NSError **)error
{
    [self closeSource];
    _generation++;
    _path = [path copy];
    _config = config;
    if (![self reopen]) {
        [self setState:TermSessionStateError];
        if (error)
            *error = [NSError errorWithDomain:NSPOSIXErrorDomain code:_lastError userInfo:nil];
        return NO;
    }
    return YES;
}

/// Opens _path with _config and starts reading. Main queue.
- (BOOL)reopen
{
    int fd = term_serial_open(_path.fileSystemRepresentation, &_config);
    if (fd < 0) {
        _lastError = -fd;
        return NO;
    }
    _lastError = 0;
    if (_dtr >= 0 || _rts >= 0)
        term_serial_set_lines(fd, _dtr, _rts);

    dispatch_source_t source = dispatch_source_create(DISPATCH_SOURCE_TYPE_READ, (uintptr_t)fd, 0, _queue);
    __weak TermSession *weakSelf = self;
    // The handler holds the source until it is cancelled (always: close, reopen or unplug).
    dispatch_source_set_event_handler(source, ^{ [weakSelf drainSource:source]; });
    dispatch_source_set_cancel_handler(source, ^{ term_serial_close(fd); });
    dispatch_sync(_queue, ^{
        self->_fd = fd;
        self->_pendingLen = 0;
    });
    _readSource = source;
    dispatch_resume(source);
    [self setState:TermSessionStateOpen];
    return YES;
}

/// Stops reading and closes the fd (in the source's cancel handler). Main queue.
- (void)closeSource
{
    if (!_readSource)
        return;
    // Forget the fd on the queue first, so no queued write reaches it once it is closed.
    dispatch_sync(_queue, ^{
        [self deliver];
        self->_fd = -1;
    });
    dispatch_source_cancel(_readSource);
    _readSource = nil;
}

- (void)close
{
    _generation++;
    [self closeSource];
    [self setState:TermSessionStateClosed];
}

- (void)setState:(TermSessionState)state
{
    if (_state == state)
        return;
    _state = state;
    if (self.onStateChange)
        self.onStateChange(state);
}

#pragma mark - Settings

- (void)applyConfig:(TermSerialConfig)config
{
    _config = config;
    dispatch_async(_queue, ^{
        if (self->_fd >= 0)
            term_serial_apply(self->_fd, &config);
    });
}

- (void)setDTR:(int)dtr RTS:(int)rts
{
    if (dtr >= 0)
        _dtr = dtr;
    if (rts >= 0)
        _rts = rts;
    dispatch_async(_queue, ^{
        if (self->_fd >= 0)
            term_serial_set_lines(self->_fd, dtr, rts);
    });
}

#pragma mark - I/O (queue)

- (void)drainSource:(dispatch_source_t)source
{
    if (_fd < 0)
        return;
    for (;;) {
        long n = term_serial_read(_fd, _readBuf, kReadSize);
        if (n == 0)
            return;
        if (n < 0) {
            if (n != -EINTR)
                [self deviceGone:source];
            return;
        }
        [_log writeData:[NSData dataWithBytesNoCopy:_readBuf length:(NSUInteger)n freeWhenDone:NO]];
        if (_pendingLen + (size_t)n > kPendingSize)
            [self deliver];
        if (_pendingLen == 0)
            _pendingNs = clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
        memcpy(_pending + _pendingLen, _readBuf, (size_t)n);
        _pendingLen += (size_t)n;
        // A port that never runs dry keeps this loop (and the queue) busy: hand over on time
        // from here, since the scheduled delivery cannot run until the loop ends.
        if (clock_gettime_nsec_np(CLOCK_UPTIME_RAW) - _pendingNs >= (uint64_t)kDeliverNs) {
            [self deliver];
            continue;
        }
        if (!_deliverScheduled) {
            _deliverScheduled = YES;
            __weak TermSession *weakSelf = self;
            dispatch_after(dispatch_time(DISPATCH_TIME_NOW, kDeliverNs), _queue, ^{
                TermSession *strongSelf = weakSelf;
                if (!strongSelf)
                    return;
                strongSelf->_deliverScheduled = NO;
                [strongSelf deliver];
            });
        }
    }
}

/// Hands the pending bytes to the main queue.
- (void)deliver
{
    if (_pendingLen == 0)
        return;
    NSData *data = [NSData dataWithBytes:_pending length:_pendingLen];
    uint64_t ns = _pendingNs;
    _pendingLen = 0;
    __weak TermSession *weakSelf = self;
    dispatch_async(dispatch_get_main_queue(), ^{
        TermSession *strongSelf = weakSelf;
        if (strongSelf.onData)
            strongSelf.onData(data.bytes, data.length, ns);
    });
}

/// Read failed (ENXIO/EIO once the device is unplugged): stop reading right here so the
/// source does not spin on a dead fd, then report on the main queue.
- (void)deviceGone:(dispatch_source_t)source
{
    [self deliver];
    _fd = -1;
    dispatch_source_cancel(source);
    __weak TermSession *weakSelf = self;
    dispatch_async(dispatch_get_main_queue(), ^{
        TermSession *strongSelf = weakSelf;
        if (!strongSelf || strongSelf->_readSource != source)
            return;   // already closed or reopened
        strongSelf->_readSource = nil;
        [strongSelf setState:strongSelf.autoReconnect ? TermSessionStateWaiting : TermSessionStateClosed];
    });
}

- (void)send:(NSData *)data
{
    if (data.length == 0)
        return;
    dispatch_async(_queue, ^{
        const unsigned char *bytes = data.bytes;
        size_t left = data.length;
        int stalls = 0;
        while (left > 0 && self->_fd >= 0) {
            long n = term_serial_write(self->_fd, bytes, left);
            if (n < 0)
                return;
            if (n == 0) {
                // Output buffer full (flow control or a slow baud): wait briefly, give up after ~1 s.
                if (++stalls > 1000)
                    return;
                usleep(1000);
                continue;
            }
            bytes += n;
            left -= (size_t)n;
        }
    });
}

#pragma mark - Hot-plug

static void on_ports_changed(void *ctx)
{
    TermSession *session = (__bridge TermSession *)ctx;
    if (session.onPortsChanged)
        session.onPortsChanged();
    if (session.state == TermSessionStateWaiting && session.autoReconnect)
        [session tryReconnect:kReconnectTries generation:session->_generation];
}

- (void)tryReconnect:(int)triesLeft generation:(NSUInteger)generation
{
    if (generation != _generation || _state != TermSessionStateWaiting || !_path)
        return;
    if (access(_path.fileSystemRepresentation, F_OK) != 0)
        return;   // not back yet; the next hot-plug event tries again
    if ([self reopen] || triesLeft <= 1)
        return;
    __weak TermSession *weakSelf = self;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, kReconnectDelayNs), dispatch_get_main_queue(), ^{
        [weakSelf tryReconnect:triesLeft - 1 generation:generation];
    });
}

- (void)setAutoReconnect:(BOOL)autoReconnect
{
    _autoReconnect = autoReconnect;
    if (!autoReconnect && _state == TermSessionStateWaiting)
        [self setState:TermSessionStateClosed];
}

#pragma mark - Log

- (BOOL)startLogToURL:(NSURL *)url error:(NSError **)error
{
    if (![NSFileManager.defaultManager fileExistsAtPath:url.path]
        && ![NSData.data writeToURL:url options:NSDataWritingAtomic error:error])
        return NO;
    NSFileHandle *handle = [NSFileHandle fileHandleForWritingToURL:url error:error];
    if (!handle)
        return NO;
    [handle seekToEndOfFile];
    dispatch_sync(_queue, ^{
        [self->_log closeFile];
        self->_log = handle;
    });
    _logging = YES;
    return YES;
}

- (void)stopLog
{
    dispatch_sync(_queue, ^{
        [self->_log closeFile];
        self->_log = nil;
    });
    _logging = NO;
}

@end
