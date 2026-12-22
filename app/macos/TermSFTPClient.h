// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import <Foundation/Foundation.h>

#import "TermSFTPModel.h"
#import "TermSSHAuth.h"

#include "sftp_codec.h"
#include "term_host.h"

@class TermVault;

NS_ASSUME_NONNULL_BEGIN

typedef NS_ENUM(NSInteger, TermSFTPClientState) {
    TermSFTPClientIdle, TermSFTPClientConnecting, TermSFTPClientReady, TermSFTPClientClosed,
};

@class TermSFTPClient;

/// Bulk READ/WRITE traffic of the running transfer. Every method runs on client.queue.
@protocol TermSFTPBulkPump <NSObject>
/// Appends requests while buf has room (encoders fail when it is full). YES if anything was appended.
- (BOOL)q_fillRequests:(SftpBuf *)buf client:(TermSFTPClient *)client;
- (BOOL)q_ownsReply:(uint32_t)replyID;
- (void)q_handleReply:(const SftpReply *)reply;     // reply valid during the call only
- (void)q_connectionClosed:(NSError *)error;
@end

/// One SFTP session: /usr/bin/ssh (TermSSHBuildSFTPArgv + TermSSHAuth) over term_proc pipes,
/// SFTP v3 via sftp_codec. Public API and callbacks: main queue. I/O: a private serial queue.
@interface TermSFTPClient : NSObject
- (instancetype)initWithHost:(TermHost)host jump:(nullable NSValue *)jump vault:(TermVault *)vault;
- (instancetype)init NS_UNAVAILABLE;
#ifdef TERM_SSH_TESTING
- (instancetype)initWithExecutable:(NSString *)path argv:(NSArray<NSString *> *)argv; // no askpass
- (void)testKillProcess;                                   // SIGKILL to the child's process group
#endif
@property (readonly) TermSFTPClientState state;
@property (copy, nullable) void (^promptUI)(NSString *prompt, TermAskpassKind kind,
                                            NSString *_Nullable secretKind, TermSSHPromptReply reply);
@property (copy, nullable) void (^onReady)(void);             // once, after VERSION 3
@property (copy, nullable) void (^onClosed)(NSError *error);  // once; not after -close
- (BOOL)startWithError:(NSError **)error;
- (void)close;   // EOF to ssh, SIGTERM to its group after 1 s; pending completions get Cancelled
- (void)realPath:(NSString *)path completion:(void (^)(NSString *_Nullable path, NSError *_Nullable error))done;
- (void)listDirectory:(NSString *)path
           completion:(void (^)(NSArray<TermSFTPEntry *> *_Nullable entries, NSError *_Nullable error))done;
- (void)stat:(NSString *)path completion:(void (^)(TermSFTPEntry *_Nullable entry, NSError *_Nullable error))done;

// Queue-confined API for TermSFTPTransfers.
@property (readonly) dispatch_queue_t queue;
- (uint32_t)q_nextID;
/// Encodes one control request (queued in a small backlog when the send buffer is full) and calls
/// reply once on the queue — with NULL when the connection closes first. NO when not Ready or the
/// request cannot be encoded (empty or too long path).
- (BOOL)q_sendControl:(BOOL (^)(SftpBuf *buf, uint32_t reqID))encode
                reply:(void (^)(const SftpReply *_Nullable reply))reply;
@property (nullable, weak) id<TermSFTPBulkPump> q_pump;
- (void)q_pumpChanged;   // the pump has requests to send: fill + flush
/// The error pending requests end with once closed (Cancelled after -close, else the close reason).
@property (readonly, nullable) NSError *q_closeError;
/// Queue versions of the browsing calls: done runs on the queue.
- (void)q_listDirectory:(NSString *)path
             completion:(void (^)(NSArray<TermSFTPEntry *> *_Nullable entries, NSError *_Nullable error))done;
- (void)q_stat:(NSString *)path completion:(void (^)(TermSFTPEntry *_Nullable entry, NSError *_Nullable error))done;
@end

NS_ASSUME_NONNULL_END
