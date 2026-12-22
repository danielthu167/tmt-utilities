// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import <Foundation/Foundation.h>

#import "TermSFTPClient.h"
#import "TermSFTPModel.h"
#import "TermSFTPTransfers.h"

#include "test_util.h"

#include <errno.h>
#include <fcntl.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#pragma mark - Helpers

static void put_u32(NSMutableData *d, uint32_t v)
{
    unsigned char b[4] = {(unsigned char)(v >> 24), (unsigned char)(v >> 16), (unsigned char)(v >> 8), (unsigned char)v};
    [d appendBytes:b length:4];
}

static void put_str(NSMutableData *d, const char *s, size_t n)
{
    put_u32(d, (uint32_t)n);
    [d appendBytes:s length:n];
}

/// A NAME packet: every entry gets flags PERMISSIONS|SIZE, the given mode and size 3.
static NSData *name_packet(const char *const *names, const size_t *lens, const uint32_t *modes, int count)
{
    NSMutableData *body = [NSMutableData data];
    unsigned char type = SFTP_FXP_NAME;
    [body appendBytes:&type length:1];
    put_u32(body, 1);
    put_u32(body, (uint32_t)count);
    for (int i = 0; i < count; i++) {
        put_str(body, names[i], lens[i]);
        put_str(body, "long", 4);
        put_u32(body, SFTP_ATTR_SIZE | SFTP_ATTR_PERMISSIONS);
        put_u32(body, 0);
        put_u32(body, 3);
        put_u32(body, modes[i]);
    }
    NSMutableData *pkt = [NSMutableData data];
    put_u32(pkt, (uint32_t)body.length);
    [pkt appendData:body];
    return pkt;
}

static NSString *make_temp_dir(void)
{
    NSString *t = [NSTemporaryDirectory() stringByAppendingPathComponent:
                   [@"sftp-test-" stringByAppendingString:NSUUID.UUID.UUIDString]];
    [NSFileManager.defaultManager createDirectoryAtPath:t withIntermediateDirectories:YES attributes:nil error:NULL];
    char real[PATH_MAX];
    return realpath(t.fileSystemRepresentation, real) ? @(real) : t;
}

static TermSFTPEntry *find_entry(NSArray<TermSFTPEntry *> *entries, NSString *name)
{
    for (TermSFTPEntry *e in entries)
        if ([e.name isEqualToString:name])
            return e;
    return nil;
}

#pragma mark - Model

static void test_entries_from_name(void)
{
    const char *const names[] = {".", "..", "../evil", "a/b", "ok.txt", ".cfg", "\xff\xfe"};
    const size_t lens[] = {1, 2, 7, 3, 6, 4, 2};
    const uint32_t modes[] = {040755, 040755, 0100644, 0100644, 0100644, 0100600, 0100644};
    NSData *pkt = name_packet(names, lens, modes, 7);
    SftpReply r;
    CHECK(sftp_parse(pkt.bytes, pkt.length, &r) == 0);
    NSUInteger dropped = 0;
    NSArray<TermSFTPEntry *> *e = TermSFTPEntriesFromName(&r, &dropped);
    CHECK(e.count == 3);
    CHECK(dropped == 2);
    TermSFTPEntry *ok = find_entry(e, @"ok.txt");
    CHECK(ok != nil && ok.supported && !ok.hidden && ok.kind == TermSFTPEntryFile);
    CHECK(ok.size.unsignedLongLongValue == 3 && ok.permissions == 0100644);
    TermSFTPEntry *cfg = find_entry(e, @".cfg");
    CHECK(cfg != nil && cfg.hidden && cfg.supported);
    TermSFTPEntry *bad = nil;
    for (TermSFTPEntry *x in e)
        if (!x.supported)
            bad = x;
    CHECK(bad != nil && bad.name.length == 2);
}

static TermSFTPEntry *entry(NSString *name, TermSFTPEntryKind kind)
{
    return [[TermSFTPEntry alloc] initWithName:name kind:kind size:kind == TermSFTPEntryFile ? @1 : nil
                                      modified:nil permissions:0 hidden:[name hasPrefix:@"."] supported:YES];
}

static void test_sorted_entries(void)
{
    NSArray *in = @[entry(@"file10", TermSFTPEntryFile), entry(@"zdir", TermSFTPEntryFolder),
                    entry(@"file2", TermSFTPEntryFile), entry(@".hid", TermSFTPEntryFile),
                    entry(@"adir", TermSFTPEntryFolder)];
    NSArray<TermSFTPEntry *> *s = TermSFTPSortedEntries(in, NO);
    CHECK(s.count == 4);
    CHECK([s[0].name isEqualToString:@"adir"] && [s[1].name isEqualToString:@"zdir"]);
    CHECK([s[2].name isEqualToString:@"file2"] && [s[3].name isEqualToString:@"file10"]);
    s = TermSFTPSortedEntries(in, YES);
    CHECK(s.count == 5 && find_entry(s, @".hid") != nil);
}

