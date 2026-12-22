// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import <Foundation/Foundation.h>

NS_ASSUME_NONNULL_BEGIN

typedef NS_ENUM(NSInteger, TermAskpassKind) {
    TermAskpassKindSecret,
    TermAskpassKindHostKey,
    TermAskpassKindOther,
};

/// Local end of the bundled tmt-term-askpass helper: a private Unix socket that ssh's
/// SSH_ASKPASS prompts arrive on. Answers are never logged.
///
/// The session passes socketPath/token to ssh as TMT_ASKPASS_SOCK/TMT_ASKPASS_TOKEN, so every
/// ssh child (ProxyCommand, LocalCommand, …) inherits the token. Accepted: those children run
/// as the same user, who could reach the 0700 socket anyway, and each socket + token lives
/// only as long as one session.
@interface TermAskpass : NSObject
/// Creates a 0700 temp dir + listening socket; token is 32 random bytes hex (SecRandomCopyBytes).
- (nullable instancetype)initWithError:(NSError **)error;
- (instancetype)init NS_UNAVAILABLE;
@property (readonly) NSString *socketPath, *token;
/// Called on the main queue; reply(nil) rejects. Prompt text is ssh's, shown verbatim.
/// reply may be called once; later calls are ignored. reply consumes answer and wipes it
/// (TermWipeData) once the bytes have been written out.
@property (copy, nullable) void (^onPrompt)(NSString *prompt, TermAskpassKind kind,
                                            void (^reply)(NSMutableData *_Nullable answer));
- (void)invalidate; // closes socket, removes dir
+ (TermAskpassKind)classifyPrompt:(NSString *)prompt;
#ifdef TERM_SSH_TESTING
/// Overrides the whole-request deadline (token line + frame); 0 restores the 5 s default.
+ (void)testSetRequestDeadlineNs:(uint64_t)ns;
#endif
@end

NS_ASSUME_NONNULL_END
