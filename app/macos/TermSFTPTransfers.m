// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import "TermSFTPTransfers.h"

#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "sftp_path.h"
#include "sftp_xfer.h"

static const int64_t kProgressNs = 100 * NSEC_PER_MSEC;   // byte counts reach main <= 10 times a second

#pragma mark - Transfer (main)

@interface TermSFTPTransfer ()
@property (readwrite) BOOL upload;
@property (readwrite, copy) NSString *name;
@property (readwrite) BOOL folder;
@property (readwrite, copy) NSString *destinationFolder;
@property (readwrite) TermSFTPTransferState state;
@property (readwrite) uint64_t bytesDone, bytesTotal;
@property (readwrite) NSInteger filesDone, filesTotal, skipped;
@property (readwrite, nullable) NSError *error;
@property (readwrite) BOOL partialOnServer;
// Request data, read by the queue when the transfer starts (never changed after creation).
@property (copy) NSString *remoteFolder;
@property (copy, nullable) NSURL *localURL;
@property (nullable) TermSFTPEntry *entry;
@end

@implementation TermSFTPTransfer

- (BOOL)isFinished
{
    return _state == TermSFTPTransferDone || _state == TermSFTPTransferFailed || _state == TermSFTPTransferCancelled;
}

@end

#pragma mark - Queue-side job

/// One file of a job: where it comes from and goes to.
@interface TermSFTPFileItem : NSObject {
@public
    NSString *remotePath;
    NSString *localPath;
    uint64_t size;
    BOOL sizeKnown;
    uint32_t mode;
    BOOL modeKnown;
}
@end
@implementation TermSFTPFileItem
@end

static NSString *file_key(const struct stat *st)
{
    return [NSString stringWithFormat:@"%lld:%llu", (long long)st->st_dev, (unsigned long long)st->st_ino];
}

/// The running transfer as the I/O queue sees it. Queue only.
@interface TermSFTPJob : NSObject {
@public
    TermSFTPTransfer *transfer;   // identity only: never read or written on the queue
    TermSFTPClient *client;       // the connection the job runs on
    BOOL upload, folder;
    NSString *remoteFolder, *name;
    NSURL *localURL;
    TermSFTPEntry *entry;
    TermSFTPTransferState state;
    NSMutableArray<TermSFTPFileItem *> *files;
    NSUInteger fileIndex;
    uint64_t bytesDone, bytesTotal, fileBase;
    NSInteger filesDone, filesTotal, skipped;
    BOOL cancelled, ended, partial, publishPending;
    NSError *error;
    int peak;
    // Current file.
    BOOL xferActive;
    SftpXfer xfer;
    NSData *handle;
    int fd;
    NSString *tempPath;
    TermSFTPFileItem *item;
    // Folder upload: remote folders to create, parents first.
    NSMutableArray<NSString *> *mkdirs;
    NSMutableArray<NSNumber *> *mkdirModes;
    // Download: device:inode of each file this job has put in place.
    NSMutableSet<NSString *> *written;
}
@end
@implementation TermSFTPJob
@end

@implementation TermSFTPTransfers {
    NSMutableArray<TermSFTPTransfer *> *_list;
    TermSFTPTransfer *_running;                 // main: the transfer handed to the queue
    TermSFTPTransfer *_draining;                // main: finished by cancelAll, its job not ended yet
    // Queue only.
    TermSFTPJob *_qJob;
    unsigned char *_chunk;                      // one upload chunk, reused
}

- (instancetype)init
{
    if ((self = [super init])) {
        _list = [NSMutableArray array];
        _chunk = malloc(SFTP_XFER_CHUNK);
    }
    return self;
}

- (void)dealloc
{
    free(_chunk);
}

- (NSArray<TermSFTPTransfer *> *)transfers
{
    return [_list copy];
}

- (BOOL)hasActiveTransfers
{
    for (TermSFTPTransfer *t in _list)
        if (!t.finished)
            return YES;
    return NO;
}

- (void)setClient:(TermSFTPClient *)client
{
    _client = client;
    if (client) {
        __weak TermSFTPTransfers *weakSelf = self;
        dispatch_async(client.queue, ^{ client.q_pump = weakSelf; });
    }
    [self m_startNext];
}

#pragma mark - Main-queue API

- (TermSFTPTransfer *)addTransfer:(TermSFTPTransfer *)t
{
    t.state = TermSFTPTransferWaiting;
    [_list addObject:t];
    if (self.onChange)
        self.onChange(nil);
    [self m_startNext];
    return t;
}

- (TermSFTPTransfer *)uploadItemAtURL:(NSURL *)item toRemoteFolder:(NSString *)folder
{
    TermSFTPTransfer *t = [TermSFTPTransfer new];
    t.upload = YES;
    t.name = item.lastPathComponent;
    NSNumber *dir = nil;
    [item.URLByResolvingSymlinksInPath getResourceValue:&dir forKey:NSURLIsDirectoryKey error:NULL];
    t.folder = dir.boolValue;
    t.destinationFolder = folder;
    t.remoteFolder = folder;
    t.localURL = item;
    return [self addTransfer:t];
}

