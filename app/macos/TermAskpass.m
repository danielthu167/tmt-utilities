// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import "TermAskpass.h"

#import "TermVault.h"

#import <Security/Security.h>

#include "askpass_wire.h"
#include "ssh_prompt.h"

#include <errno.h>
#include <fcntl.h>
#include <os/lock.h>
#include <poll.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

enum {
    kTokenBytes = 32,
    kMaxPayload = ASKPASS_WIRE_MAX, // prompt / answer cap, same as the helper
    kMaxTokenLine = 128,
};
static const int kWriteTimeoutSec = 5;
static uint64_t gRequestDeadlineNs = 5 * NSEC_PER_SEC;  // whole request: token line + frame
static const int64_t kReplyTimeoutNs = 110 * NSEC_PER_SEC;    // before the helper gives up at 120 s

static int write_all(int fd, const void *buf, size_t len)
{
    const unsigned char *p = buf;
    while (len > 0) {
        ssize_t n = write(fd, p, len);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return -1;
        p += n;
        len -= (size_t)n;
    }
    return 0;
}

/// Reads exactly len bytes before the monotonic deadline (ns); -1 on timeout, EOF or error.
static int read_until(int fd, void *buf, size_t len, uint64_t deadline)
{
    unsigned char *p = buf;
    while (len > 0) {
        uint64_t now = clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
        if (now >= deadline) return -1;
        struct pollfd pfd = {fd, POLLIN, 0};
        int ms = (int)((deadline - now + NSEC_PER_MSEC - 1) / NSEC_PER_MSEC);
        int r = poll(&pfd, 1, ms);
        if (r < 0 && errno == EINTR) continue;
        if (r <= 0) return -1;
        ssize_t n = read(fd, p, len);
        if (n < 0 && (errno == EINTR || errno == EAGAIN)) continue;
        if (n <= 0) return -1;
        p += n;
        len -= (size_t)n;
    }
    return 0;
}

static NSError *posix_error(void)
{
    return [NSError errorWithDomain:NSPOSIXErrorDomain code:errno userInfo:nil];
}

/// Connection state shared by the queue blocks. Blocks retain it instead of the TermAskpass,
/// so the owner can be deallocated (and invalidated) from any thread without waiting.
@interface TermAskpassState : NSObject {
@public
    dispatch_queue_t queue;
    dispatch_source_t source;      // queue-only after init
    NSString *token;
    int listenFd;                  // closed by the source's cancel handler
    os_unfair_lock lock;           // guards clientFd against shutdown() from invalidate
    int clientFd;                  // written only on the queue (under lock); invalidate only reads it
    atomic_bool invalid;
    BOOL suspended;                // queue-only
    NSUInteger generation;         // queue-only; bumps per connection, stale replies ignored
}
@end

@implementation TermAskpassState
@end

static void state_close_client(TermAskpassState *s)
{
    os_unfair_lock_lock(&s->lock);
    int fd = s->clientFd;
    s->clientFd = -1;
    os_unfair_lock_unlock(&s->lock);
    if (fd >= 0) close(fd);
}

static void state_resume(TermAskpassState *s)
{
    if (s->suspended && s->source) {
        s->suspended = NO;
        dispatch_resume(s->source);
    }
}

/// Queue: the final cleanup after invalidate.
static void state_teardown(TermAskpassState *s)
{
    s->generation++;
    if (s->source) {
        dispatch_source_cancel(s->source);
        state_resume(s);   // a suspended source never delivers its cancel
        s->source = nil;
    }
    state_close_client(s);
}

/// Queue: writes the reply for `generation` (once) and reopens the accept loop. Consumes answer
/// and wipes it (TermWipeData), including when generation is stale or the answer is too long.
static void state_finish(TermAskpassState *s, NSUInteger generation, NSMutableData *answer)
{
    if (generation != s->generation) {   // already answered, or invalidated
        TermWipeData(answer);
        return;
    }
    s->generation++;
    os_unfair_lock_lock(&s->lock);
    int fd = s->clientFd;
    os_unfair_lock_unlock(&s->lock);
    if (fd >= 0) {
        unsigned char buf[5 + kMaxPayload];
        size_t n = 0;
        askpass_wire_reply_header(buf, 0, 0);
        if (answer && answer.length <= kMaxPayload) {
            memcpy(buf + 5, answer.bytes, answer.length);
            askpass_wire_reply_header(buf, 1, (uint32_t)answer.length);
            n = answer.length;
        }
        write_all(fd, buf, 5 + n);
        memset_s(buf, sizeof buf, 0, sizeof buf);
    }
    TermWipeData(answer);
    state_close_client(s);
    if (!atomic_load(&s->invalid)) state_resume(s);
}

