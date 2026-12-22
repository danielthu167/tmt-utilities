// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import <Cocoa/Cocoa.h>

@class TermSSHSession;

NS_ASSUME_NONNULL_BEGIN

/// Draws a TermSSHSession's VtScreen (CoreText, dirty rows only) and sends keys, paste and
/// resize back. Scroll wheel moves into scrollback; drag selects, Cmd-C copies.
@interface TermVTView : NSView
@property (nonatomic, nullable) TermSSHSession *session;
@property (nonatomic) BOOL optionAsMeta;
@property (nonatomic, readonly) int rows, cols;
@end

NS_ASSUME_NONNULL_END
