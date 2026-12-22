// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import <Foundation/Foundation.h>

#import "TermAskpass.h"

#include "term_host.h"

@class TermVault;

NS_ASSUME_NONNULL_BEGIN

/// Reply to a prompt: answer nil rejects; save asks to store a secret in the vault.
typedef void (^TermSSHPromptReply)(NSMutableData *_Nullable answer, BOOL save);

/// NULL-terminated strdup'd copy for exec; free with TermSSHFreeCVec. NULL on allocation failure.
char *_Nullable *_Nullable TermSSHMakeCVec(NSArray<NSString *> *items);
void TermSSHFreeCVec(char *_Nullable *_Nullable v);

/// The askpass side of one ssh process (terminal or SFTP): opens the socket the bundled helper
/// talks to, answers ssh's own password/passphrase prompt for this host from the vault once,
/// asks promptUI otherwise, and stores a secret the user asked to save only after ssh accepted it
/// (no repeat prompt for 5 s, -commitPendingSecret, or a non-255 exit). Main queue.
@interface TermSSHAuth : NSObject
- (instancetype)initWithHost:(TermHost)host vault:(nullable TermVault *)vault NS_DESIGNATED_INITIALIZER;
- (instancetype)init NS_UNAVAILABLE;
@property (copy) NSString *helperPath;   // default: <main bundle exe dir>/tmt-term-askpass
@property (copy, nullable) void (^promptUI)(NSString *prompt, TermAskpassKind kind,
                                            NSString *_Nullable secretKind, TermSSHPromptReply reply);
/// base + SSH_ASKPASS, SSH_ASKPASS_REQUIRE=force, DISPLAY=:0, TMT_ASKPASS_SOCK, TMT_ASKPASS_TOKEN,
/// then HOME/USER/LOGNAME/SSH_AUTH_SOCK of this process when set. nil + TermSSHSessionError
/// AskpassMissing / Askpass.
- (nullable NSArray<NSString *> *)environmentWithBase:(NSArray<NSString *> *)base error:(NSError **)error;
- (void)handlePrompt:(NSString *)prompt kind:(TermAskpassKind)kind reply:(void (^)(NSMutableData *_Nullable))reply;
- (void)commitPendingSecret;            // ssh has authenticated
- (void)sshExitedWithStatus:(int)status; // != 255 commits, 255 drops; ends the auth
- (void)invalidate;                      // drops a held secret, closes the socket; later prompts get nil
#ifdef TERM_SSH_TESTING
- (nullable NSMutableData *)testPendingSecret;
#endif
@end

NS_ASSUME_NONNULL_END