- (TermSFTPTransfer *)downloadEntry:(TermSFTPEntry *)entry fromRemoteFolder:(NSString *)folder
                        toLocalURL:(NSURL *)destination
{
    TermSFTPTransfer *t = [TermSFTPTransfer new];
    t.upload = NO;
    t.name = entry.name;
    t.folder = entry.kind == TermSFTPEntryFolder;
    t.destinationFolder = destination.URLByDeletingLastPathComponent.path;
    t.remoteFolder = folder;
    t.localURL = destination;
    t.entry = entry;
    return [self addTransfer:t];
}

- (void)m_finishWaiting:(TermSFTPTransfer *)t state:(TermSFTPTransferState)state error:(NSError *)error
{
    t.state = state;
    t.error = error;
    if (self.onChange)
        self.onChange(t);
    if (t.onFinish)
        t.onFinish(t);
    t.onFinish = nil;
}

- (void)cancel:(TermSFTPTransfer *)transfer
{
    if (transfer.finished)
        return;
    if (transfer != _running) {
        [self m_finishWaiting:transfer state:TermSFTPTransferCancelled error:nil];
        return;
    }
    TermSFTPClient *client = _client;
    if (!client)
        return;
    __weak TermSFTPTransfers *weakSelf = self;
    dispatch_async(client.queue, ^{ [weakSelf q_cancelTransfer:transfer sync:NO]; });
}

- (void)cancelAll
{
    for (TermSFTPTransfer *t in [_list copy])
        if (!t.finished && t != _running)
            [self m_finishWaiting:t state:TermSFTPTransferCancelled error:nil];
    TermSFTPTransfer *running = _running;
    TermSFTPClient *client = _client;
    if (running && client) {
        // The queue never waits on main, so this cannot deadlock; temp files go before it returns.
        dispatch_sync(client.queue, ^{ [self q_cancelTransfer:running sync:YES]; });
    }
    // Finished now, not when the queue's report comes: the owner may be gone by then, and a pending
    // Finder file promise must complete. Its in-flight replies still drain on the queue, so nothing
    // new starts before the job's final report (m_apply).
    if (running && !running.finished) {
        _running = nil;
        _draining = client ? running : nil;
        [self m_finishWaiting:running state:TermSFTPTransferCancelled error:nil];
    }
}

- (void)clearFinished
{
    NSIndexSet *done = [_list indexesOfObjectsPassingTest:^BOOL(TermSFTPTransfer *t, NSUInteger i, BOOL *stop) {
        (void)i; (void)stop;
        return t.finished;
    }];
    if (done.count == 0)
        return;
    [_list removeObjectsAtIndexes:done];
    if (self.onChange)
        self.onChange(nil);
}

- (void)m_startNext
{
    if (_running || _draining || !_client || _client.state != TermSFTPClientReady)
        return;
    TermSFTPTransfer *next = nil;
    for (TermSFTPTransfer *t in _list)
        if (t.state == TermSFTPTransferWaiting) {
            next = t;
            break;
        }
    if (!next)
        return;
    _running = next;
    next.state = TermSFTPTransferPreparing;
    if (self.onChange)
        self.onChange(next);
    TermSFTPJob *job = [TermSFTPJob new];
    job->transfer = next;
    job->upload = next.upload;
    job->folder = next.folder;
    job->name = next.name;
    job->remoteFolder = next.remoteFolder;
    job->localURL = next.localURL;
    job->entry = next.entry;
    job->state = TermSFTPTransferPreparing;
    job->fd = -1;
    __weak TermSFTPTransfers *weakSelf = self;
    TermSFTPClient *client = _client;
    dispatch_async(client.queue, ^{ [weakSelf q_start:job client:client]; });
}

/// Applies a queue snapshot. Final states end the transfer and start the next one.
- (void)m_apply:(TermSFTPTransfer *)t state:(TermSFTPTransferState)state done:(uint64_t)done total:(uint64_t)total
          files:(NSInteger)files of:(NSInteger)filesTotal skipped:(NSInteger)skipped folder:(BOOL)folder
          partial:(BOOL)partial error:(NSError *)error peak:(int)peak
{
    if (t.finished) {   // already finished on main (cancelAll): only the job's end matters
        if (t == _draining && (state == TermSFTPTransferDone || state == TermSFTPTransferFailed
                               || state == TermSFTPTransferCancelled)) {
            _draining = nil;
            [self m_startNext];
        }
        return;
    }
#ifdef TERM_SSH_TESTING
    if (peak > _testPeakOutstanding)
        _testPeakOutstanding = peak;
#else
    (void)peak;
#endif
    t.state = state;
    t.bytesDone = done;
    t.bytesTotal = total;
    t.filesDone = files;
    t.filesTotal = filesTotal;
    t.skipped = skipped;
    t.folder = folder;
    t.partialOnServer = partial;
    t.error = error;
    if (self.onChange)
        self.onChange(t);
    if (t.finished) {
        if (t == _running)
            _running = nil;
        if (t.onFinish)
            t.onFinish(t);
        t.onFinish = nil;
        [self m_startNext];
    }
}

- (void)m_connectionClosed:(NSError *)error
{
    BOOL cancelled = error.code == TermSFTPErrorCancelled && [error.domain isEqualToString:TermSFTPErrorDomain];
    for (TermSFTPTransfer *t in [_list copy])
        if (!t.finished && t != _running)
            [self m_finishWaiting:t state:cancelled ? TermSFTPTransferCancelled : TermSFTPTransferFailed
                            error:cancelled ? nil : error];
}

