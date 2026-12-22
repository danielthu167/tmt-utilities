// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import <Foundation/Foundation.h>

#import "TermAskpass.h"
#import "TermSSHSession.h"
#import "TermVault.h"

#include "test_util.h"

#include <poll.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

static const char *kID = "111111111111111111111111111111111111";
static NSString *const kKnown = @"/Users/alice/Library/Application Support/com.tmt.utilities.term/known_hosts";

static void make_host(TermHost *h, const char *host, const char *user, TermAuth auth)
{
    memset(h, 0, sizeof(*h));
    strcpy(h->id, kID);
    strcpy(h->label, "Box");
    strcpy(h->host, host);
    strcpy(h->user, user);
    h->port = 22;
    h->auth = auth;
    if (auth == TERM_AUTH_KEY)
        strcpy(h->key_path, "/Users/alice/.ssh/id_ed25519");
}

static BOOL rejected(const TermHost *host, const TermHost *jump, NSString *known, NSInteger code)
{
    NSError *err = nil;
    NSArray *a = TermSSHBuildArgv(host, jump, known, &err);
    return a == nil && [err.domain isEqualToString:TermSSHSessionErrorDomain] && err.code == code;
}

static void test_argv_basic(void)
{
    TermHost h;
    make_host(&h, "example.com", "alice", TERM_AUTH_KEY);
    NSArray<NSString *> *a = TermSSHBuildArgv(&h, NULL, kKnown, NULL);
    CHECK(a != nil);
    CHECK([a.firstObject isEqualToString:@"ssh"]);
    CHECK([a[1] isEqualToString:@"-F"] && [a[2] isEqualToString:@"/dev/null"]);
    NSString *knownOption = [NSString stringWithFormat:@"UserKnownHostsFile=\"%@\"", kKnown];
    CHECK([a containsObject:knownOption]);
    CHECK([a containsObject:@"IdentitiesOnly=yes"]);
    CHECK([a.lastObject isEqualToString:@"alice@example.com"]);
    CHECK([a[a.count - 2] isEqualToString:@"22"]);
}

static void test_argv_rejects(void)
{
    TermHost h;
    make_host(&h, "-oProxyCommand=evil", "alice", TERM_AUTH_PASSWORD);
    CHECK(rejected(&h, NULL, kKnown, TermSSHSessionErrorInvalidHost));
    make_host(&h, "example.com", "-lroot", TERM_AUTH_PASSWORD);
    CHECK(rejected(&h, NULL, kKnown, TermSSHSessionErrorInvalidHost));
    make_host(&h, "example.com", "al ice", TERM_AUTH_PASSWORD);
    CHECK(rejected(&h, NULL, kKnown, TermSSHSessionErrorInvalidHost));
    make_host(&h, "example.com", "alice", TERM_AUTH_KEY);
    strcpy(h.key_path, "/tmp/%d/key");
    CHECK(rejected(&h, NULL, kKnown, TermSSHSessionErrorInvalidHost));
    make_host(&h, "example.com", "alice", TERM_AUTH_PASSWORD);
    CHECK(rejected(&h, NULL, @"/tmp/%h/known_hosts", TermSSHSessionErrorInvalidHost));
    CHECK(rejected(&h, NULL, @"/tmp/a\"b/known_hosts", TermSSHSessionErrorInvalidHost));

    TermHost j;
    make_host(&j, "jump$(id)", "bob", TERM_AUTH_PASSWORD);
    CHECK(rejected(&h, &j, kKnown, TermSSHSessionErrorInvalidJump));
    make_host(&j, "jump.example", "bob;id", TERM_AUTH_PASSWORD);
    CHECK(rejected(&h, &j, kKnown, TermSSHSessionErrorInvalidJump));
    make_host(&j, "jump.example", "bob", TERM_AUTH_KEY);
    strcpy(j.key_path, "/tmp/%u");
    CHECK(rejected(&h, &j, kKnown, TermSSHSessionErrorInvalidJump));
    // The target's name goes inside '[%h]:%p' of the jump command.
    make_host(&j, "jump.example", "bob", TERM_AUTH_PASSWORD);
    make_host(&h, "a';id;'", "alice", TERM_AUTH_PASSWORD);
    CHECK(rejected(&h, &j, kKnown, TermSSHSessionErrorInvalidHost));
}

