// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import <AppKit/AppKit.h>

NS_ASSUME_NONNULL_BEGIN

/// Renders the two-line status bar content into a template image:
///   MEM   CPU   CPU   ↑  13 KB/s
///   58%   46%   60°   ↓ 237 KB/s
/// Rendering happens once per change; the system then copies the image to
/// every menu bar replica and tints it for light/dark/highlighted states,
/// so there is no per-frame drawRect work. Column widths are fixed
/// (monospaced digits) so the item never jumps as values change.
@interface PulseStatusRenderer : NSObject

/// Returns YES when a displayed string changed (a new image is needed).
- (BOOL)setMemory:(NSString *)memory
              cpu:(NSString *)cpu
      temperature:(NSString *)temperature
           upload:(NSString *)upload
         download:(NSString *)download;

- (void)setShowMemory:(BOOL)memory cpu:(BOOL)cpu temperature:(BOOL)temperature network:(BOOL)network;

/// Width of the visible columns; changes only with visibility, not values.
- (CGFloat)width;

/// Renders the current state for a status bar of the given height.
- (NSImage *)imageForHeight:(CGFloat)height;

@end

NS_ASSUME_NONNULL_END
