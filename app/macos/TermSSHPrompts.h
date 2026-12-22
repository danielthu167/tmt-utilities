// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import <Cocoa/Cocoa.h>

#import "TermAskpass.h"

NS_ASSUME_NONNULL_BEGIN

/// Default dialogs for ssh askpass prompts. Main queue.
@interface TermSSHPrompts : NSObject
/// Secret: secure field + "Save in Keychain". HostKey: prompt verbatim, Reject is the default
/// (answer non-nil = accept). Other: prompt + text field. Sheet on window, else app-modal.
+ (void)presentPrompt:(NSString *)prompt
                 kind:(TermAskpassKind)kind
           secretKind:(nullable NSString *)secretKind
               window:(nullable NSWindow *)window
                reply:(void (^)(NSMutableData *_Nullable answer, BOOL save))reply;
@end

NS_ASSUME_NONNULL_END