static void test_argv_jump_quoting(void)
{
    TermHost h, j;
    make_host(&h, "example.com", "alice", TERM_AUTH_PASSWORD);
    make_host(&j, "jump.example", "bob", TERM_AUTH_KEY);
    NSArray<NSString *> *a = TermSSHBuildArgv(&h, &j, @"/tmp/it's here/kh", NULL);
    CHECK(a != nil);
    NSString *proxy = nil;
    for (NSString *s in a)
        if ([s hasPrefix:@"ProxyCommand="])
            proxy = s;
    CHECK(proxy != nil);
    CHECK([proxy containsString:@"-o 'UserKnownHostsFile=\"/tmp/it'\\''s here/kh\"'"]);
    CHECK([a containsObject:@"UserKnownHostsFile=\"/tmp/it's here/kh\""]);
    CHECK([proxy containsString:@"-i '/Users/alice/.ssh/id_ed25519'"]);
    CHECK([proxy hasSuffix:@"-p 22 -W '[%h]:%p' bob@jump.example"]);
    CHECK(![a containsObject:@"-J"]);
}

static void check_kind(NSString *prompt, const TermHost *h, NSString *expected)
{
    NSString *got = TermSSHSecretKindForPrompt(prompt, h, @"carol");
    if (!(got == expected || [got isEqualToString:expected])) {
        fprintf(stderr, "prompt \"%s\": expected %s, got %s\n", prompt.UTF8String,
                expected.UTF8String ?: "nil", got.UTF8String ?: "nil");
        g_test_failures++;
    }
}

static void test_secret_kind(void)
{
    TermHost h;
    make_host(&h, "Example.COM", "alice", TERM_AUTH_KEY);
    check_kind(@"alice@example.com's password: ", &h, @"password");
    check_kind(@"(alice@example.com) Password: ", &h, @"password");
    check_kind(@"Enter passphrase for key '/Users/alice/.ssh/id_ed25519': ", &h, @"passphrase");

    // A jump host's own prompts.
    check_kind(@"bob@jump.example's password: ", &h, nil);
    check_kind(@"(bob@jump.example) Password: ", &h, nil);
    check_kind(@"Enter passphrase for key '/Users/bob/.ssh/id_rsa': ", &h, nil);
    // Server-worded keyboard-interactive text.
    check_kind(@"(alice@example.com) Enter your password or passphrase:", &h, nil);
    check_kind(@"(alice@example.com) Verification code:", &h, nil);
    check_kind(@"Please type your passphrase", &h, nil);
    check_kind(@"xalice@example.com's password: ", &h, nil);

    // No user on the host: ssh uses the local user name.
    make_host(&h, "example.com", "", TERM_AUTH_PASSWORD);
    check_kind(@"carol@example.com's password: ", &h, @"password");
    // A password host never answers a key passphrase.
    check_kind(@"Enter passphrase for key '/Users/alice/.ssh/id_ed25519': ", &h, nil);

    // ssh truncates the user to 30 characters in the password prompt.
    make_host(&h, "example.com", "abcdefghijklmnopqrstuvwxyz0123456789", TERM_AUTH_PASSWORD);
    check_kind(@"abcdefghijklmnopqrstuvwxyz0123@example.com's password: ", &h, @"password");

    // kbd-int prefix is not truncated by ssh.
    // TermHost fields hold 127 chars (TERM_HOST_STR = 128); a 100-char user is well past the
    // 30-char cut of the password prompt.
    NSString *longUser = [@"" stringByPaddingToLength:100 withString:@"u" startingAtIndex:0];
    NSString *longHost = [[@"" stringByPaddingToLength:110 withString:@"h" startingAtIndex:0]
        stringByAppendingString:@".example"];
    make_host(&h, longHost.UTF8String, longUser.UTF8String, TERM_AUTH_PASSWORD);
    check_kind([NSString stringWithFormat:@"(%@@%@) Password: ", longUser, longHost], &h, @"password");
    check_kind([NSString stringWithFormat:@"(%@@%@) Password: ", [longUser substringToIndex:30], longHost], &h, nil);
}

