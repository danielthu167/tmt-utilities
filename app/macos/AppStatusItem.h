// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import <AppKit/AppKit.h>

NS_ASSUME_NONNULL_BEGIN

/// A module's contribution to the app's shared menu bar icon: a small colored
/// dot in its corner (Mic today; other module states later). Main thread only.
@protocol TMTStatusSource <NSObject>
/// nil = no dot right now.
- (nullable NSColor *)statusBadgeColor;
/// Localized, for the tooltip / VoiceOver. nil when there is nothing to say.
- (nullable NSString *)statusDescription;
/// Set by AppStatusItem; the source calls it when its badge or text changed.
@property (nonatomic, copy, nullable) dispatch_block_t statusChanged;
@end

/// The app's own menu bar icon: the app logo with one small dot per
/// source that has something to show: the first on the logo's "mouth", the
/// rest in the bottom-right corner; states are also in the tooltip. A click
/// shows an About-style popover (closes on a click outside) whose "Open"
/// button runs onClick.
@interface AppStatusItem : NSObject

/// Slot order is fixed (0 mic → mouth, 1 cam → antenna); NSNull holds a slot whose
/// module is not in this product.
- (instancetype)initWithSources:(NSArray *)sources onClick:(dispatch_block_t)onClick NS_DESIGNATED_INITIALIZER;
- (instancetype)init NS_UNAVAILABLE;

@end

NS_ASSUME_NONNULL_END