static void test_paths(void)
{
    CHECK([TermSFTPJoinPath(@"/", @"a") isEqualToString:@"/a"]);
    CHECK([TermSFTPJoinPath(@"/a", @"b") isEqualToString:@"/a/b"]);
    CHECK(TermSFTPJoinPath(@"/a", @"..") == nil);
    CHECK(TermSFTPJoinPath(@"/a", @"x/y") == nil);
    CHECK([TermSFTPParentPath(@"/a/b") isEqualToString:@"/a"]);
    CHECK([TermSFTPParentPath(@"/") isEqualToString:@"/"]);
    CHECK([TermSFTPExpandTilde(@"~", @"/home/u") isEqualToString:@"/home/u"]);
    CHECK([TermSFTPExpandTilde(@"~/x", @"/home/u") isEqualToString:@"/home/u/x"]);
    CHECK([TermSFTPExpandTilde(@"/x", @"/home/u") isEqualToString:@"/x"]);
    CHECK([TermSFTPExpandTilde(@"~x", @"/home/u") isEqualToString:@"~x"]);
    NSString *nfd = @"Việt";
    NSString *joined = TermSFTPJoinPath(@"/d", nfd);
    CHECK(strcmp(joined.UTF8String, "/d/Vi\xe1\xbb\x87t") == 0);
    // A name the server listed keeps its own spelling (here decomposed).
    NSString *listed = TermSFTPJoinListedPath(@"/d", @"Vie\u0323\u0302t");
    CHECK(strcmp(listed.UTF8String, "/d/Vie\xcc\xa3\xcc\x82t") == 0);
}

static void test_conflicts(void)
{
    NSString *nfd = @"Việt", *nfc = @"Việt";
    NSArray<NSString *> *c = TermSFTPConflictingNames(@[@"a", nfd], @[nfc, @"c"]);
    CHECK(c.count == 1);
    CHECK([c.firstObject.precomposedStringWithCanonicalMapping isEqualToString:nfc]);
    CHECK(TermSFTPConflictingNames(@[@"x"], @[]).count == 0);
}

static void test_local_listing(void)
{
    NSString *dir = make_temp_dir();
    NSFileManager *fm = NSFileManager.defaultManager;
    [@"hello" writeToFile:[dir stringByAppendingPathComponent:@"f.txt"] atomically:NO encoding:NSUTF8StringEncoding error:NULL];
    [fm createDirectoryAtPath:[dir stringByAppendingPathComponent:@"sub"] withIntermediateDirectories:NO attributes:nil error:NULL];
    [@"x" writeToFile:[dir stringByAppendingPathComponent:@".hidden"] atomically:NO encoding:NSUTF8StringEncoding error:NULL];
    [fm createSymbolicLinkAtPath:[dir stringByAppendingPathComponent:@"link"] withDestinationPath:@"f.txt" error:NULL];
    NSError *err = nil;
    NSArray<TermSFTPEntry *> *e = TermSFTPListLocal([NSURL fileURLWithPath:dir], &err);
    CHECK(e != nil && e.count == 4);
    TermSFTPEntry *f = find_entry(e, @"f.txt");
    CHECK(f.kind == TermSFTPEntryFile && f.size.unsignedLongLongValue == 5 && !f.hidden);
    CHECK((f.permissions & S_IFMT) == S_IFREG);
    CHECK(find_entry(e, @"sub").kind == TermSFTPEntryFolder);
    CHECK(find_entry(e, @".hidden").hidden);
    CHECK(find_entry(e, @"link").kind == TermSFTPEntryLink);
    CHECK(f.modified != nil);

    err = nil;
    CHECK(TermSFTPListLocal([NSURL fileURLWithPath:[dir stringByAppendingPathComponent:@"missing"]], &err) == nil);
    CHECK([err.domain isEqualToString:TermSFTPErrorDomain] && err.code == TermSFTPErrorLocal);
    NSError *under = err.userInfo[NSUnderlyingErrorKey];
    CHECK([under.domain isEqualToString:NSPOSIXErrorDomain] && under.code == ENOENT);
    [fm removeItemAtPath:dir error:NULL];
}

static void test_download_mode(void)
{
    CHECK(TermSFTPDownloadMode(0640, YES) == 0640);
    CHECK(TermSFTPDownloadMode(0100777, YES) == 0755);
    CHECK(TermSFTPDownloadMode(0400, YES) == 0600);
    CHECK(TermSFTPDownloadMode(0, NO) == 0644);
}

static void test_errors(void)
{
    NSError *e = TermSFTPStatusError(2);
    CHECK([e.domain isEqualToString:TermSFTPErrorDomain] && e.code == TermSFTPErrorStatus);
    CHECK([e.userInfo[TermSFTPStatusCodeKey] integerValue] == 2);
    for (uint32_t code = 1; code <= 8; code++)
        CHECK(TermSFTPErrorText(TermSFTPStatusError(code)).length > 0);
    NSInteger codes[] = {TermSFTPErrorProtocol, TermSFTPErrorNotSFTP, TermSFTPErrorVersion, TermSFTPErrorDisconnected,
                         TermSFTPErrorName, TermSFTPErrorExists, TermSFTPErrorTooMany};
    for (size_t i = 0; i < sizeof codes / sizeof codes[0]; i++)
        CHECK(TermSFTPErrorText([NSError errorWithDomain:TermSFTPErrorDomain code:codes[i] userInfo:nil]).length > 0);
    CHECK(TermSFTPErrorText(TermSFTPLocalError(ENOSPC)).length > 0);
    CHECK(TermSFTPErrorText(TermSFTPLocalError(EACCES)).length > 0);
    CHECK(TermSFTPErrorText(TermSFTPLocalError(EIO)).length > 0);
    CHECK(TermSFTPErrorText([NSError errorWithDomain:TermSFTPErrorDomain code:TermSFTPErrorCancelled userInfo:nil]).length == 0);
    NSError *local = TermSFTPLocalError(ENOENT);
    CHECK(local.code == TermSFTPErrorLocal && [local.userInfo[NSUnderlyingErrorKey] code] == ENOENT);
}

#pragma mark - Client

static NSString *const kServer = @"/usr/libexec/sftp-server";

static BOOL have_server(const char *test)
{
    if ([NSFileManager.defaultManager isExecutableFileAtPath:kServer])
        return YES;
    printf("%s: skipped, %s is not executable\n", test, kServer.UTF8String);
    return NO;
}