static void test_known_hosts_path(void)
{
    NSURL *base = [NSURL fileURLWithPath:[NSTemporaryDirectory() stringByAppendingPathComponent:
                                          [NSUUID UUID].UUIDString] isDirectory:YES];
    NSError *err = nil;
    CHECK(TermSSHKnownHostsPath(nil, base, &err) == nil && err.code == TermSSHSessionErrorAppSupport);
    err = nil;
    NSString *p = TermSSHKnownHostsPath(@"com.example.beta", base, &err);
    CHECK([p hasSuffix:@"/com.example.beta/known_hosts"] && err == nil);
    NSDictionary *attrs = [NSFileManager.defaultManager attributesOfItemAtPath:
                           p.stringByDeletingLastPathComponent error:NULL];
    CHECK([attrs[NSFilePosixPermissions] shortValue] == 0700);
    NSString *file = [base.path stringByAppendingPathComponent:@"blocker"];
    [@"x" writeToFile:file atomically:NO encoding:NSUTF8StringEncoding error:NULL];
    err = nil;
    CHECK(TermSSHKnownHostsPath(@"id", [NSURL fileURLWithPath:file], &err) == nil &&
          err.code == TermSSHSessionErrorAppSupport);

    NSString *loosePath = [base.path stringByAppendingPathComponent:@"com.example.loose"];
    [NSFileManager.defaultManager createDirectoryAtPath:loosePath withIntermediateDirectories:YES
        attributes:@{NSFilePosixPermissions: @0755} error:NULL];
    err = nil;
    NSString *p2 = TermSSHKnownHostsPath(@"com.example.loose", base, &err);
    CHECK(p2 != nil && err == nil);
    NSDictionary *looseAttrs = [NSFileManager.defaultManager attributesOfItemAtPath:loosePath error:NULL];
    CHECK([looseAttrs[NSFilePosixPermissions] shortValue] == 0700);

    [NSFileManager.defaultManager removeItemAtURL:base error:NULL];
}

static void test_secret_data(void)
{
    NSMutableData *d = TermSecretData(@"päss");
    CHECK(d.length == 5 && memcmp(d.bytes, "p\xc3\xa4ss", 5) == 0);
    TermWipeData(d);
    CHECK(d.length == 0);
    CHECK(TermSecretData(nil) == nil);
    TermWipeData(nil);
}

static void test_pending_secret_wiped(void)
{
    TermSSHSession *s = [[TermSSHSession alloc] initWithExecutable:@"/usr/bin/true" argv:@[@"true"]];
    TermHost h;
    make_host(&h, "example.com", "alice", TERM_AUTH_PASSWORD);
    [s testSetHost:h];   // TermSSHSecretKindForPrompt needs the host's user and name
    s.promptUI = ^(NSString *p, TermAskpassKind k, NSString *sk, TermSSHPromptReply reply) {
        (void)p; (void)k; (void)sk; reply(TermSecretData(@"hunter2"), YES);
    };
    __block NSMutableData *sent = nil;
    [s testPrompt:@"alice@example.com's password: " kind:TermAskpassKindSecret
            reply:^(NSMutableData *a) { sent = a; }];
    CHECK(sent.length == 7);
    NSMutableData *held = [s testPendingSecret];
    CHECK(held != nil && held.length == 7 && memcmp(held.bytes, "hunter2", 7) == 0);
    CHECK(held != sent);   // the held copy is a separate object from the buffer handed to askpass
    s.promptUI = ^(NSString *p, TermAskpassKind k, NSString *sk, TermSSHPromptReply reply) {
        (void)p; (void)k; (void)sk; reply(nil, NO);
    };
    [s testPrompt:@"alice@example.com's password: " kind:TermAskpassKindSecret
            reply:^(NSMutableData *a) { (void)a; }];   // asked again: pending is dropped
    CHECK(held.length == 0);
}

