// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import <AppKit/AppKit.h>

#import "AppStatusItem.h"

NS_ASSUME_NONNULL_BEGIN

/// Optional extras a module's status source can give its TMTModuleStatusItem.
@protocol TMTModuleStatusExtras <TMTStatusSource>
@optional
/// Non-empty: shown as text instead of the symbol. nil or empty: the symbol.
- (nullable NSString *)statusTitle;
/// YES: the source handled the click (e.g. showed a popover under view); NO: onClick runs.
- (BOOL)statusItemClickedFromView:(NSView *)view;
@end

/// A module app's own menu bar icon: a template SF Symbol that opens the window on click.
/// With a status source, its statusBadgeColor tints the symbol and statusDescription is the
/// tooltip; a source adopting TMTModuleStatusExtras can show text instead and take the click.
/// ⌘-drag removes it; macOS remembers that per autosaveName. Main thread only.
@interface TMTModuleStatusItem : NSObject

- (instancetype)initWithSymbol:(NSString *)symbol
                  autosaveName:(NSString *)name
                         title:(NSString *)title
                        source:(nullable id<TMTStatusSource>)source
                       onClick:(dispatch_block_t)onClick NS_DESIGNATED_INITIALIZER;
- (instancetype)init NS_UNAVAILABLE;

/// Puts the icon back after the user ⌘-dragged it out of the menu bar.
- (void)show;
- (void)setVisible:(BOOL)visible;
- (BOOL)isVisible;

/// Called after any visibility change, including the user's ⌘-drag removal.
@property (nonatomic, copy, nullable) void (^onVisibleChange)(BOOL visible);

@end

NS_ASSUME_NONNULL_END