/// Pumps the main run loop until cond() is true (20 s cap). Returns cond().
static BOOL wait_until(BOOL (^cond)(void))
{
    NSDate *end = [NSDate dateWithTimeIntervalSinceNow:20];
    while (!cond() && [end timeIntervalSinceNow] > 0)
        [NSRunLoop.mainRunLoop runMode:NSDefaultRunLoopMode beforeDate:[NSDate dateWithTimeIntervalSinceNow:0.01]];
    return cond();
}

static void pump_for(double seconds)
{
    [NSRunLoop.mainRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:seconds]];
}

/// A client on sftp-server rooted at dir, already Ready (nil when it did not get there).
static TermSFTPClient *ready_client(NSString *dir)
{
    TermSFTPClient *c = [[TermSFTPClient alloc] initWithExecutable:kServer argv:@[@"sftp-server", @"-d", dir]];
    __block BOOL ready = NO;
    c.onReady = ^{ ready = YES; };
    NSError *err = nil;
    CHECK([c startWithError:&err]);
    CHECK(wait_until(^BOOL { return ready; }));
    CHECK(c.state == TermSFTPClientReady);
    return ready ? c : nil;
}

static NSError *closed_error(NSString *path, NSArray<NSString *> *argv)
{
    TermSFTPClient *c = [[TermSFTPClient alloc] initWithExecutable:path argv:argv];
    __block NSError *closed = nil;
    __block BOOL ready = NO;
    c.onReady = ^{ ready = YES; };
    c.onClosed = ^(NSError *e) { closed = e; };
    CHECK([c startWithError:NULL]);
    CHECK(wait_until(^BOOL { return closed != nil; }));
    CHECK(!ready);
    CHECK(c.state == TermSFTPClientClosed);
    return closed;
}

static void test_client_browse(void)
{
    if (!have_server(__func__))
        return;
    NSString *dir = make_temp_dir();
    NSFileManager *fm = NSFileManager.defaultManager;
    [@"hello" writeToFile:[dir stringByAppendingPathComponent:@"a.txt"] atomically:NO encoding:NSUTF8StringEncoding error:NULL];
    [fm createDirectoryAtPath:[dir stringByAppendingPathComponent:@"sub"] withIntermediateDirectories:NO attributes:nil error:NULL];
    [@"x" writeToFile:[dir stringByAppendingPathComponent:@".hidden"] atomically:NO encoding:NSUTF8StringEncoding error:NULL];
    [fm createSymbolicLinkAtPath:[dir stringByAppendingPathComponent:@"l"] withDestinationPath:@"sub" error:NULL];

    TermSFTPClient *c = ready_client(dir);
    __block NSString *home = nil;
    __block NSError *err = nil;
    __block BOOL done = NO;
    [c realPath:@"." completion:^(NSString *p, NSError *e) { home = p; err = e; done = YES; }];
    CHECK(wait_until(^BOOL { return done; }));
    CHECK([home isEqualToString:dir]);

    __block NSArray<TermSFTPEntry *> *entries = nil;
    done = NO;
    [c listDirectory:dir completion:^(NSArray *e, NSError *error) { entries = e; err = error; done = YES; }];
    CHECK(wait_until(^BOOL { return done; }));
    CHECK(err == nil && entries.count == 4);
    CHECK(find_entry(entries, @"a.txt").kind == TermSFTPEntryFile);
    CHECK(find_entry(entries, @"a.txt").size.unsignedLongLongValue == 5);
    CHECK(find_entry(entries, @"sub").kind == TermSFTPEntryFolder);
    CHECK(find_entry(entries, @".hidden").kind == TermSFTPEntryFile && find_entry(entries, @".hidden").hidden);
    CHECK(find_entry(entries, @"l").kind == TermSFTPEntryLink);

    __block TermSFTPEntry *st = nil;
    done = NO;
    [c stat:[dir stringByAppendingPathComponent:@"sub"] completion:^(TermSFTPEntry *e, NSError *error) {
        st = e; err = error; done = YES;
    }];
    CHECK(wait_until(^BOOL { return done; }));
    CHECK(st.kind == TermSFTPEntryFolder && [st.name isEqualToString:@"sub"]);

    done = NO;
    [c stat:[dir stringByAppendingPathComponent:@"missing"] completion:^(TermSFTPEntry *e, NSError *error) {
        st = e; err = error; done = YES;
    }];
    CHECK(wait_until(^BOOL { return done; }));
    CHECK(st == nil && err.code == TermSFTPErrorStatus && [err.userInfo[TermSFTPStatusCodeKey] intValue] == 2);
    [c close];
    [fm removeItemAtPath:dir error:NULL];
}

static void test_client_not_sftp(void)
{
    NSError *e = closed_error(@"/bin/sh", @[@"sh", @"-c", @"echo Welcome to the server; cat >/dev/null"]);
    CHECK([e.domain isEqualToString:TermSFTPErrorDomain] && e.code == TermSFTPErrorNotSFTP);
}

static void test_client_bad_version(void)
{
    NSError *e = closed_error(@"/bin/sh", @[@"sh", @"-c", @"printf '\\000\\000\\000\\005\\002\\000\\000\\000\\002'; cat >/dev/null"]);
    CHECK(e.code == TermSFTPErrorVersion);
}

static void test_client_early_exit(void)
{
    NSError *e = closed_error(@"/bin/sh", @[@"sh", @"-c", @"echo 'ssh: no route' >&2; exit 1"]);
    CHECK(e.code == TermSFTPErrorDisconnected);
    CHECK([e.userInfo[TermSFTPExitStatusKey] intValue] == 1);
    CHECK([e.userInfo[TermSFTPSSHOutputKey] containsString:@"ssh: no route"]);
    e = closed_error(@"/usr/bin/false", @[@"false"]);
    CHECK(e.code == TermSFTPErrorDisconnected && [e.userInfo[TermSFTPExitStatusKey] intValue] == 1);
}

