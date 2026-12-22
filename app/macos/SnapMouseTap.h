// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import <AppKit/AppKit.h>

NS_ASSUME_NONNULL_BEGIN

/// Session event tap that swallows mouse down/drag/up and Escape while a Snap
/// selection runs, and reports them instead. Nothing reaches the window
/// server, so open menus (Wi-Fi, Control Center, app menus) stay open while
/// the live screen is selected. Needs Accessibility; exists only for the
/// duration of one selection.
@interface SnapMouseTap : NSObject

/// Points are global AppKit coordinates (bottom-left origin).
@property (nonatomic, copy, nullable) void (^onMove)(NSPoint point);
@property (nonatomic, copy, nullable) void (^onDown)(NSPoint point);
@property (nonatomic, copy, nullable) void (^onDrag)(NSPoint point, BOOL square);
@property (nonatomic, copy, nullable) void (^onUp)(void);
@property (nonatomic, copy, nullable) dispatch_block_t onEscape;

+ (BOOL)available;   // Accessibility granted (never prompts)

/// NO when the tap could not be created (caller falls back).
- (BOOL)start;
- (void)stop;

@end

NS_ASSUME_NONNULL_END
