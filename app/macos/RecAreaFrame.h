// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import <AppKit/AppKit.h>

NS_ASSUME_NONNULL_BEGIN

/// Editable Area selection: an accent outline with handles on the corners and
/// edge midpoints. Dragging a handle resizes, dragging inside moves. The
/// frame stays inside its screen and never shrinks below a minimum. Never
/// shows up in a capture (sharingType none).
@interface RecAreaFrame : NSWindow

/// rect: AppKit global frame of the area.
- (instancetype)initWithArea:(NSRect)rect screen:(NSScreen *)screen;
/// Current area, AppKit global frame.
@property (nonatomic, readonly) NSRect area;
/// Called on every drag step with the new area (AppKit global frame).
@property (nonatomic, copy, nullable) void (^onChange)(NSRect area);

@end

NS_ASSUME_NONNULL_END
