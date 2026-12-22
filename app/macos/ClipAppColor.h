// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import <AppKit/AppKit.h>

NS_ASSUME_NONNULL_BEGIN

/// Header gradient for a Clip card, from the dominant colour of the source
/// app's icon: [start, end], same hue. The start (top-left, under the text)
/// stays vivid (>= 2.2:1 against white, text gets a shadow); the end
/// (bottom-right) is darkened to >= 4.5:1.
@interface ClipAppColor : NSObject

/// nil when there is no usable colour: empty or unknown bundle id, the
/// Universal Clipboard source, or a grey/monochrome icon. Callers then use
/// the kind colour. Touches disk (LaunchServices + icon decode) on a cache
/// miss, so call it off-main. Thread safe; results (including "no colour")
/// are cached per bundle id for the whole launch.
+ (nullable NSArray<NSColor *> *)headerGradientForBundleID:(NSString *)bundleID;

@end

NS_ASSUME_NONNULL_END