static TermSFTPClient *silent_client(void)
{
    TermSFTPClient *c = [[TermSFTPClient alloc] initWithExecutable:@"/bin/sh" argv:@[@"sh", @"-c",
        @"printf '\\000\\000\\000\\005\\002\\000\\000\\000\\003'; cat >/dev/null"]];
    __block BOOL ready = NO;
    c.onReady = ^{ ready = YES; };
    CHECK([c startWithError:NULL]);
    CHECK(wait_until(^BOOL { return ready; }));
    return c;
}

static void test_client_killed(void)
{
    TermSFTPClient *c = silent_client();
    __block NSError *closed = nil, *listErr = nil;
    __block BOOL listed = NO;
    c.onClosed = ^(NSError *e) { closed = e; };
    [c listDirectory:@"/" completion:^(NSArray *e, NSError *error) { (void)e; listErr = error; listed = YES; }];
    pump_for(0.2);
    CHECK(!listed);
    [c testKillProcess];
    CHECK(wait_until(^BOOL { return listed && closed != nil; }));
    CHECK(listErr.code == TermSFTPErrorDisconnected);
    CHECK(closed.code == TermSFTPErrorDisconnected);
}

static void test_client_close(void)
{
    TermSFTPClient *c = silent_client();
    __block BOOL closedCalled = NO, done = NO;
    __block NSError *err = nil;
    c.onClosed = ^(NSError *e) { (void)e; closedCalled = YES; };
    [c realPath:@"." completion:^(NSString *p, NSError *e) { (void)p; err = e; done = YES; }];
    pump_for(0.2);
    CHECK(!done);
    [c close];
    CHECK(wait_until(^BOOL { return done; }));
    CHECK(err.code == TermSFTPErrorCancelled);
    pump_for(0.3);
    CHECK(!closedCalled);
    CHECK(c.state == TermSFTPClientClosed);
}

#pragma mark - Transfers

/// A server folder, a local folder, a Ready client on the server folder and its transfer queue.
static NSString *g_remote, *g_local;
static TermSFTPClient *g_client;
static TermSFTPTransfers *g_xfers;

static BOOL setup_transfers(const char *test)
{
    if (!have_server(test))
        return NO;
    g_remote = make_temp_dir();
    g_local = make_temp_dir();
    g_client = ready_client(g_remote);
    g_xfers = [TermSFTPTransfers new];
    g_xfers.client = g_client;
    return g_client != nil;
}

static void teardown_transfers(void)
{
    [g_xfers cancelAll];
    [g_client close];
    pump_for(0.05);
    [NSFileManager.defaultManager removeItemAtPath:g_remote error:NULL];
    [NSFileManager.defaultManager removeItemAtPath:g_local error:NULL];
    g_xfers = nil;
    g_client = nil;
}

static NSData *random_file(NSString *path, NSUInteger size, mode_t mode)
{
    NSMutableData *d = [NSMutableData dataWithLength:size];
    arc4random_buf(d.mutableBytes, size);
    CHECK([d writeToFile:path atomically:NO]);
    chmod(path.fileSystemRepresentation, mode);
    return d;
}

