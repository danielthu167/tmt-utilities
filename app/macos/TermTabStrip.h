// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import <Cocoa/Cocoa.h>

NS_ASSUME_NONNULL_BEGIN

/// A row of tab buttons, each with a close button. Identifiers are opaque strings chosen by the
/// owner; the strip only draws and reports clicks.
@interface TermTabStrip : NSView
@property (copy, nullable) void (^onSelect)(NSString *identifier);
@property (copy, nullable) void (^onClose)(NSString *identifier);
@property (readonly, nullable) NSString *selectedIdentifier;

- (void)addTabWithTitle:(NSString *)title identifier:(NSString *)identifier;
- (void)removeTabWithIdentifier:(NSString *)identifier;
- (void)setTitle:(NSString *)title forIdentifier:(NSString *)identifier;
/// Highlights the tab only; does not call onSelect.
- (void)selectTabWithIdentifier:(nullable NSString *)identifier;
@end

NS_ASSUME_NONNULL_END