#pragma mark - Progress (queue)

- (void)q_publish:(TermSFTPJob *)job
{
    TermSFTPTransfer *t = job->transfer;
    TermSFTPTransferState state = job->state;
    uint64_t done = job->bytesDone, total = job->bytesTotal;
    NSInteger files = job->filesDone, filesTotal = job->filesTotal, skipped = job->skipped;
    BOOL folder = job->folder, partial = job->partial;
    NSError *error = job->error;
    int peak = job->peak;
    __weak TermSFTPTransfers *weakSelf = self;
    dispatch_async(dispatch_get_main_queue(), ^{
        [weakSelf m_apply:t state:state done:done total:total files:files of:filesTotal skipped:skipped
                   folder:folder partial:partial error:error peak:peak];
    });
}

- (void)q_setState:(TermSFTPJob *)job state:(TermSFTPTransferState)state
{
    job->state = state;
    [self q_publish:job];
}

/// Byte counts: one delayed publish at a time.
- (void)q_progress:(TermSFTPJob *)job
{
    if (job->publishPending || job->ended)
        return;
    job->publishPending = YES;
    __weak TermSFTPTransfers *weakSelf = self;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, kProgressNs), job->client.queue, ^{
        job->publishPending = NO;
        if (!job->ended)
            [weakSelf q_publish:job];
    });
}

#pragma mark - Job lifecycle (queue)

- (void)q_start:(TermSFTPJob *)job client:(TermSFTPClient *)client
{
    _qJob = job;
    job->client = client;
    if (client.q_closeError) {   // closed before the job reached the queue
        [self q_end:job error:client.q_closeError];
        return;
    }
    if (job->upload)
        [self q_uploadStart:job];
    else
        [self q_downloadStart:job];
}

/// Closes the local file and removes the temp file; CLOSEs the remote handle when still connected.
- (void)q_cleanupFile:(TermSFTPJob *)job
{
    if (job->fd >= 0)
        close(job->fd);
    job->fd = -1;
    if (job->tempPath)
        unlink(job->tempPath.fileSystemRepresentation);
    job->tempPath = nil;
    if (job->handle) {
        NSData *h = job->handle;
        job->handle = nil;
        [job->client q_sendControl:^BOOL(SftpBuf *buf, uint32_t reqID) {
            return sftp_enc_handle(buf, SFTP_FXP_CLOSE, reqID, h.bytes, h.length);
        } reply:^(const SftpReply *r) { (void)r; }];
    }
}

/// Ends the job: Done without error, Cancelled when cancelled, else Failed with error.
- (void)q_end:(TermSFTPJob *)job error:(NSError *)error
{
    if (job->ended)
        return;
    [self q_cleanupFile:job];
    job->xferActive = NO;
    job->ended = YES;
    if (job->cancelled || (error && [error.domain isEqualToString:TermSFTPErrorDomain]
                           && error.code == TermSFTPErrorCancelled)) {
        job->state = TermSFTPTransferCancelled;
        job->error = nil;
    } else if (error) {
        job->state = TermSFTPTransferFailed;
        job->error = error;
    } else {
        job->state = TermSFTPTransferDone;
    }
    if (_qJob == job)
        _qJob = nil;
    [self q_publish:job];
}

/// YES (and the job ended) when the job was cancelled or already ended: callers stop there.
- (BOOL)q_stopped:(TermSFTPJob *)job
{
    if (job->ended)
        return YES;
    if (job->cancelled) {
        [self q_end:job error:nil];
        return YES;
    }
    return NO;
}

- (void)q_cancelTransfer:(TermSFTPTransfer *)transfer sync:(BOOL)sync
{
    TermSFTPJob *job = _qJob;
    if (!job || job->transfer != transfer || job->ended)
        return;
    job->cancelled = YES;
    if (sync) {
        // Local files go now; in-flight replies drain into nothing.
        if (job->fd >= 0)
            close(job->fd);
        job->fd = -1;
        if (job->tempPath)
            unlink(job->tempPath.fileSystemRepresentation);
        job->tempPath = nil;
    }
    if (job->xferActive) {
        sftp_xfer_cancel(&job->xfer);
        if (sftp_xfer_finished(&job->xfer))
            [self q_end:job error:nil];
        return;
    }
    // Waiting on a control reply: that reply ends the job. Nothing outstanding: end it now.
}

- (NSError *)q_replyError:(const SftpReply *)r job:(TermSFTPJob *)job
{
    if (!r)
        return job->client.q_closeError ?: TermSFTPMakeError(TermSFTPErrorDisconnected);
    if (r->type == SFTP_FXP_STATUS && r->status != SFTP_FX_OK)
        return TermSFTPStatusError(r->status);
    return TermSFTPMakeError(TermSFTPErrorProtocol);
}

- (BOOL)q_send:(TermSFTPJob *)job encode:(BOOL (^)(SftpBuf *, uint32_t))encode
         reply:(void (^)(const SftpReply *))reply
{
    TermSFTPClient *client = job->client;
    if (client && [client q_sendControl:encode reply:reply])
        return YES;
    NSError *err = client.q_closeError ?: TermSFTPMakeError(client ? TermSFTPErrorName : TermSFTPErrorDisconnected);
    [self q_end:job error:err];
    return NO;
}

