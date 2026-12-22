// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import <Foundation/Foundation.h>

#import "TermAskpass.h"
#import "TermSSHAuth.h"

#include "term_host.h"
#include "vt_screen.h"

@class TermVault;

NS_ASSUME_NONNULL_BEGIN

extern NSErrorDomain const TermSSHSessionErrorDomain;

typedef NS_ERROR_ENUM(TermSSHSessionErrorDomain, TermSSHSessionError) {
    TermSSHSessionErrorInvalidHost = 1,
    TermSSHSessionErrorInvalidJump = 2,
    TermSSHSessionErrorAskpassMissing = 3,
    TermSSHSessionErrorAskpass = 4,
    TermSSHSessionErrorScreen = 5,
    TermSSHSessionErrorAlreadyStarted = 6,
    TermSSHSessionErrorAppSupport = 7,   // no bundle id, or the known_hosts dir could not be created
};

/// Builds the ssh argv (argv[0] = "ssh") for host, optionally through jump. A jump runs as a
/// ProxyCommand that uses the same knownHosts file; a jump host/user holding a shell
/// metacharacter or '%' fails with InvalidJump; a quote in the target host name with a jump host, or a '%', '"' or '\' in a key path or knownHosts fails with
/// InvalidHost / InvalidJump (ssh would expand it as a token). Exported for tests.
NSArray<NSString *> *_Nullable TermSSHBuildArgv(const TermHost *host, const TermHost *_Nullable jump,
                                                NSString *knownHosts, NSError **err);

/// The SFTP subsystem argv: TermSSHBuildArgv with "-o ServerAliveInterval=15 -T -s" before "-p"
/// and "sftp" after the destination. Same checks and errors. Exported for tests.
NSArray<NSString *> *_Nullable TermSSHBuildSFTPArgv(const TermHost *host, const TermHost *_Nullable jump,
                                                    NSString *knownHosts, NSError **err);

/// Vault kind (@"password" / @"passphrase") for a secret prompt that ssh itself prints for host:
/// "<user>@<host>'s password:", keyboard-interactive "(<user>@<host>) Password:", or
/// "Enter passphrase for key '<key path>'". nil for anything else (a jump host's prompt,
/// server-worded text). localUser stands in when host has no user. Exported for tests.
NSString *_Nullable TermSSHSecretKindForPrompt(NSString *prompt, const TermHost *host, NSString *localUser);

/// <base>/<bundleID>/known_hosts; creates the dir 0700. nil + AppSupport error when bundleID is
/// nil/empty or the directory cannot be created. Exported for tests.
NSString *_Nullable TermSSHKnownHostsPath(NSString *_Nullable bundleID, NSURL *base, NSError **err);

/// Runs /usr/bin/ssh on a pty and feeds a VtScreen. Public methods: main queue.
/// The screen lives on a private serial queue; read it only inside -withScreen:.
@interface TermSSHSession : NSObject

- (instancetype)initWithHost:(TermHost)host jump:(nullable NSValue *)jump vault:(TermVault *)vault;
- (instancetype)init NS_UNAVAILABLE;
#ifdef TERM_SSH_TESTING
/// Test-only: runs executable with argv instead of ssh (no askpass).
- (instancetype)initWithExecutable:(NSString *)path argv:(NSArray<NSString *> *)argv;
/// Test-only: sets the vault and host id used for secret prompts.
- (void)testSetVault:(nullable TermVault *)vault hostID:(NSString *)hostID;
/// Test-only: sets the whole host struct (needed for TermSSHSecretKindForPrompt's user/name).
- (void)testSetHost:(TermHost)host;
/// Test-only: feeds a prompt as if it came from the askpass socket.
- (void)testPrompt:(NSString *)prompt kind:(TermAskpassKind)kind reply:(void (^)(NSMutableData *_Nullable))reply;
/// Test-only: the secret currently held pending a save (nil once dropped or committed).
- (nullable NSMutableData *)testPendingSecret;
#endif

/// Runs block synchronously on the session queue with the screen (NULL before start).
- (void)withScreen:(void (^)(VtScreen *_Nullable s))block;

@property (copy, nullable) dispatch_block_t onScreenChanged; // main queue, coalesced <= 60 Hz
@property (copy, nullable) void (^onExit)(int status);       // main queue, once; 255 = disconnected
/// Asked for every prompt the vault cannot answer (main queue). nil rejects.
@property (copy, nullable) void (^promptUI)(NSString *prompt, TermAskpassKind kind,
                                            NSString *_Nullable secretKind, TermSSHPromptReply reply);

- (BOOL)startWithRows:(int)rows cols:(int)cols error:(NSError **)error;
- (void)sendBytes:(NSData *)data;
- (void)resizeRows:(int)rows cols:(int)cols;
- (void)terminate;

@end

NS_ASSUME_NONNULL_END