/// Queue: returns the prompt, or nil when the token is wrong, the request is malformed or
/// it did not arrive within gRequestDeadlineNs.
static NSString *state_read_request(TermAskpassState *s, int fd)
{
    uint64_t deadline = clock_gettime_nsec_np(CLOCK_UPTIME_RAW) + gRequestDeadlineNs;
    char line[kMaxTokenLine];
    size_t len = 0;
    for (;;) {
        char c;
        if (read_until(fd, &c, 1, deadline) != 0) return nil;
        if (c == '\n') break;
        if (len == sizeof line) return nil;
        line[len++] = c;
    }
    int match = askpass_wire_token_equal(s->token.UTF8String, line, len);
    memset_s(line, sizeof line, 0, sizeof line);
    if (!match) return nil;

    unsigned char frame[4 + kMaxPayload];
    const unsigned char *body = NULL;
    uint32_t promptLen = 0;
    if (read_until(fd, frame, 4, deadline) != 0) return nil;
    // parse_frame only fills promptLen on a complete frame (return 1); the header alone (n == 4)
    // never satisfies that, so the declared length is read straight from the header here.
    promptLen = askpass_wire_get_u32le(frame);
    if (!askpass_wire_len_ok(promptLen)) return nil;
    if (read_until(fd, frame + 4, promptLen, deadline) != 0) return nil;
    if (askpass_wire_parse_frame(frame, 4 + promptLen, &body, &promptLen) != 1) return nil;
    NSString *prompt = [[NSString alloc] initWithBytes:body length:promptLen encoding:NSUTF8StringEncoding];
    if (!prompt) {
        prompt = [[NSString alloc] initWithBytes:body length:promptLen encoding:NSISOLatin1StringEncoding];
    }
    memset_s(frame, sizeof frame, 0, sizeof frame);
    return prompt;
}

@implementation TermAskpass {
    TermAskpassState *_state;
    NSString *_dir;
}

- (nullable instancetype)initWithError:(NSError **)error
{
    if (!(self = [super init])) return nil;
    TermAskpassState *s = [TermAskpassState new];
    s->listenFd = -1;
    s->clientFd = -1;
    s->lock = OS_UNFAIR_LOCK_INIT;
    _state = s;

    unsigned char raw[kTokenBytes];
    if (SecRandomCopyBytes(kSecRandomDefault, sizeof raw, raw) != errSecSuccess) {
        if (error) *error = [NSError errorWithDomain:NSOSStatusErrorDomain code:errSecParam userInfo:nil];
        return nil;
    }
    NSMutableString *hex = [NSMutableString stringWithCapacity:kTokenBytes * 2];
    for (size_t i = 0; i < sizeof raw; i++) [hex appendFormat:@"%02x", raw[i]];
    memset(raw, 0, sizeof raw);
    _token = [hex copy];
    s->token = _token;

    // mkdtemp creates the directory 0700.
    NSString *tmpl = [NSTemporaryDirectory() stringByAppendingPathComponent:@"tmt-askpass.XXXXXX"];
    char *dir = strdup(tmpl.fileSystemRepresentation);
    if (!dir || !mkdtemp(dir)) {
        if (error) *error = posix_error();
        free(dir);
        return nil;
    }
    _dir = [NSFileManager.defaultManager stringWithFileSystemRepresentation:dir length:strlen(dir)];
    free(dir);
    _socketPath = [_dir stringByAppendingPathComponent:@"s"];

    struct sockaddr_un addr;
    memset(&addr, 0, sizeof addr);
    addr.sun_family = AF_UNIX;
    const char *path = _socketPath.fileSystemRepresentation;
    if (strlen(path) >= sizeof addr.sun_path) {
        if (error) *error = [NSError errorWithDomain:NSPOSIXErrorDomain code:ENAMETOOLONG userInfo:nil];
        [self invalidate];
        return nil;
    }
    memcpy(addr.sun_path, path, strlen(path) + 1);

    int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    s->listenFd = fd;
    int flags = fd >= 0 ? fcntl(fd, F_GETFL) : -1;
    if (fd < 0 || fcntl(fd, F_SETFD, FD_CLOEXEC) != 0 || flags < 0 ||
        fcntl(fd, F_SETFL, flags | O_NONBLOCK) != 0 ||
        bind(fd, (struct sockaddr *)&addr, sizeof addr) != 0 || listen(fd, 4) != 0) {
        if (error) *error = posix_error();
        [self invalidate];
        return nil;
    }

    s->queue = dispatch_queue_create("term.askpass", DISPATCH_QUEUE_SERIAL);
    s->source = dispatch_source_create(DISPATCH_SOURCE_TYPE_READ, (uintptr_t)fd, 0, s->queue);
    dispatch_source_set_cancel_handler(s->source, ^{ close(fd); });
    __weak TermAskpass *weakSelf = self;
    dispatch_source_set_event_handler(s->source, ^{ [TermAskpass acceptOn:s owner:weakSelf]; });
    dispatch_resume(s->source);
    return self;
}

