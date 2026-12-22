// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import <Foundation/Foundation.h>

#import "TermSFTPClient.h"
#import "TermSFTPModel.h"

NS_ASSUME_NONNULL_BEGIN

typedef NS_ENUM(NSInteger, TermSFTPTransferState) {
    TermSFTPTransferWaiting, TermSFTPTransferPreparing, TermSFTPTransferRunning,
    TermSFTPTransferDone, TermSFTPTransferFailed, TermSFTPTransferCancelled,
};

/// One queued item as the UI sees it; changed on the main queue only.
@interface TermSFTPTransfer : NSObject
@property (readonly) BOOL upload;
@property (readonly, copy) NSString *name;
@property (readonly) BOOL folder;
@property (readonly, copy) NSString *destinationFolder;   // remote folder (upload) / local path (download)
@property (readonly) TermSFTPTransferState state;
@property (readonly) uint64_t bytesDone, bytesTotal;      // total 0 = not known yet
@property (readonly) NSInteger filesDone, filesTotal, skipped;
@property (readonly, nullable) NSError *error;
@property (readonly) BOOL partialOnServer;                // upload cut short after OPEN succeeded
@property (readonly, getter=isFinished) BOOL finished;    // Done / Failed / Cancelled
@property (copy, nullable) void (^onFinish)(TermSFTPTransfer *transfer);   // main, once
@end

/// FIFO queue, one transfer at a time on client.queue (browsing continues alongside). Main queue API.
@interface TermSFTPTransfers : NSObject <TermSFTPBulkPump>
@property (nullable, nonatomic) TermSFTPClient *client;   // set on ready; replaced only while idle
@property (readonly) NSArray<TermSFTPTransfer *> *transfers;   // oldest first
/// nil = rows added/removed; a transfer = its values changed (state changes at once, byte counts
/// at most every 100 ms).
@property (copy, nullable) void (^onChange)(TermSFTPTransfer *_Nullable transfer);
@property (readonly) BOOL hasActiveTransfers;             // any Waiting / Preparing / Running
- (TermSFTPTransfer *)uploadItemAtURL:(NSURL *)item toRemoteFolder:(NSString *)folder;
- (TermSFTPTransfer *)downloadEntry:(TermSFTPEntry *)entry fromRemoteFolder:(NSString *)folder
                        toLocalURL:(NSURL *)destination;   // destination = full path of the new item
- (void)cancel:(TermSFTPTransfer *)transfer;
- (void)cancelAll;       // synchronous: temp files are gone and every onFinish ran when it returns
- (void)clearFinished;
#ifdef TERM_SSH_TESTING
@property (readonly) int testPeakOutstanding;
#endif
@end

NS_ASSUME_NONNULL_END
