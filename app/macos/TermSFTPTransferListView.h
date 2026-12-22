// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import <Cocoa/Cocoa.h>

#import "TermSFTPTransfers.h"

NS_ASSUME_NONNULL_BEGIN

/// "Transfers" header with Clear Finished; one row per transfer: arrow.up.circle /
/// arrow.down.circle, name, NSProgressIndicator (bar; indeterminate while Preparing or total 0),
/// detail text, Cancel (xmark.circle, tooltip term.ssh.cancel) while Waiting/Preparing/Running.
@interface TermSFTPTransferListView : NSView
@property (copy, nullable) void (^onCancel)(TermSFTPTransfer *transfer);
@property (copy, nullable) void (^onClearFinished)(void);
- (void)setTransfers:(NSArray<TermSFTPTransfer *> *)transfers;   // rows added/removed
- (void)refreshTransfer:(TermSFTPTransfer *)transfer;             // only changed text/values are set
@end

/// Waiting / Preparing… / "<done> of <total>" / "<n> of <m> files · …" / Done / Done · N skipped /
/// Failed: <TermSFTPErrorText> / Cancelled; an upload with partialOnServer wraps it in term.sftp.state.partial.
NSString *TermSFTPTransferDetail(TermSFTPTransfer *transfer);

NS_ASSUME_NONNULL_END