static void test_classify(void)
{
    CHECK([TermAskpass classifyPrompt:@"alice@example.com's password: "] == TermAskpassKindSecret);
    CHECK([TermAskpass classifyPrompt:@"Enter passphrase for key '/k': "] == TermAskpassKindSecret);
    CHECK([TermAskpass classifyPrompt:
        @"The authenticity of host 'x' can't be established.\n"
        @"Are you sure you want to continue connecting (yes/no/[fingerprint])? "] == TermAskpassKindHostKey);
    CHECK([TermAskpass classifyPrompt:@"(alice@example.com) Verification code: "] == TermAskpassKindOther);
    CHECK([TermAskpass classifyPrompt:@"(a@b) The authenticity of host 'x' (yes/no/[fingerprint])? "] == TermAskpassKindOther);
}

static int connect_to(NSString *path)
{
    int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    // The listener may close a rejected connection while this side still writes: EPIPE, not SIGPIPE.
    int on = 1;
    setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof on);
    struct sockaddr_un a = {0};
    a.sun_family = AF_UNIX;
    strlcpy(a.sun_path, path.fileSystemRepresentation, sizeof a.sun_path);
    if (connect(fd, (struct sockaddr *)&a, sizeof a) != 0) { close(fd); return -1; }
    return fd;
}

/// 1 when the peer closed within ms (read returns 0 / error).
static int closed_within(int fd, int ms)
{
    struct pollfd p = {fd, POLLIN, 0};
    if (poll(&p, 1, ms) <= 0) return 0;
    char c;
    return read(fd, &c, 1) <= 0;
}

static void send_request(int fd, const char *token, uint32_t len, const char *body, size_t bodyLen)
{
    unsigned char h[4] = {(unsigned char)(len & 0xff), (unsigned char)((len >> 8) & 0xff),
                           (unsigned char)((len >> 16) & 0xff), (unsigned char)((len >> 24) & 0xff)};
    ssize_t r;
    r = write(fd, token, strlen(token)); (void)r;
    r = write(fd, "\n", 1); (void)r;
    r = write(fd, h, 4); (void)r;
    if (bodyLen) { r = write(fd, body, bodyLen); (void)r; }
}

static void pump(double seconds)
{
    [NSRunLoop.mainRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:seconds]];
}

static void test_askpass_wire_rejects(void)
{
    [TermAskpass testSetRequestDeadlineNs:200 * NSEC_PER_MSEC];
    TermAskpass *ap = [[TermAskpass alloc] initWithError:NULL];
    CHECK(ap != nil);
    __block int prompts = 0;
    ap.onPrompt = ^(NSString *p, TermAskpassKind k, void (^reply)(NSMutableData *)) { (void)p; (void)k; prompts++; reply(nil); };

    int fd = connect_to(ap.socketPath);                       // wrong token
    send_request(fd, "0000", 2, "hi", 2);
    CHECK(closed_within(fd, 1000)); close(fd);

    fd = connect_to(ap.socketPath);                           // oversized frame
    send_request(fd, ap.token.UTF8String, 4097, NULL, 0);
    CHECK(closed_within(fd, 1000)); close(fd);

    fd = connect_to(ap.socketPath);                           // silent past the deadline
    CHECK(closed_within(fd, 1000)); close(fd);

    fd = connect_to(ap.socketPath);                           // listener still serves
    send_request(fd, ap.token.UTF8String, 2, "hi", 2);
    for (int i = 0; i < 50 && prompts == 0; i++) pump(0.02);
    CHECK(prompts == 1);
    unsigned char r[5] = {9};
    struct pollfd p = {fd, POLLIN, 0};
    CHECK(poll(&p, 1, 1000) == 1 && read(fd, r, 5) == 5 && r[0] == 0);
    close(fd);
    [ap invalidate];
    [TermAskpass testSetRequestDeadlineNs:0];
}