/// Next file of the job, or Done.
- (void)q_nextFile:(TermSFTPJob *)job
{
    if ([self q_stopped:job])
        return;
    if (job->fileIndex >= job->files.count) {
        [self q_end:job error:nil];
        return;
    }
    TermSFTPFileItem *item = job->files[job->fileIndex++];
    job->item = item;
    job->fileBase = job->bytesDone;
    if (job->upload)
        [self q_uploadFile:job item:item];
    else
        [self q_downloadFile:job item:item];
}

/// The current file moved all its bytes (or stopped): finish it and go on.
- (void)q_xferFinished:(TermSFTPJob *)job
{
    job->xferActive = NO;
    job->bytesDone = job->fileBase + job->xfer.done;
    if (job->cancelled || job->error) {
        [self q_end:job error:job->error];
        return;
    }
    if (!sftp_xfer_ok(&job->xfer)) {
        int e = job->xfer.error;
        [self q_end:job error:e == SFTP_XFER_EPROTO ? TermSFTPMakeError(TermSFTPErrorProtocol)
                                                    : TermSFTPStatusError((uint32_t)e)];
        return;
    }
    if (job->upload)
        [self q_uploadFileSent:job];
    else
        [self q_downloadFileReceived:job];
}

#pragma mark - Download (queue)

- (void)q_downloadStart:(TermSFTPJob *)job
{
    NSString *remote = TermSFTPJoinListedPath(job->remoteFolder, job->name);
    if (!remote || !job->entry.supported) {
        [self q_end:job error:TermSFTPMakeError(TermSFTPErrorName)];
        return;
    }
    TermSFTPEntry *e = job->entry;
    if (e.kind == TermSFTPEntryFolder) {
        [self q_downloadFolder:job remote:remote];
        return;
    }
    if (e.kind == TermSFTPEntryFile) {
        [self q_downloadTopFile:job remote:remote entry:e];
        return;
    }
    // A link (or a server without types): follow it once.
    __weak TermSFTPTransfers *weakSelf = self;
    [job->client q_stat:remote completion:^(TermSFTPEntry *st, NSError *error) {
        TermSFTPTransfers *s = weakSelf;
        if (!s || [s q_stopped:job])
            return;
        if (!st) {
            [s q_end:job error:error];
            return;
        }
        if (st.kind == TermSFTPEntryFolder) {
            job->folder = YES;
            [s q_downloadFolder:job remote:remote];
        } else if (st.kind == TermSFTPEntryFile) {
            [s q_downloadTopFile:job remote:remote entry:st];
        } else {
            job->skipped = 1;
            [s q_end:job error:nil];
        }
    }];
}

- (void)q_downloadTopFile:(TermSFTPJob *)job remote:(NSString *)remote entry:(TermSFTPEntry *)e
{
    TermSFTPFileItem *item = [TermSFTPFileItem new];
    item->remotePath = remote;
    item->localPath = job->localURL.path;
    item->sizeKnown = e.size != nil;
    item->size = e.size.unsignedLongLongValue;
    item->mode = e.permissions;
    item->modeKnown = e.permissions != 0;
    job->files = [NSMutableArray arrayWithObject:item];
    job->filesTotal = 1;
    job->bytesTotal = item->size;
    [self q_nextFile:job];
}

- (void)q_downloadFile:(TermSFTPJob *)job item:(TermSFTPFileItem *)item
{
    // The temp file first: nothing is opened on the server when the folder is not writable.
    NSString *dir = item->localPath.stringByDeletingLastPathComponent;
    NSString *tmpl = [dir stringByAppendingPathComponent:@".tmt-sftp-XXXXXXXX.part"];
    char path[PATH_MAX];
    if (strlcpy(path, tmpl.fileSystemRepresentation, sizeof path) >= sizeof path) {
        [self q_end:job error:TermSFTPMakeError(TermSFTPErrorName)];
        return;
    }
    int fd = mkostemps(path, 5, O_CLOEXEC);
    if (fd < 0) {
        [self q_end:job error:TermSFTPLocalError(errno)];
        return;
    }
    job->fd = fd;
    job->tempPath = [NSFileManager.defaultManager stringWithFileSystemRepresentation:path length:strlen(path)];

    __weak TermSFTPTransfers *weakSelf = self;
    NSString *remote = item->remotePath;
    [self q_send:job encode:^BOOL(SftpBuf *buf, uint32_t reqID) {
        const char *c = remote.UTF8String;
        return c && sftp_enc_open(buf, reqID, c, SFTP_FXF_READ, NULL);
    } reply:^(const SftpReply *r) {
        TermSFTPTransfers *s = weakSelf;
        if (!s)
            return;
        if (r && r->type == SFTP_FXP_HANDLE)
            job->handle = [NSData dataWithBytes:r->handle length:r->handle_len];
        if ([s q_stopped:job])
            return;
        if (!job->handle) {
            [s q_end:job error:[s q_replyError:r job:job]];
            return;
        }
        [s q_downloadFstat:job];
    }];
}

