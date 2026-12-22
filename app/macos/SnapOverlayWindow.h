// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import <AppKit/AppKit.h>

#include "snap_geometry.h"
#include "snap_window.h"

NS_ASSUME_NONNULL_BEGIN

typedef void (^SnapOverlaySelect)(SnapRect rectTopLeftPoints);
/// Click without drag: the OS id of the window under the press, 0 = bare desktop.
typedef void (^SnapOverlayPick)(uint32_t windowID);
/// Live loupe region, display-local: points (what the capture call takes) and pixels.
typedef void (^SnapOverlayLoupeSource)(SnapRect sourcePoints, SnapPixelRect pixels);

/// One borderless, non-activating panel per screen, dimmed outside the
/// selection. With an image it shows that frozen capture (static mode); with
/// nil it is transparent and the live screen shows through (dynamic mode).
/// The controller owns and closes it.
@interface SnapOverlayWindow : NSPanel

- (instancetype)initWithScreen:(NSScreen *)screen
                         image:(nullable CGImageRef)image
                      onSelect:(SnapOverlaySelect)onSelect
                      onCancel:(dispatch_block_t)onCancel;

/// Event-tap driven selection (the panel then ignores mouse events, so a click
/// never reaches the window server and open menus stay open). Points are
/// global AppKit coordinates (bottom-left origin).
/// The display this overlay covers (global AppKit frame); fixed at creation.
@property (nonatomic, readonly) NSRect screenFrame;
- (void)tapDownAtGlobal:(NSPoint)global;
- (void)tapDragToGlobal:(NSPoint)global square:(BOOL)square;
- (void)tapUp;
- (void)tapCancel;

/// Loupe (magnifier next to the pointer). Shown only on the overlay whose
/// display holds the pointer; starts at the pointer when the overlay is made.
/// Global AppKit point, from the event tap or another overlay.
- (void)pointerAtGlobal:(NSPoint)global;
/// Global pointer from this overlay's own mouse events, so the controller can
/// tell the other overlays.
@property (nonatomic, copy, nullable) void (^onPointer)(NSPoint global);
/// Live (no image) only: fired when the loupe needs a new region captured.
@property (nonatomic, copy, nullable) SnapOverlayLoupeSource onLoupeSource;
/// Live frame (macOS IOSurfaceRef, borrowed) captured from source (points).
- (void)showLiveFrame:(void *)frame source:(SnapRect)source;

/// Window picking: windows front to back, frames local to this overlay's
/// display (top-left points); copied. The one under the pointer is highlighted.
- (void)setWindows:(const SnapWindowInfo *)windows count:(size_t)count;
/// UI region (panel, editor…) inside the hovered window, local top-left
/// points; highlighted instead of the window while the pointer is inside it,
/// and a click there captures it as an area. valid NO clears it.
- (void)setRegion:(SnapRect)region valid:(BOOL)valid;
/// NO hides the loupe entirely (default YES). Set right after creation.
@property (nonatomic) BOOL showsLoupe;
/// Global AppKit rect (e.g. a control panel above the overlay) where the pointer
/// counts as outside: no loupe, no highlight. NSZeroRect clears it.
- (void)setExcludedGlobalRect:(NSRect)rect;
/// Set: a click without drag picks a window instead of cancelling.
@property (nonatomic, copy, nullable) SnapOverlayPick onPick;

@end

NS_ASSUME_NONNULL_END
