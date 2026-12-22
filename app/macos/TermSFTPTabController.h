// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import <Cocoa/Cocoa.h>

#include "term_host.h"

@class TermVault;

NS_ASSUME_NONNULL_BEGIN

/// One SFTP tab: This Mac | server panes with Upload / Download, the transfer list, a Show hidden
/// files checkbox and a connection overlay (Connecting…, errors with ssh output, Reconnect). Main queue.
@interface TermSFTPTabController : NSObject
- (instancetype)initWithHost:(TermHost)host vault:(TermVault *)vault defaults:(NSUserDefaults *)defaults;
- (instancetype)init NS_UNAVAILABLE;
@property (readonly) NSString *identifier;     // "sftp-<UUID>"
@property (readonly) NSString *title;          // term.sftp.tabTitle with the sidebar host title
@property (readonly) NSView *view;
@property (readonly) NSView *focusView;        // remote table
@property (copy, nullable) void (^onTitleChanged)(NSString *title);
@property (readonly) BOOL hasActiveTransfers;
- (void)connect;     // also Reconnect
- (void)terminate;   // cancelAll (temp files gone), then close
@end

NS_ASSUME_NONNULL_END