/// The size of the open file, never the listing's (it may be stale): the download reads that many
/// bytes, or to EOF when the server does not tell.
- (void)q_downloadFstat:(TermSFTPJob *)job
{
    __weak TermSFTPTransfers *weakSelf = self;
    NSData *h = job->handle;
    [self q_send:job encode:^BOOL(SftpBuf *buf, uint32_t reqID) {
        return sftp_enc_handle(buf, SFTP_FXP_FSTAT, reqID, h.bytes, h.length);
    } reply:^(const SftpReply *r) {
        TermSFTPTransfers *s = weakSelf;
        if (!s || [s q_stopped:job])
            return;
        if (!r) {
            [s q_end:job error:[s q_replyError:r job:job]];
            return;
        }
        TermSFTPFileItem *item = job->item;
        item->sizeKnown = NO;   // a listed size only drives the progress until FSTAT tells
        if (r->type == SFTP_FXP_ATTRS && (r->attrs.flags & SFTP_ATTR_SIZE)) {
            if (job->bytesTotal >= item->size)
                job->bytesTotal = job->bytesTotal - item->size + r->attrs.size;
            item->size = r->attrs.size;
            item->sizeKnown = YES;
        }
        if (r->type == SFTP_FXP_ATTRS && (r->attrs.flags & SFTP_ATTR_PERMISSIONS)) {
            item->mode = r->attrs.permissions;
            item->modeKnown = YES;
        }
        [s q_downloadBegin:job];
    }];
}

- (void)q_downloadBegin:(TermSFTPJob *)job
{
    TermSFTPFileItem *item = job->item;
    sftp_xfer_init(&job->xfer, 0, item->sizeKnown ? item->size : SFTP_XFER_SIZE_UNKNOWN,
                   SFTP_XFER_CHUNK, SFTP_XFER_DEPTH);
    job->xferActive = YES;
    if (job->state != TermSFTPTransferRunning)
        [self q_setState:job state:TermSFTPTransferRunning];
    if (sftp_xfer_finished(&job->xfer)) {
        [self q_xferFinished:job];
        return;
    }
    [job->client q_pumpChanged];
}

- (void)q_downloadFileReceived:(TermSFTPJob *)job
{
    TermSFTPFileItem *item = job->item;
    int err = 0;
    if (fchmod(job->fd, TermSFTPDownloadMode(item->mode, item->modeKnown)) != 0)
        err = errno;
    if (close(job->fd) != 0 && !err)
        err = errno;
    job->fd = -1;
    // Two remote names that differ only by case are one file on a case-insensitive disk: the
    // second must not silently replace the first of the same transfer.
    struct stat placed;
    if (!err && lstat(item->localPath.fileSystemRepresentation, &placed) == 0
        && [job->written containsObject:file_key(&placed)])
        err = EEXIST;
    if (!err && rename(job->tempPath.fileSystemRepresentation, item->localPath.fileSystemRepresentation) != 0)
        err = errno;
    if (!err && lstat(item->localPath.fileSystemRepresentation, &placed) == 0) {
        if (!job->written)
            job->written = [NSMutableSet set];
        [job->written addObject:file_key(&placed)];
    }
    if (err) {
        [self q_end:job error:(err == EISDIR || err == ENOTDIR || err == EEXIST || err == ENOTEMPTY)
                                  ? TermSFTPMakeError(TermSFTPErrorExists) : TermSFTPLocalError(err)];
        return;
    }
    job->tempPath = nil;   // renamed: nothing left to clean up
    job->filesDone++;
    [self q_publish:job];
    NSData *h = job->handle;
    job->handle = nil;
    __weak TermSFTPTransfers *weakSelf = self;
    [self q_send:job encode:^BOOL(SftpBuf *buf, uint32_t reqID) {
        return sftp_enc_handle(buf, SFTP_FXP_CLOSE, reqID, h.bytes, h.length);
    } reply:^(const SftpReply *r) {
        TermSFTPTransfers *s = weakSelf;
        if (!s || job->ended)
            return;
        if (!r) {
            [s q_end:job error:[s q_replyError:r job:job]];
            return;
        }
        [s q_nextFile:job];
    }];
}

#pragma mark - Upload (queue)

- (void)q_uploadStart:(TermSFTPJob *)job
{
    NSString *remote = TermSFTPJoinPath(job->remoteFolder, job->name);
    if (!remote) {
        [self q_end:job error:TermSFTPMakeError(TermSFTPErrorName)];
        return;
    }
    struct stat st;
    if (stat(job->localURL.fileSystemRepresentation, &st) != 0) {   // a top-level link is followed
        [self q_end:job error:TermSFTPLocalError(errno)];
        return;
    }
    if (S_ISDIR(st.st_mode)) {
        job->folder = YES;
        [self q_uploadFolder:job remote:remote];
        return;
    }
    if (!S_ISREG(st.st_mode)) {
        job->skipped = 1;
        [self q_end:job error:nil];
        return;
    }
    TermSFTPFileItem *item = [TermSFTPFileItem new];
    item->remotePath = remote;
    item->localPath = job->localURL.path;
    item->size = (uint64_t)st.st_size;
    item->sizeKnown = YES;
    item->mode = (uint32_t)st.st_mode & 0777;
    item->modeKnown = YES;
    job->files = [NSMutableArray arrayWithObject:item];
    job->filesTotal = 1;
    job->bytesTotal = item->size;
    [self q_nextFile:job];
}

