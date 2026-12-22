// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import <AppKit/AppKit.h>

NS_ASSUME_NONNULL_BEGIN

typedef NS_ENUM(NSInteger, RecMode) { RecModeScreen = 0, RecModeWindow, RecModeArea };

/// Floating Rec control bar: mode, audio toggles, target summary, Record, close.
@interface RecPanel : NSPanel

- (instancetype)initWithMode:(RecMode)mode systemAudio:(BOOL)sys microphone:(BOOL)mic;

@property (nonatomic, readonly) RecMode mode;
@property (nonatomic, readonly) BOOL systemAudio, microphone;
@property (nonatomic, copy, nullable) void (^onModeChange)(RecMode mode);
@property (nonatomic, copy, nullable) void (^onAudioChange)(BOOL systemAudio, BOOL microphone);
@property (nonatomic, copy, nullable) dispatch_block_t onRecord;   // Record button or Enter
@property (nonatomic, copy, nullable) dispatch_block_t onClose;    // close button or Esc
/// Pointer entered or moves over the panel (e.g. to hide overlay decorations below it).
@property (nonatomic, copy, nullable) dispatch_block_t onHover;

/// e.g. "1280 × 720" or a window's app name; nil shows the hint for the mode.
- (void)setTargetSummary:(nullable NSString *)text;
- (void)setRecordEnabled:(BOOL)enabled;

@end

NS_ASSUME_NONNULL_END