static void test_sftp_argv(void)
{
    TermHost h, j;
    make_host(&h, "example.com", "alice", TERM_AUTH_PASSWORD);
    NSArray<NSString *> *term = TermSSHBuildArgv(&h, NULL, kKnown, NULL);
    NSArray<NSString *> *sftp = TermSSHBuildSFTPArgv(&h, NULL, kKnown, NULL);
    CHECK(term != nil && sftp != nil);
    NSMutableArray *want = [term mutableCopy];
    NSUInteger p = [want indexOfObject:@"-p"];
    CHECK(p != NSNotFound);
    [want insertObjects:@[@"-o", @"ServerAliveInterval=15", @"-T", @"-s"]
              atIndexes:[NSIndexSet indexSetWithIndexesInRange:NSMakeRange(p, 4)]];
    [want addObject:@"sftp"];
    CHECK([sftp isEqualToArray:want]);

    make_host(&h, "example.com", "alice", TERM_AUTH_KEY);
    make_host(&j, "jump.example", "bob", TERM_AUTH_KEY);
    term = TermSSHBuildArgv(&h, &j, kKnown, NULL);
    sftp = TermSSHBuildSFTPArgv(&h, &j, kKnown, NULL);
    NSString *termProxy = nil, *sftpProxy = nil;
    for (NSString *s in term)
        if ([s hasPrefix:@"ProxyCommand="])
            termProxy = s;
    for (NSString *s in sftp)
        if ([s hasPrefix:@"ProxyCommand="])
            sftpProxy = s;
    CHECK(termProxy != nil && [termProxy isEqualToString:sftpProxy]);
    CHECK([sftp containsObject:@"IdentitiesOnly=yes"]);
    CHECK([sftp.lastObject isEqualToString:@"sftp"]);

    NSError *err = nil;
    make_host(&h, "-oProxyCommand=evil", "alice", TERM_AUTH_PASSWORD);
    CHECK(TermSSHBuildSFTPArgv(&h, NULL, kKnown, &err) == nil && err.code == TermSSHSessionErrorInvalidHost);
    make_host(&h, "example.com", "alice", TERM_AUTH_PASSWORD);
    make_host(&j, "jump$(id)", "bob", TERM_AUTH_PASSWORD);
    err = nil;
    CHECK(TermSSHBuildSFTPArgv(&h, &j, kKnown, &err) == nil && err.code == TermSSHSessionErrorInvalidJump);
    make_host(&j, "jump.example", "bob;id", TERM_AUTH_PASSWORD);
    err = nil;
    CHECK(TermSSHBuildSFTPArgv(&h, &j, kKnown, &err) == nil && err.code == TermSSHSessionErrorInvalidJump);
}