- (void)q_uploadFile:(TermSFTPJob *)job item:(TermSFTPFileItem *)item
{
    // Nested files never follow a link (the walk skipped links); the top level item may be one.
    int flags = O_RDONLY | O_CLOEXEC | (job->folder ? O_NOFOLLOW : 0);
    int fd = open(item->localPath.fileSystemRepresentation, flags);
    struct stat st;
    if (fd < 0 || fstat(fd, &st) != 0) {
        int err = errno;
        if (fd >= 0)
            close(fd);
        [self q_end:job error:TermSFTPLocalError(err)];
        return;
    }
    if (!S_ISREG(st.st_mode)) {   // changed since the walk
        close(fd);
        job->skipped++;
        [self q_nextFile:job];
        return;
    }
    job->fd = fd;
    if ((uint64_t)st.st_size != item->size) {
        if (job->bytesTotal >= item->size)
            job->bytesTotal = job->bytesTotal - item->size + (uint64_t)st.st_size;
        item->size = (uint64_t)st.st_size;
    }
    SftpAttrs attrs;
    memset(&attrs, 0, sizeof attrs);
    attrs.flags = SFTP_ATTR_PERMISSIONS;
    attrs.permissions = item->mode & 0777;
    __weak TermSFTPTransfers *weakSelf = self;
    NSString *remote = item->remotePath;
    [self q_send:job encode:^BOOL(SftpBuf *buf, uint32_t reqID) {
        const char *c = remote.UTF8String;
        return c && sftp_enc_open(buf, reqID, c, SFTP_FXF_WRITE | SFTP_FXF_CREAT | SFTP_FXF_TRUNC, &attrs);
    } reply:^(const SftpReply *r) {
        TermSFTPTransfers *s = weakSelf;
        if (!s)
            return;
        if (r && r->type == SFTP_FXP_HANDLE) {
            job->handle = [NSData dataWithBytes:r->handle length:r->handle_len];
            job->partial = YES;
        }
        if ([s q_stopped:job])
            return;
        if (!job->handle) {
            [s q_end:job error:[s q_replyError:r job:job]];
            return;
        }
        sftp_xfer_init(&job->xfer, 1, item->size, SFTP_XFER_CHUNK, SFTP_XFER_DEPTH);
        job->xferActive = YES;
        if (job->state != TermSFTPTransferRunning)
            [s q_setState:job state:TermSFTPTransferRunning];
        if (sftp_xfer_finished(&job->xfer)) {
            [s q_xferFinished:job];
            return;
        }
        [job->client q_pumpChanged];
    }];
}

- (void)q_uploadFileSent:(TermSFTPJob *)job
{
    if (job->fd >= 0)
        close(job->fd);
    job->fd = -1;
    NSData *h = job->handle;
    job->handle = nil;
    __weak TermSFTPTransfers *weakSelf = self;
    [self q_send:job encode:^BOOL(SftpBuf *buf, uint32_t reqID) {
        return sftp_enc_handle(buf, SFTP_FXP_CLOSE, reqID, h.bytes, h.length);
    } reply:^(const SftpReply *r) {
        TermSFTPTransfers *s = weakSelf;
        if (!s || job->ended)
            return;
        if (!r || r->type != SFTP_FXP_STATUS || r->status != SFTP_FX_OK) {
            [s q_end:job error:[s q_replyError:r job:job]];
            return;
        }
        job->filesDone++;
        job->partial = NO;   // this file is complete on the server
        [s q_publish:job];
        [s q_nextFile:job];
    }];
}

#pragma mark - Folders (queue)

/// Creates a local folder, or accepts one that is already a real folder (never a link to one), at
/// every level of a download. nil or the error.
static NSError *local_mkdir(NSString *path)
{
    const char *p = path.fileSystemRepresentation;
    if (mkdir(p, 0777) == 0)
        return nil;
    int err = errno;
    if (err != EEXIST)
        return TermSFTPLocalError(err);
    struct stat st;
    if (lstat(p, &st) == 0 && S_ISDIR(st.st_mode))
        return nil;   // merge
    return TermSFTPMakeError(TermSFTPErrorExists);
}

- (void)q_filesListed:(TermSFTPJob *)job
{
    job->filesTotal = (NSInteger)job->files.count;
    uint64_t total = 0;
    for (TermSFTPFileItem *f in job->files)
        total += f->size;
    job->bytesTotal = total;
    [self q_setState:job state:TermSFTPTransferRunning];
    [self q_nextFile:job];
}

- (void)q_downloadFolder:(TermSFTPJob *)job remote:(NSString *)remote
{
    job->folder = YES;
    [self q_publish:job];
    NSString *local = job->localURL.path;
    NSError *err = local_mkdir(local);
    if (err) {
        [self q_end:job error:err];
        return;
    }
    job->files = [NSMutableArray array];
    [self q_walkRemote:job pending:[NSMutableArray arrayWithObject:@[remote, local]]];
}

