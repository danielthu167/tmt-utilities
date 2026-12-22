// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import <AppKit/AppKit.h>

#import "SettingsSection.h"

NS_ASSUME_NONNULL_BEGIN

/// Owns the Wave module in the app: a settings section with the on/off switch
/// (off by default) and, while on, a floating overlay showing a live 3-band
/// (low/mid/high) meter of the system audio output (macOS 14.2+).
@interface WaveController : NSObject <TMTSettingsSection>

- (instancetype)initWithDefaults:(NSUserDefaults *)defaults NS_DESIGNATED_INITIALIZER;
- (instancetype)init NS_UNAVAILABLE;

- (void)start;
- (void)handleQuit;

/// R in the fullscreen visualizer: set by the app layer (Wave knows nothing about the
/// recorder). nil = the key does nothing.
/// excludeWindowIDs: Wave's own windows (the REC badge) to keep out of the video.
@property (nonatomic, copy, nullable) void (^onRecordScreen)(NSScreen *screen, NSArray<NSNumber *> *excludeWindowIDs);
/// The fullscreen visualizer closed (Esc, double-click or the shortcut).
@property (nonatomic, copy, nullable) dispatch_block_t onVisualizerClosed;
/// The app layer reports recordings so the visualizer can show its badge.
- (void)setRecording:(BOOL)recording;
/// Wave windows other modules should treat as ordinary pickable windows: the fullscreen
/// visualizer while it is shown, else empty.
- (NSArray<NSNumber *> *)pickableWindowIDs;

@end

NS_ASSUME_NONNULL_END
