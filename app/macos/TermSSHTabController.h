// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import <Cocoa/Cocoa.h>

#include "term_host.h"

@class TermVault;

NS_ASSUME_NONNULL_BEGIN

/// One SSH tab: a TermVTView over a TermSSHSession, with a Disconnected / Session ended overlay
/// and Reconnect. Main queue only.
@interface TermSSHTabController : NSObject

- (instancetype)initWithHost:(TermHost)host vault:(TermVault *)vault;
- (instancetype)init NS_UNAVAILABLE;

@property (readonly) NSString *identifier;   // unique per tab
@property (readonly) NSString *title;
@property (readonly) NSView *view;
@property (nonatomic) BOOL optionAsMeta;
/// The view that should take keyboard focus when the tab is shown.
@property (readonly) NSView *focusView;
/// Called when connect re-reads the host and its title changes.
@property (copy, nullable) void (^onTitleChanged)(NSString *title);

/// Starts (or restarts) the session. Call after the view is in a window.
- (void)connect;
- (void)terminate;

@end

NS_ASSUME_NONNULL_END