/// Breadth-first over the server folders: sub-folders are created locally as they are found, files
/// are listed with their sizes; links, special files and names this Mac cannot use are skipped.
- (void)q_walkRemote:(TermSFTPJob *)job pending:(NSMutableArray<NSArray<NSString *> *> *)pending
{
    if ([self q_stopped:job])
        return;
    if (pending.count == 0) {
        [self q_filesListed:job];
        return;
    }
    NSArray<NSString *> *pair = pending.firstObject;
    [pending removeObjectAtIndex:0];
    __weak TermSFTPTransfers *weakSelf = self;
    [job->client q_listDirectory:pair[0] completion:^(NSArray<TermSFTPEntry *> *entries, NSError *error) {
        TermSFTPTransfers *s = weakSelf;
        if (!s || [s q_stopped:job])
            return;
        if (!entries) {
            [s q_end:job error:error];
            return;
        }
        for (TermSFTPEntry *e in entries) {
            NSString *r = TermSFTPJoinListedPath(pair[0], e.name);
            if (!r || !e.supported || (e.kind != TermSFTPEntryFolder && e.kind != TermSFTPEntryFile)) {
                job->skipped++;
                continue;
            }
            NSString *l = [pair[1] stringByAppendingPathComponent:e.name];
            if (e.kind == TermSFTPEntryFolder) {
                NSError *err = local_mkdir(l);
                if (err) {
                    [s q_end:job error:err];
                    return;
                }
                [pending addObject:@[r, l]];
                continue;
            }
            TermSFTPFileItem *item = [TermSFTPFileItem new];
            item->remotePath = r;
            item->localPath = l;
            item->sizeKnown = e.size != nil;
            item->size = e.size.unsignedLongLongValue;
            item->mode = e.permissions;
            item->modeKnown = e.permissions != 0;
            [job->files addObject:item];
        }
        [s q_walkRemote:job pending:pending];
    }];
}

- (void)q_uploadFolder:(TermSFTPJob *)job remote:(NSString *)remote
{
    job->folder = YES;
    [self q_publish:job];
    NSURL *root = job->localURL.URLByResolvingSymlinksInPath;
    struct stat st;
    if (stat(root.fileSystemRepresentation, &st) != 0) {
        [self q_end:job error:TermSFTPLocalError(errno)];
        return;
    }
    // Folder modes keep owner rwx (as OpenSSH does), or the files could not be written into them.
    job->mkdirs = [NSMutableArray arrayWithObject:remote];
    job->mkdirModes = [NSMutableArray arrayWithObject:@((st.st_mode & 0777) | 0700)];
    job->files = [NSMutableArray array];

    // Remote folder of each open level of the walk: [0] = the root. Skipped folders are not entered.
    NSMutableArray<NSString *> *remoteAt = [NSMutableArray arrayWithObject:remote];
    NSArray<NSURLResourceKey> *keys = @[NSURLIsDirectoryKey, NSURLIsSymbolicLinkKey, NSURLIsRegularFileKey,
                                        NSURLFileSizeKey];
    __block NSError *walkError = nil;
    NSDirectoryEnumerator<NSURL *> *en = [NSFileManager.defaultManager enumeratorAtURL:root
        includingPropertiesForKeys:keys options:0 errorHandler:^BOOL(NSURL *url, NSError *error) {
            (void)url;
            walkError = error;
            return NO;
        }];
    for (NSURL *u in en) {
        NSUInteger level = en.level;   // 1 = a child of the root
        if (level == 0 || level > remoteAt.count)
            continue;
        [remoteAt removeObjectsInRange:NSMakeRange(level, remoteAt.count - level)];
        NSString *parent = remoteAt[level - 1];
        NSDictionary<NSURLResourceKey, id> *v = [u resourceValuesForKeys:keys error:NULL];
        BOOL isDir = [v[NSURLIsDirectoryKey] boolValue] && ![v[NSURLIsSymbolicLinkKey] boolValue];
        NSString *r = parent ? TermSFTPJoinPath(parent, u.lastPathComponent) : nil;
        if (!r || [v[NSURLIsSymbolicLinkKey] boolValue]
            || (!isDir && ![v[NSURLIsRegularFileKey] boolValue])) {
            job->skipped++;
            if (isDir)
                [en skipDescendants];
            continue;
        }
        if (lstat(u.fileSystemRepresentation, &st) != 0) {
            job->skipped++;
            continue;
        }
        if (isDir) {
            [remoteAt addObject:r];
            [job->mkdirs addObject:r];
            [job->mkdirModes addObject:@((st.st_mode & 0777) | 0700)];
            continue;
        }
        TermSFTPFileItem *item = [TermSFTPFileItem new];
        item->remotePath = r;
        item->localPath = u.path;
        item->size = (uint64_t)st.st_size;
        item->sizeKnown = YES;
        item->mode = (uint32_t)st.st_mode & 0777;
        item->modeKnown = YES;
        [job->files addObject:item];
    }
    if (walkError) {
        int err = EIO;
        for (NSError *e = walkError; e; e = e.userInfo[NSUnderlyingErrorKey])
            if ([e.domain isEqualToString:NSPOSIXErrorDomain])
                err = (int)e.code;
        [self q_end:job error:TermSFTPLocalError(err)];
        return;
    }
    [self q_mkdir:job index:0];
}

