// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import <Foundation/Foundation.h>

#include "term_serial.h"

NS_ASSUME_NONNULL_BEGIN

typedef NS_ENUM(NSInteger, TermSessionState) {
    TermSessionStateClosed,
    TermSessionStateOpen,
    TermSessionStateWaiting,   // device unplugged; reopens when it comes back (autoReconnect)
    TermSessionStateError,     // open failed; see lastError
};

/// One open serial port: a read dispatch source on a private queue with one reused
/// buffer, bytes batched to the main queue at most every 33 ms, hot-plug reconnect and
/// an optional raw log file. Every block and property is main-queue only.
@interface TermSession : NSObject

@property (nonatomic, copy, nullable) void (^onData)(const unsigned char *bytes, size_t n, uint64_t monotonicNs);
@property (nonatomic, copy, nullable) void (^onStateChange)(TermSessionState state);
/// Called when a serial port appears or disappears (the port list changed).
@property (nonatomic, copy, nullable) dispatch_block_t onPortsChanged;
@property (nonatomic) BOOL autoReconnect;
@property (nonatomic, readonly) TermSessionState state;
@property (nonatomic, readonly, copy, nullable) NSString *path;
/// errno of the last failed open (EBUSY: another app holds the port).
@property (nonatomic, readonly) int lastError;

- (BOOL)openPath:(NSString *)path config:(TermSerialConfig)config error:(NSError *_Nullable *_Nullable)error;
- (void)applyConfig:(TermSerialConfig)config;
- (void)setDTR:(int)dtr RTS:(int)rts;
- (void)send:(NSData *)data;
- (void)close;

- (BOOL)startLogToURL:(NSURL *)url error:(NSError *_Nullable *_Nullable)error;
- (void)stopLog;
@property (nonatomic, readonly, getter=isLogging) BOOL logging;

@end

NS_ASSUME_NONNULL_END
