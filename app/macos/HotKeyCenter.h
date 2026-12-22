// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import <Foundation/Foundation.h>

NS_ASSUME_NONNULL_BEGIN

/// Global hotkeys through Carbon RegisterEventHotKey (public API, works for
/// LSUIElement apps, needs no Accessibility permission). Handlers run on the
/// main thread. Shared by every module in the app. While one of the app's
/// menus is open, a matching key press closes the menu and the handler runs
/// on the next main-queue turn, unless the token's keep-menu predicate says
/// the handler can run with the menu still open.
@interface HotKeyCenter : NSObject

+ (instancetype)shared;

/// Returns a token > 0, or 0 when the combination is taken or invalid.
- (UInt32)registerKeyCode:(UInt32)keyCode carbonModifiers:(UInt32)modifiers handler:(dispatch_block_t)handler;
- (void)unregisterToken:(UInt32)token;
/// Evaluated when the hotkey fires while one of our menus is open: YES runs
/// the handler right away and leaves the menu open (e.g. to capture it); NO
/// (or no predicate) closes the menu first. It runs inside the key handling
/// while the menu tracks: keep it cheap and do not touch menu state.
- (void)setKeepsMenuOpen:(nullable BOOL (^)(void))predicate forToken:(UInt32)token;

@end

NS_ASSUME_NONNULL_END