/// A sparse file: seconds to copy, nothing on disk.
static void sparse_file(NSString *path, off_t size)
{
    int fd = open(path.fileSystemRepresentation, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    CHECK(fd >= 0 && ftruncate(fd, size) == 0);
    close(fd);
}

static TermSFTPEntry *remote_entry(NSString *name)
{
    __block TermSFTPEntry *e = nil;
    __block BOOL done = NO;
    [g_client stat:[g_remote stringByAppendingPathComponent:name] completion:^(TermSFTPEntry *x, NSError *err) {
        (void)err; e = x; done = YES;
    }];
    CHECK(wait_until(^BOOL { return done; }));
    return e;
}

static BOOL has_temp_file(NSString *dir)
{
    for (NSString *n in [NSFileManager.defaultManager contentsOfDirectoryAtPath:dir error:NULL])
        if ([n hasPrefix:@".tmt-sftp-"])
            return YES;
    return NO;
}

static mode_t mode_of(NSString *path)
{
    struct stat st;
    return stat(path.fileSystemRepresentation, &st) == 0 ? (st.st_mode & 07777) : 0;
}

static BOOL wait_finished(TermSFTPTransfer *t)
{
    return wait_until(^BOOL { return t.finished; });
}

static void test_download_file(void)
{
    if (!setup_transfers(__func__))
        return;
    NSData *src = random_file([g_remote stringByAppendingPathComponent:@"big.bin"], 1 << 20, 0640);
    __block uint64_t last = 0;
    __block BOOL decreased = NO;
    g_xfers.onChange = ^(TermSFTPTransfer *t) {
        if (!t)
            return;
        if (t.bytesDone < last)
            decreased = YES;
        last = t.bytesDone;
    };
    NSString *dest = [g_local stringByAppendingPathComponent:@"big.bin"];
    TermSFTPTransfer *t = [g_xfers downloadEntry:remote_entry(@"big.bin") fromRemoteFolder:g_remote
                                     toLocalURL:[NSURL fileURLWithPath:dest]];
    CHECK(wait_finished(t));
    CHECK(t.state == TermSFTPTransferDone && t.error == nil);
    CHECK([[NSData dataWithContentsOfFile:dest] isEqualToData:src]);
    CHECK(mode_of(dest) == 0640);
    CHECK(!has_temp_file(g_local));
    CHECK(t.bytesDone == (1 << 20) && t.bytesTotal == (1 << 20));
    CHECK(!decreased);
    CHECK(g_xfers.testPeakOutstanding >= 2);
    CHECK(!g_xfers.hasActiveTransfers);
    teardown_transfers();
}

static void test_upload_file(void)
{
    if (!setup_transfers(__func__))
        return;
    NSString *local = [g_local stringByAppendingPathComponent:@"up.bin"];
    NSData *src = random_file(local, 1 << 20, 0750);
    TermSFTPTransfer *t = [g_xfers uploadItemAtURL:[NSURL fileURLWithPath:local] toRemoteFolder:g_remote];
    CHECK(wait_finished(t));
    CHECK(t.state == TermSFTPTransferDone);
    NSString *remote = [g_remote stringByAppendingPathComponent:@"up.bin"];
    CHECK([[NSData dataWithContentsOfFile:remote] isEqualToData:src]);
    mode_t mask = umask(022);
    umask(mask);
    CHECK(mode_of(remote) == (0750 & ~mask));
    CHECK(!t.partialOnServer);
    teardown_transfers();
}

static void test_zero_byte(void)
{
    if (!setup_transfers(__func__))
        return;
    [[NSData data] writeToFile:[g_remote stringByAppendingPathComponent:@"empty"] atomically:NO];
    NSString *dest = [g_local stringByAppendingPathComponent:@"empty"];
    TermSFTPTransfer *t = [g_xfers downloadEntry:remote_entry(@"empty") fromRemoteFolder:g_remote
                                     toLocalURL:[NSURL fileURLWithPath:dest]];
    CHECK(wait_finished(t) && t.state == TermSFTPTransferDone);
    CHECK([NSFileManager.defaultManager fileExistsAtPath:dest] && [NSData dataWithContentsOfFile:dest].length == 0);

    NSString *local = [g_local stringByAppendingPathComponent:@"empty-up"];
    [[NSData data] writeToFile:local atomically:NO];
    t = [g_xfers uploadItemAtURL:[NSURL fileURLWithPath:local] toRemoteFolder:g_remote];
    CHECK(wait_finished(t) && t.state == TermSFTPTransferDone);
    NSString *remote = [g_remote stringByAppendingPathComponent:@"empty-up"];
    CHECK([NSFileManager.defaultManager fileExistsAtPath:remote] && [NSData dataWithContentsOfFile:remote].length == 0);
    teardown_transfers();
}

/// The file grew after the folder was listed: the download still gets all of it.
static void test_stale_listed_size(void)
{
    if (!setup_transfers(__func__))
        return;
    NSString *remote = [g_remote stringByAppendingPathComponent:@"grows.log"];
    NSMutableData *src = [random_file(remote, 40000, 0644) mutableCopy];
    __block NSArray<TermSFTPEntry *> *listed = nil;
    [g_client listDirectory:g_remote completion:^(NSArray<TermSFTPEntry *> *e, NSError *err) {
        (void)err;
        listed = e ?: @[];
    }];
    CHECK(wait_until(^BOOL { return listed != nil; }));
    TermSFTPEntry *stale = find_entry(listed, @"grows.log");
    CHECK(stale != nil && stale.size.unsignedLongLongValue == 40000);

    NSMutableData *more = [NSMutableData dataWithLength:50000];
    arc4random_buf(more.mutableBytes, more.length);
    NSFileHandle *fh = [NSFileHandle fileHandleForWritingAtPath:remote];
    [fh seekToEndOfFile];
    [fh writeData:more];
    [fh closeFile];
    [src appendData:more];

    NSString *dest = [g_local stringByAppendingPathComponent:@"grows.log"];
    TermSFTPTransfer *t = [g_xfers downloadEntry:stale fromRemoteFolder:g_remote
                                     toLocalURL:[NSURL fileURLWithPath:dest]];
    CHECK(wait_finished(t) && t.state == TermSFTPTransferDone);
    NSData *got = [NSData dataWithContentsOfFile:dest];
    CHECK(got.length == src.length);
    CHECK([got isEqualToData:src]);
    CHECK(t.bytesDone == src.length && t.bytesTotal == src.length);
    teardown_transfers();
}

static void test_replace_local(void)
{
    if (!setup_transfers(__func__))
        return;
    NSData *src = random_file([g_remote stringByAppendingPathComponent:@"f"], 5000, 0644);
    NSString *dest = [g_local stringByAppendingPathComponent:@"f"];
    [@"old contents" writeToFile:dest atomically:NO encoding:NSUTF8StringEncoding error:NULL];
    TermSFTPTransfer *t = [g_xfers downloadEntry:remote_entry(@"f") fromRemoteFolder:g_remote
                                     toLocalURL:[NSURL fileURLWithPath:dest]];
    CHECK(wait_finished(t) && t.state == TermSFTPTransferDone);
    CHECK([[NSData dataWithContentsOfFile:dest] isEqualToData:src]);
    teardown_transfers();
}

/// Starts a download of a 1 GiB sparse server file and calls onRunning at its first Running report.
static TermSFTPTransfer *big_download(NSString *name, void (^onRunning)(TermSFTPTransfer *t))
{
    sparse_file([g_remote stringByAppendingPathComponent:name], 1LL << 30);
    __block BOOL fired = NO;
    g_xfers.onChange = ^(TermSFTPTransfer *t) {
        if (t && !fired && t.state == TermSFTPTransferRunning) {
            fired = YES;
            onRunning(t);
        }
    };
    return [g_xfers downloadEntry:remote_entry(name) fromRemoteFolder:g_remote
                       toLocalURL:[NSURL fileURLWithPath:[g_local stringByAppendingPathComponent:name]]];
}

static void test_browse_during_transfer(void)
{
    if (!setup_transfers(__func__))
        return;
    __block BOOL listed = NO;
    __block TermSFTPTransferState stateWhenListed = TermSFTPTransferWaiting;
    __block NSArray *entries = nil;
    TermSFTPTransfer *t = big_download(@"huge.bin", ^(TermSFTPTransfer *running) {
        [g_client listDirectory:g_remote completion:^(NSArray *e, NSError *err) {
            (void)err;
            entries = e;
            stateWhenListed = running.state;
            listed = YES;
        }];
    });
    CHECK(wait_until(^BOOL { return listed; }));
    CHECK(entries.count == 1);
    CHECK(stateWhenListed == TermSFTPTransferRunning);
    [g_xfers cancel:t];
    CHECK(wait_finished(t) && t.state == TermSFTPTransferCancelled);
    teardown_transfers();
}

static void test_cancel_download(void)
{
    if (!setup_transfers(__func__))
        return;
    TermSFTPTransfer *t = big_download(@"huge.bin", ^(TermSFTPTransfer *running) { [g_xfers cancel:running]; });
    CHECK(wait_finished(t));
    CHECK(t.state == TermSFTPTransferCancelled && t.error == nil);
    CHECK(!has_temp_file(g_local));
    CHECK(![NSFileManager.defaultManager fileExistsAtPath:[g_local stringByAppendingPathComponent:@"huge.bin"]]);
    teardown_transfers();
}

/// cancelAll (the tab closes) finishes the running transfer before it returns; the next transfer
/// waits for the cancelled one's replies to drain and then runs on the same connection.
static void test_cancel_all_running(void)
{
    if (!setup_transfers(__func__))
        return;
    __block BOOL running = NO;
    TermSFTPTransfer *t = big_download(@"huge.bin", ^(TermSFTPTransfer *r) { (void)r; running = YES; });
    __block int finished = 0;
    t.onFinish = ^(TermSFTPTransfer *done) { (void)done; finished++; };
    CHECK(wait_until(^BOOL { return running; }));
    pump_for(0.05);   // requests in flight
    [g_xfers cancelAll];
    CHECK(finished == 1);
    CHECK(t.finished && t.state == TermSFTPTransferCancelled);
    CHECK(!has_temp_file(g_local));

    NSData *src = random_file([g_remote stringByAppendingPathComponent:@"after.bin"], 70000, 0644);
    NSString *dest = [g_local stringByAppendingPathComponent:@"after.bin"];
    TermSFTPTransfer *next = [g_xfers downloadEntry:remote_entry(@"after.bin") fromRemoteFolder:g_remote
                                        toLocalURL:[NSURL fileURLWithPath:dest]];
    CHECK(wait_finished(next) && next.state == TermSFTPTransferDone);
    CHECK([[NSData dataWithContentsOfFile:dest] isEqualToData:src]);
    CHECK(finished == 1 && t.state == TermSFTPTransferCancelled);
    CHECK(g_client.state == TermSFTPClientReady);
    teardown_transfers();
}

static void test_cancel_upload_partial(void)
{
    if (!setup_transfers(__func__))
        return;
    NSString *local = [g_local stringByAppendingPathComponent:@"huge-up.bin"];
    sparse_file(local, 1LL << 30);
    __block BOOL fired = NO;
    g_xfers.onChange = ^(TermSFTPTransfer *t) {
        if (t && !fired && t.state == TermSFTPTransferRunning) {
            fired = YES;
            [g_xfers cancel:t];
        }
    };
    TermSFTPTransfer *t = [g_xfers uploadItemAtURL:[NSURL fileURLWithPath:local] toRemoteFolder:g_remote];
    CHECK(wait_finished(t));
    CHECK(t.state == TermSFTPTransferCancelled);
    CHECK(t.partialOnServer);
    teardown_transfers();
}

static void test_missing_remote(void)
{
    if (!setup_transfers(__func__))
        return;
    TermSFTPEntry *e = [[TermSFTPEntry alloc] initWithName:@"nope" kind:TermSFTPEntryFile size:@10 modified:nil
                                               permissions:0100644 hidden:NO supported:YES];
    TermSFTPTransfer *t = [g_xfers downloadEntry:e fromRemoteFolder:g_remote
                                     toLocalURL:[NSURL fileURLWithPath:[g_local stringByAppendingPathComponent:@"nope"]]];
    CHECK(wait_finished(t));
    CHECK(t.state == TermSFTPTransferFailed && t.error.code == TermSFTPErrorStatus);
    CHECK([t.error.userInfo[TermSFTPStatusCodeKey] intValue] == 2);
    CHECK(!has_temp_file(g_local));
    teardown_transfers();
}

static void test_permission_denied(void)
{
    if (!setup_transfers(__func__))
        return;
    NSString *ro = [g_remote stringByAppendingPathComponent:@"ro"];
    mkdir(ro.fileSystemRepresentation, 0555);
    chmod(ro.fileSystemRepresentation, 0555);
    NSString *local = [g_local stringByAppendingPathComponent:@"x.txt"];
    random_file(local, 100, 0644);
    TermSFTPTransfer *t = [g_xfers uploadItemAtURL:[NSURL fileURLWithPath:local] toRemoteFolder:ro];
    CHECK(wait_finished(t));
    CHECK(t.state == TermSFTPTransferFailed && t.error.code == TermSFTPErrorStatus);
    CHECK([t.error.userInfo[TermSFTPStatusCodeKey] intValue] == 3);
    CHECK(!t.partialOnServer);
    chmod(ro.fileSystemRepresentation, 0755);
    teardown_transfers();
}

static void test_disconnect(void)
{
    if (!setup_transfers(__func__))
        return;
    NSString *local = [g_local stringByAppendingPathComponent:@"second.txt"];
    random_file(local, 100, 0644);
    __block TermSFTPTransfer *second = nil;
    TermSFTPTransfer *t = big_download(@"huge.bin", ^(TermSFTPTransfer *running) {
        (void)running;
        [g_client testKillProcess];
    });
    second = [g_xfers uploadItemAtURL:[NSURL fileURLWithPath:local] toRemoteFolder:g_remote];
    CHECK(wait_finished(t) && wait_finished(second));
    CHECK(t.state == TermSFTPTransferFailed && t.error.code == TermSFTPErrorDisconnected);
    CHECK(second.state == TermSFTPTransferFailed && second.error.code == TermSFTPErrorDisconnected);
    CHECK(!has_temp_file(g_local));
    teardown_transfers();
}

static void test_fifo(void)
{
    if (!setup_transfers(__func__))
        return;
    NSString *a = [g_local stringByAppendingPathComponent:@"a.bin"], *b = [g_local stringByAppendingPathComponent:@"b.bin"];
    random_file(a, 1 << 20, 0644);
    random_file(b, 1 << 20, 0644);
    __block TermSFTPTransfer *first = nil;
    __block BOOL secondStartedEarly = NO, secondStarted = NO;
    g_xfers.onChange = ^(TermSFTPTransfer *t) {
        if (![t.name isEqualToString:@"b.bin"])
            return;
        if (t.state == TermSFTPTransferPreparing || t.state == TermSFTPTransferRunning) {
            secondStarted = YES;
            if (first.state != TermSFTPTransferDone)
                secondStartedEarly = YES;
        }
    };
    first = [g_xfers uploadItemAtURL:[NSURL fileURLWithPath:a] toRemoteFolder:g_remote];
    TermSFTPTransfer *second = [g_xfers uploadItemAtURL:[NSURL fileURLWithPath:b] toRemoteFolder:g_remote];
    CHECK(second.state == TermSFTPTransferWaiting);
    CHECK(wait_finished(first) && wait_finished(second));
    CHECK(first.state == TermSFTPTransferDone && second.state == TermSFTPTransferDone);
    CHECK(secondStarted && !secondStartedEarly);
    teardown_transfers();
}

#pragma mark - Folder transfers

/// root/b/c.txt, root/d.txt, root/empty/ and root/link -> d.txt.
static void make_tree(NSString *root)
{
    NSFileManager *fm = NSFileManager.defaultManager;
    [fm createDirectoryAtPath:[root stringByAppendingPathComponent:@"b"] withIntermediateDirectories:YES attributes:nil error:NULL];
    [fm createDirectoryAtPath:[root stringByAppendingPathComponent:@"empty"] withIntermediateDirectories:YES attributes:nil error:NULL];
    random_file([root stringByAppendingPathComponent:@"b/c.txt"], 70000, 0644);
    random_file([root stringByAppendingPathComponent:@"d.txt"], 1234, 0600);
    [fm createSymbolicLinkAtPath:[root stringByAppendingPathComponent:@"link"] withDestinationPath:@"d.txt" error:NULL];
}

/// Relative path -> contents (NSNull for folders), links left out.
static NSDictionary *tree_of(NSString *root)
{
    NSMutableDictionary *out = [NSMutableDictionary dictionary];
    NSDirectoryEnumerator *en = [NSFileManager.defaultManager enumeratorAtPath:root];
    for (NSString *rel in en) {
        NSString *type = en.fileAttributes[NSFileType];
        if ([type isEqualToString:NSFileTypeSymbolicLink])
            continue;
        if ([type isEqualToString:NSFileTypeDirectory])
            out[rel] = NSNull.null;
        else
            out[rel] = [NSData dataWithContentsOfFile:[root stringByAppendingPathComponent:rel]];
    }
    return out;
}

static void test_upload_folder(void)
{
    if (!setup_transfers(__func__))
        return;
    NSString *src = [g_local stringByAppendingPathComponent:@"a"];
    make_tree(src);
    TermSFTPTransfer *t = [g_xfers uploadItemAtURL:[NSURL fileURLWithPath:src] toRemoteFolder:g_remote];
    CHECK(t.folder);
    CHECK(wait_finished(t));
    CHECK(t.state == TermSFTPTransferDone && t.error == nil);
    CHECK(t.skipped == 1 && t.filesTotal == 2 && t.filesDone == 2);
    NSString *dst = [g_remote stringByAppendingPathComponent:@"a"];
    CHECK([tree_of(dst) isEqualToDictionary:tree_of(src)]);
    CHECK(![NSFileManager.defaultManager fileExistsAtPath:[dst stringByAppendingPathComponent:@"link"]]);
    teardown_transfers();
}

/// A read-only local folder still uploads: its server copy keeps owner rwx.
static void test_upload_read_only_folder(void)
{
    if (!setup_transfers(__func__))
        return;
    NSString *src = [g_local stringByAppendingPathComponent:@"ro"];
    CHECK(mkdir(src.fileSystemRepresentation, 0755) == 0);
    NSData *data = random_file([src stringByAppendingPathComponent:@"f"], 1000, 0644);
    CHECK(chmod(src.fileSystemRepresentation, 0555) == 0);
    TermSFTPTransfer *t = [g_xfers uploadItemAtURL:[NSURL fileURLWithPath:src] toRemoteFolder:g_remote];
    CHECK(wait_finished(t) && t.state == TermSFTPTransferDone);
    NSString *dst = [g_remote stringByAppendingPathComponent:@"ro"];
    CHECK([[NSData dataWithContentsOfFile:[dst stringByAppendingPathComponent:@"f"]] isEqualToData:data]);
    CHECK((mode_of(dst) & 0700) == 0700);
    chmod(src.fileSystemRepresentation, 0755);
    teardown_transfers();
}

static void test_download_folder(void)
{
    if (!setup_transfers(__func__))
        return;
    NSString *src = [g_remote stringByAppendingPathComponent:@"a"];
    make_tree(src);
    TermSFTPTransfer *t = [g_xfers downloadEntry:remote_entry(@"a") fromRemoteFolder:g_remote
                                     toLocalURL:[NSURL fileURLWithPath:[g_local stringByAppendingPathComponent:@"a"]]];
    CHECK(wait_finished(t));
    CHECK(t.state == TermSFTPTransferDone && t.error == nil);
    CHECK(t.skipped == 1 && t.filesTotal == 2);
    NSString *dst = [g_local stringByAppendingPathComponent:@"a"];
    CHECK([tree_of(dst) isEqualToDictionary:tree_of(src)]);
    CHECK(mode_of([dst stringByAppendingPathComponent:@"d.txt"]) == 0600);
    CHECK(!has_temp_file(dst) && !has_temp_file([dst stringByAppendingPathComponent:@"b"]));
    teardown_transfers();
}

static void test_merge_folder(void)
{
    if (!setup_transfers(__func__))
        return;
    NSString *src = [g_local stringByAppendingPathComponent:@"a"];
    make_tree(src);
    NSString *dst = [g_remote stringByAppendingPathComponent:@"a"];
    [NSFileManager.defaultManager createDirectoryAtPath:dst withIntermediateDirectories:YES attributes:nil error:NULL];
    NSData *extra = random_file([dst stringByAppendingPathComponent:@"extra.txt"], 10, 0644);
    random_file([dst stringByAppendingPathComponent:@"d.txt"], 99, 0644);
    TermSFTPTransfer *t = [g_xfers uploadItemAtURL:[NSURL fileURLWithPath:src] toRemoteFolder:g_remote];
    CHECK(wait_finished(t) && t.state == TermSFTPTransferDone);
    CHECK([[NSData dataWithContentsOfFile:[dst stringByAppendingPathComponent:@"extra.txt"]] isEqualToData:extra]);
    CHECK([[NSData dataWithContentsOfFile:[dst stringByAppendingPathComponent:@"d.txt"]]
           isEqualToData:[NSData dataWithContentsOfFile:[src stringByAppendingPathComponent:@"d.txt"]]]);
    teardown_transfers();
}

static void test_folder_type_clash(void)
{
    if (!setup_transfers(__func__))
        return;
    NSFileManager *fm = NSFileManager.defaultManager;
    // A server file named like the uploaded folder.
    NSString *src = [g_local stringByAppendingPathComponent:@"a"];
    make_tree(src);
    random_file([g_remote stringByAppendingPathComponent:@"a"], 5, 0644);
    TermSFTPTransfer *t = [g_xfers uploadItemAtURL:[NSURL fileURLWithPath:src] toRemoteFolder:g_remote];
    CHECK(wait_finished(t));
    CHECK(t.state == TermSFTPTransferFailed && t.error.code == TermSFTPErrorExists);

    // A local link named like the downloaded folder.
    NSString *rsrc = [g_remote stringByAppendingPathComponent:@"r"];
    make_tree(rsrc);
    NSString *elsewhere = make_temp_dir();
    [fm createSymbolicLinkAtPath:[g_local stringByAppendingPathComponent:@"r"] withDestinationPath:elsewhere error:NULL];
    t = [g_xfers downloadEntry:remote_entry(@"r") fromRemoteFolder:g_remote
                    toLocalURL:[NSURL fileURLWithPath:[g_local stringByAppendingPathComponent:@"r"]]];
    CHECK(wait_finished(t));
    CHECK(t.state == TermSFTPTransferFailed && t.error.code == TermSFTPErrorExists);

    // The same one level down: a/b is a local link while the server has a folder b.
    NSString *m = [g_local stringByAppendingPathComponent:@"m"];
    [fm createDirectoryAtPath:m withIntermediateDirectories:YES attributes:nil error:NULL];
    [fm createSymbolicLinkAtPath:[m stringByAppendingPathComponent:@"b"] withDestinationPath:elsewhere error:NULL];
    make_tree([g_remote stringByAppendingPathComponent:@"m"]);
    t = [g_xfers downloadEntry:remote_entry(@"m") fromRemoteFolder:g_remote
                    toLocalURL:[NSURL fileURLWithPath:m]];
    CHECK(wait_finished(t));
    CHECK(t.state == TermSFTPTransferFailed && t.error.code == TermSFTPErrorExists);
    CHECK([fm contentsOfDirectoryAtPath:elsewhere error:NULL].count == 0);   // nothing written through a link
    [fm removeItemAtPath:elsewhere error:NULL];
    teardown_transfers();
}

int main(void)
{
    @autoreleasepool {
        test_entries_from_name();
        test_sorted_entries();
        test_paths();
        test_conflicts();
        test_local_listing();
        test_download_mode();
        test_errors();
        test_client_browse();
        test_client_not_sftp();
        test_client_bad_version();
        test_client_early_exit();
        test_client_killed();
        test_client_close();
        test_download_file();
        test_upload_file();
        test_zero_byte();
        test_stale_listed_size();
        test_replace_local();
        test_browse_during_transfer();
        test_cancel_download();
        test_cancel_all_running();
        test_cancel_upload_partial();
        test_missing_remote();
        test_permission_denied();
        test_disconnect();
        test_fifo();
        test_upload_folder();
        test_upload_read_only_folder();
        test_download_folder();
        test_merge_folder();
        test_folder_type_clash();
    }
    return TEST_RESULT();
}