- (void)dealloc
{
    [self invalidate];
}

/// Queue: accepts one connection, reads its request and hands the prompt to the main queue.
+ (void)acceptOn:(TermAskpassState *)s owner:(__weak TermAskpass *)owner
{
    if (atomic_load(&s->invalid) || s->clientFd >= 0) return;
    int fd = accept(s->listenFd, NULL, NULL);
    if (fd < 0) return;
    int flags = fcntl(fd, F_GETFL);
    struct timeval tv = {kWriteTimeoutSec, 0};
    int one = 1;
    if (fcntl(fd, F_SETFD, FD_CLOEXEC) != 0 || flags < 0 ||
        fcntl(fd, F_SETFL, flags & ~O_NONBLOCK) != 0 ||
        setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof one) != 0 ||
        setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv) != 0) {
        close(fd);
        return;
    }
    os_unfair_lock_lock(&s->lock);
    s->clientFd = fd;              // in flight: invalidate can now shutdown() it
    os_unfair_lock_unlock(&s->lock);
    if (atomic_load(&s->invalid)) {
        state_close_client(s);
        return;
    }

    NSString *prompt = state_read_request(s, fd);
    if (!prompt) {
        state_close_client(s);
        return;
    }

    // One connection at a time: stop accepting until this one is answered.
    NSUInteger generation = ++s->generation;
    dispatch_suspend(s->source);
    s->suspended = YES;

    dispatch_queue_t queue = s->queue;
    void (^reply)(NSMutableData *) = ^(NSMutableData *answer) {
        dispatch_async(queue, ^{ state_finish(s, generation, answer); });
    };
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, kReplyTimeoutNs), queue, ^{
        state_finish(s, generation, nil);
    });

    TermAskpassKind kind = [TermAskpass classifyPrompt:prompt];
    dispatch_async(dispatch_get_main_queue(), ^{
        void (^handler)(NSString *, TermAskpassKind, void (^)(NSMutableData *)) = owner.onPrompt;
        if (handler) handler(prompt, kind, reply);
        else reply(nil);
    });
}

#pragma mark - Public

- (void)invalidate
{
    TermAskpassState *s = _state;
    if (!s || atomic_exchange(&s->invalid, true)) return;
    // Never block on client I/O: shutdown() wakes a queue read stuck on a stalled client
    // at once; the fds themselves are closed on the queue, which still owns their numbers.
    os_unfair_lock_lock(&s->lock);
    if (s->clientFd >= 0) shutdown(s->clientFd, SHUT_RDWR);
    os_unfair_lock_unlock(&s->lock);
    if (_socketPath) unlink(_socketPath.fileSystemRepresentation);
    if (_dir) rmdir(_dir.fileSystemRepresentation);
    if (s->queue) {
        dispatch_async(s->queue, ^{ state_teardown(s); });
    } else if (s->listenFd >= 0) {
        close(s->listenFd);        // init failed before the source took the fd
        s->listenFd = -1;
    }
}

+ (TermAskpassKind)classifyPrompt:(NSString *)prompt
{
    const char *p = prompt.UTF8String ?: "";
    switch (ssh_prompt_classify(p, strlen(p))) {
    case SSH_PROMPT_SECRET: return TermAskpassKindSecret;
    case SSH_PROMPT_HOST_KEY: return TermAskpassKindHostKey;
    default: return TermAskpassKindOther;
    }
}

#ifdef TERM_SSH_TESTING
+ (void)testSetRequestDeadlineNs:(uint64_t)ns { gRequestDeadlineNs = ns ? ns : 5 * NSEC_PER_SEC; }
#endif

@end