static void test_auth_environment(void)
{
    TermHost h;
    make_host(&h, "example.com", "alice", TERM_AUTH_PASSWORD);
    TermSSHAuth *auth = [[TermSSHAuth alloc] initWithHost:h vault:nil];
    auth.helperPath = @"/usr/bin/true";
    NSArray<NSString *> *base = @[@"LANG=en_US.UTF-8", @"PATH=/usr/bin:/bin"];
    NSError *err = nil;
    NSArray<NSString *> *env = [auth environmentWithBase:base error:&err];
    CHECK(env != nil && err == nil);
    CHECK(env.count >= 7);
    CHECK([[env subarrayWithRange:NSMakeRange(0, 2)] isEqualToArray:base]);
    CHECK([env[2] isEqualToString:@"SSH_ASKPASS=/usr/bin/true"]);
    CHECK([env[3] isEqualToString:@"SSH_ASKPASS_REQUIRE=force"]);
    CHECK([env[4] isEqualToString:@"DISPLAY=:0"]);
    CHECK([env[5] hasPrefix:@"TMT_ASKPASS_SOCK="]);
    NSString *sock = [env[5] substringFromIndex:17];
    CHECK([NSFileManager.defaultManager fileExistsAtPath:sock]);
    CHECK([env[6] hasPrefix:@"TMT_ASKPASS_TOKEN="]);
    NSString *token = [env[6] substringFromIndex:18];
    NSCharacterSet *notHex = [NSCharacterSet characterSetWithCharactersInString:@"0123456789abcdefABCDEF"].invertedSet;
    CHECK(token.length == 64 && [token rangeOfCharacterFromSet:notHex].location == NSNotFound);
    [auth invalidate];
    CHECK(![NSFileManager.defaultManager fileExistsAtPath:sock]);

    TermSSHAuth *missing = [[TermSSHAuth alloc] initWithHost:h vault:nil];
    missing.helperPath = @"/nonexistent";
    err = nil;
    CHECK([missing environmentWithBase:base error:&err] == nil);
    CHECK([err.domain isEqualToString:TermSSHSessionErrorDomain] && err.code == TermSSHSessionErrorAskpassMissing);
}

static void test_auth_commit_without_vault(void)
{
    TermHost h;
    make_host(&h, "example.com", "alice", TERM_AUTH_PASSWORD);
    TermSSHAuth *auth = [[TermSSHAuth alloc] initWithHost:h vault:nil];
    auth.promptUI = ^(NSString *p, TermAskpassKind k, NSString *sk, TermSSHPromptReply reply) {
        (void)p; (void)k; (void)sk; reply(TermSecretData(@"hunter2"), YES);
    };
    __block NSMutableData *sent = nil;
    [auth handlePrompt:@"alice@example.com's password: " kind:TermAskpassKindSecret
                 reply:^(NSMutableData *a) { sent = a; }];
    CHECK(sent.length == 7);
    NSMutableData *held = [auth testPendingSecret];
    CHECK(held.length == 7);
    [auth commitPendingSecret];
    CHECK(held.length == 0);
    CHECK([auth testPendingSecret] == nil);
}

static void test_auth_rejects_after_invalidate(void)
{
    TermHost h;
    make_host(&h, "example.com", "alice", TERM_AUTH_PASSWORD);
    TermSSHAuth *auth = [[TermSSHAuth alloc] initWithHost:h vault:nil];
    __block int asked = 0;
    auth.promptUI = ^(NSString *p, TermAskpassKind k, NSString *sk, TermSSHPromptReply reply) {
        (void)p; (void)k; (void)sk; asked++; reply(TermSecretData(@"x"), NO);
    };
    [auth invalidate];
    __block BOOL called = NO;
    __block NSMutableData *got = [NSMutableData dataWithLength:1];
    [auth handlePrompt:@"alice@example.com's password: " kind:TermAskpassKindSecret
                 reply:^(NSMutableData *a) { called = YES; got = a; }];
    CHECK(called && got == nil);
    CHECK(asked == 0);
}

int main(void)
{
    @autoreleasepool {
        test_sftp_argv();
        test_auth_environment();
        test_auth_commit_without_vault();
        test_auth_rejects_after_invalidate();
        test_argv_basic();
        test_argv_rejects();
        test_argv_jump_quoting();
        test_secret_kind();
        test_known_hosts_path();
        test_secret_data();
        test_pending_secret_wiped();
        test_classify();
        test_askpass_wire_rejects();
    }
    return TEST_RESULT();
}
