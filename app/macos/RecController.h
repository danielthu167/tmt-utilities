// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import <AppKit/AppKit.h>

#import "SettingsSection.h"

NS_ASSUME_NONNULL_BEGIN

/// Rec module owner: open/stop hotkeys, the control panel, target selection,
/// countdown, menu bar timer and the settings section.
@interface RecController : NSObject <TMTSettingsSection>

- (instancetype)initWithDefaults:(NSUserDefaults *)defaults NS_DESIGNATED_INITIALIZER;
- (instancetype)init NS_UNAVAILABLE;

/// Registers the open hotkey when Rec is enabled and supported.
- (void)start;
/// Stops and finalizes a running recording (bounded wait of 3 s).
- (void)handleQuit;
/// A recording is running.
- (BOOL)isBusy;

/// One-key recording for another module's fullscreen view (Wave): starts a
/// full-display recording right away (no panel, no countdown) with system
/// audio on and the microphone off, or stops the one it started. windowIDs are the
/// caller's own on-screen windows (e.g. a REC badge) to keep out of the video.
- (void)toggleQuickRecordingOfScreen:(NSScreen *)screen excludingWindows:(NSArray<NSNumber *> *)windowIDs;
/// Stops a recording started by toggleQuickRecordingOfScreen: (its view closed); others keep going.
- (void)stopQuickRecording;
/// Called on the main thread when a recording starts (YES) or stops (NO).
@property (nonatomic, copy, nullable) void (^onRecordingChanged)(BOOL recording);

@end

NS_ASSUME_NONNULL_END