/// MKDIR each remote folder, parents first. A failure on an existing folder merges into it; an
/// item of another kind with that name fails the transfer.
- (void)q_mkdir:(TermSFTPJob *)job index:(NSUInteger)i
{
    if ([self q_stopped:job])
        return;
    if (i >= job->mkdirs.count) {
        [self q_filesListed:job];
        return;
    }
    NSString *path = job->mkdirs[i];
    SftpAttrs attrs;
    memset(&attrs, 0, sizeof attrs);
    attrs.flags = SFTP_ATTR_PERMISSIONS;
    attrs.permissions = job->mkdirModes[i].unsignedIntValue;
    __weak TermSFTPTransfers *weakSelf = self;
    [self q_send:job encode:^BOOL(SftpBuf *buf, uint32_t reqID) {
        const char *c = path.UTF8String;
        return c && sftp_enc_mkdir(buf, reqID, c, &attrs);
    } reply:^(const SftpReply *r) {
        TermSFTPTransfers *s = weakSelf;
        if (!s || [s q_stopped:job])
            return;
        if (!r) {
            [s q_end:job error:[s q_replyError:r job:job]];
            return;
        }
        if (r->type == SFTP_FXP_STATUS && r->status == SFTP_FX_OK) {
            [s q_mkdir:job index:i + 1];
            return;
        }
        NSError *mkdirError = [s q_replyError:r job:job];
        [job->client q_stat:path completion:^(TermSFTPEntry *st, NSError *error) {
            (void)error;
            TermSFTPTransfers *s2 = weakSelf;
            if (!s2 || [s2 q_stopped:job])
                return;
            if (st.kind == TermSFTPEntryFolder)
                [s2 q_mkdir:job index:i + 1];
            else
                [s2 q_end:job error:st ? TermSFTPMakeError(TermSFTPErrorExists) : mkdirError];
        }];
    }];
}

#pragma mark - TermSFTPBulkPump (queue)

- (BOOL)q_fillRequests:(SftpBuf *)buf client:(TermSFTPClient *)client
{
    TermSFTPJob *job = _qJob;
    if (!job || !job->xferActive || job->ended)
        return NO;
    BOOL appended = NO;
    uint64_t off;
    uint32_t len;
    const unsigned char *h = job->handle.bytes;
    size_t hlen = job->handle.length;
    while (sftp_xfer_next(&job->xfer, &off, &len)) {
        uint32_t reqID;
        if (!job->upload) {
            reqID = [client q_nextID];
            if (!sftp_enc_read(buf, reqID, h, hlen, off, len))
                break;
            sftp_xfer_sent(&job->xfer, reqID, off, len);
        } else {
            if (sftp_write_packet_size(hlen, len) > buf->cap - buf->len)
                break;
            ssize_t n;
            do {
                n = pread(job->fd, _chunk, len, (off_t)off);
            } while (n < 0 && errno == EINTR);
            if (n < 0) {
                job->error = TermSFTPLocalError(errno);
                sftp_xfer_cancel(&job->xfer);
                break;
            }
            if (n == 0) {
                sftp_xfer_end_at(&job->xfer, off);
                break;
            }
            reqID = [client q_nextID];
            if (!sftp_enc_write(buf, reqID, h, hlen, off, _chunk, (uint32_t)n))
                break;
            sftp_xfer_sent(&job->xfer, reqID, off, (uint32_t)n);
        }
        appended = YES;
    }
    if (job->xfer.peak > job->peak)
        job->peak = job->xfer.peak;
    if (!appended && sftp_xfer_finished(&job->xfer)) {
        // Finished without a reply to wait for (a short local file, a local read error).
        dispatch_async(client.queue, ^{
            if (self->_qJob == job && job->xferActive && sftp_xfer_finished(&job->xfer))
                [self q_xferFinished:job];
        });
    }
    return appended;
}

- (BOOL)q_ownsReply:(uint32_t)replyID
{
    TermSFTPJob *job = _qJob;
    return job && job->xferActive && sftp_xfer_owns(&job->xfer, replyID);
}

- (void)q_handleReply:(const SftpReply *)r
{
    TermSFTPJob *job = _qJob;
    if (!job)
        return;
    SftpXfer *x = &job->xfer;
    if (r->type == SFTP_FXP_DATA) {
        uint64_t off;
        size_t left = 0;   // never past an EOF seen earlier
        if (sftp_xfer_data(x, r->id, r->data_len, &off, &left) && job->fd >= 0 && !job->error) {
            const unsigned char *p = r->data;   // straight from the receive buffer
            while (left > 0) {
                ssize_t w = pwrite(job->fd, p, left, (off_t)off);
                if (w < 0 && errno == EINTR)
                    continue;
                if (w <= 0) {
                    job->error = TermSFTPLocalError(w < 0 ? errno : EIO);
                    sftp_xfer_cancel(x);
                    break;
                }
                p += w;
                off += (uint64_t)w;
                left -= (size_t)w;
            }
        }
    } else if (r->type == SFTP_FXP_STATUS) {
        sftp_xfer_status(x, r->id, r->status);
    } else {
        sftp_xfer_status(x, r->id, SFTP_FX_BAD_MESSAGE);
        x->error = SFTP_XFER_EPROTO;   // a reply type READ/WRITE never gets
    }
    job->bytesDone = job->fileBase + x->done;
    if (sftp_xfer_finished(x)) {
        [self q_xferFinished:job];
        return;
    }
    [self q_progress:job];
}

- (void)q_connectionClosed:(NSError *)error
{
    TermSFTPJob *job = _qJob;
    if (job) {
        job->handle = nil;   // gone with the connection: no CLOSE
        [self q_end:job error:error];
    }
    __weak TermSFTPTransfers *weakSelf = self;
    dispatch_async(dispatch_get_main_queue(), ^{ [weakSelf m_connectionClosed:error]; });
}

@end
